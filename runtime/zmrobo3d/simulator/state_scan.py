"""Bounded single-robot scans for ZMROBO 3D. Never send Python source to the scene.

The original loop runs once before batching. Only scalar expressions, forward
branches and straight-line helpers can be lowered. Commands are the final two
statements before wait. No default initialization of a speed on a transition.
"""
import ast
import threading

_API = {'sensor', 'motor', 'rcu'}
_PREFIX = '_robomost_state_'
_OPS = {ast.Add: '+', ast.Sub: '-', ast.Mult: '*', ast.Div: '/',
        ast.Lt: '<', ast.Gt: '>', ast.LtE: '<=', ast.GtE: '>=', ast.Eq: '==', ast.NotEq: '!='}


def require(ok):
    if not ok:
        raise ValueError()


def target(st):
    require(isinstance(st, ast.Assign) and len(st.targets) == 1 and isinstance(st.targets[0], ast.Name))
    return st.targets[0].id


def literal(node):
    require(isinstance(node, ast.Constant) and type(node.value) in (float, int))
    return node.value


def api(node):
    require(isinstance(node, ast.Call) and not node.keywords and isinstance(node.func, ast.Attribute)
            and isinstance(node.func.value, ast.Name))
    return node.func.value.id, node.func.attr, len(node.args)


def scalar(v):
    return ((type(v) in (int, float) and abs(v) <= 2**52)
            or (type(v) is str and len(v) <= 96 and v.isascii()))


def build(tree, motor_count):
    # No dynamic binding, decorated functions, extra tasks, device reconfiguration
    # or timer resets. Ports are literals or single-assignment module constants.
    imports, functions, aliases, stores = set(), {}, {}, {}
    loops = [n for n in ast.walk(tree) if isinstance(n, (ast.For, ast.While))]
    require(len(loops) == 1)
    loop = loops[0]
    for st in tree.body:
        if isinstance(st, ast.Import):
            for item in st.names:
                require(item.name in _API and not item.asname)
                imports.add(item.name)
        elif isinstance(st, ast.FunctionDef):
            require(not st.decorator_list and not st.returns and not getattr(st, 'type_params', [])
                    and st.name not in functions and st.name not in _API)
            a = st.args
            require(not (a.defaults or a.kwonlyargs or a.posonlyargs or a.vararg or a.kwarg)
                    and all(not p.annotation for p in a.args))
            functions[st.name] = st
        elif isinstance(st, ast.Assign):
            name = target(st)
            if isinstance(st.value, ast.Constant) and type(st.value.value) is int:
                aliases[name] = st.value.value
            for n in ast.walk(st.value):
                require(isinstance(n, (ast.Constant, ast.BinOp, ast.UnaryOp, ast.operator, ast.unaryop,
                                       ast.Call, ast.Attribute, ast.Name, ast.Load)))
                if isinstance(n, ast.Call):
                    require(api(n) == ('rcu','GetData',1))
        elif st is not loop:
            require(isinstance(st, ast.Expr) and isinstance(st.value, ast.Call)
                    and isinstance(st.value.func, ast.Name) and st.value.func.id in ('task1','_diagram_main')
                    and not st.value.args and not st.value.keywords and st is tree.body[-1])
    require(imports == _API)
    reserved = _API | functions.keys() | {'range', 'locals', 'int', '__builtins__'}
    require(not functions.keys() & {'range', 'int', 'locals', '__builtins__'})
    for n in ast.walk(tree):
        if isinstance(n, ast.Name) and isinstance(n.ctx, ast.Store):
            require(n.id not in reserved)
            stores[n.id] = stores.get(n.id, 0) + 1
        if isinstance(n, ast.arg):
            require(n.arg not in reserved)
        if isinstance(n, ast.FunctionDef):
            require(functions.get(n.name) is n)
    aliases = {k:v for k,v in aliases.items() if stores[k] == 1}
    owner = next((f for f in functions.values() if loop in f.body), None)
    local = set()
    if owner:
        require(not owner.args.args and owner.body[-1] is loop
                and all(isinstance(s, ast.Global) for s in owner.body[:-1]))
        declared = {k for s in owner.body[:-1] for k in s.names}
        local = {n.id for n in ast.walk(loop) if isinstance(n, ast.Name) and
                 isinstance(n.ctx, ast.Store)} - declared
    else:
        require(loop in tree.body)
    require(not loop.orelse and 4 <= len(loop.body) <= 40)
    index = limit = None
    if isinstance(loop, ast.While):
        require(isinstance(loop.test, ast.Constant) and loop.test.value is True)
    else:
        it = loop.iter
        require(isinstance(loop.target, ast.Name) and isinstance(it, ast.Call) and
                isinstance(it.func, ast.Name) and it.func.id == 'range' and len(it.args) == 1 and not it.keywords)
        index, bound = loop.target.id, it.args[0]
        if isinstance(bound, ast.Call):
            require(isinstance(bound.func, ast.Name) and bound.func.id == 'int' and len(bound.args)==1 and not bound.keywords)
            bound = bound.args[0]
        limit = literal(bound)
        require(type(limit) is int and 1 <= limit <= 2**31)
    wait = loop.body[-1]
    require(isinstance(wait, ast.Expr) and api(wait.value) == ('rcu', 'SetWaitForTime', 1))
    duration = wait.value.args[0]
    if isinstance(duration, ast.BinOp) and isinstance(duration.op, ast.Div) and literal(duration.right) == 1000:
        dt = literal(duration.left) / 1000
    else:
        dt = literal(duration)
    require(dt in (.001,.002,.003,.004))

    code, slots, outputs, sensors, drives = [], {}, set(), set(), []
    # Registers are either persistent variables (one per name) or single-use
    # temporaries. Every helper invocation gets private temporaries.
    def emit(*op):
        require(len(code) < 192)
        code.append(list(op))
        return len(code)-1

    def slot(name, env):
        require(name not in reserved and name != index and not name.startswith(_PREFIX))
        require(env is None or name not in local)
        return slots.setdefault(name, len(slots))

    def channel(node, env):
        if isinstance(node, ast.Name) and env is not None and node.id in env:
            require(env[node.id][0] == 'param')
            return env[node.id][1]
        p = aliases[node.id] if isinstance(node, ast.Name) else literal(node)
        require(type(p) is int)
        return p

    def helper(call, want_result):
        require(not call.keywords)
        fn = functions[call.func.id]
        require(fn is not owner and len(fn.args.args) == len(call.args))
        env = {a.arg: ('param',channel(b,None)) for a,b in zip(fn.args.args,call.args)}
        body = fn.body[:]
        ret = body.pop().value if body and isinstance(body[-1],ast.Return) else None
        require((ret is not None) == want_result)
        declared = {k for st in body if isinstance(st, ast.Global) for k in st.names}
        for st in body:
            if not isinstance(st,ast.Global):
                name = target(st)
                if name not in declared:
                    require(name not in env or env[name] is None)
                    env[name] = None
        for st in body:
            if not isinstance(st,ast.Global):
                assign(st,env)
        return expr(ret,env) if want_result else None

    def expr(n, env):
        if isinstance(n, ast.Constant):
            require(scalar(n.value))
            return emit('const', n.value, type(n.value) is float)
        if isinstance(n, ast.Name):
            if env is not None and n.id in env:
                kind, value = env[n.id]
                return emit('const',value,False) if kind == 'param' else value
            return emit('load', slot(n.id,env))
        if isinstance(n, ast.UnaryOp) and isinstance(n.op, ast.USub):
            return emit('neg',expr(n.operand,env))
        if isinstance(n, ast.BinOp):
            return emit(_OPS[type(n.op)],expr(n.left,env),expr(n.right,env))
        if isinstance(n, ast.Call) and isinstance(n.func,ast.Name):
            require(env is None)
            return helper(n,True)
        op = api(n)
        if op == ('rcu','GetSysTime',0):
            require('clock' not in sensors)
            sensors.add('clock')
            return emit('clock')
        p = channel(n.args[0],env)
        if op == ('rcu','GetData',1):
            require(1 <= p <= 156)
            return emit('cell',p)
        kind = {('sensor','GetLightSensor',1):'light', ('sensor','GetUltrasound',1):'sonar'}[op]
        require(1 <= p <= 8 and p not in sensors)
        sensors.add(p)
        return emit(kind,p)

    def assign(st,env):
        name = target(st)
        value = expr(st.value,env)
        if env is not None and name in env:
            env[name] = ('reg',value)
        else:
            dest = slot(name,env)
            outputs.add(name)
            emit('store',dest,value)

    def statements(block):
        for st in block:
            if isinstance(st,ast.If):
                t = st.test
                require(isinstance(t,ast.Compare) and len(t.ops) == 1)
                cond = emit(_OPS[type(t.ops[0])],expr(t.left,None),expr(t.comparators[0],None))
                branch = emit('unless',cond)
                statements(st.body)
                end = emit('jump')
                code[branch].append(len(code))
                statements(st.orelse)
                code[end].append(len(code))
            elif isinstance(st,ast.Expr) and isinstance(st.value,ast.Call) and isinstance(st.value.func,ast.Name):
                helper(st.value,False)
            else:
                assign(st,None)

    statements(loop.body[:-3])
    for st in loop.body[-3:-1]:
        require(isinstance(st,ast.Expr) and api(st.value) == ('motor','SetMotor',2))
        p = channel(st.value.args[0],None)
        require(1 <= p <= motor_count and p not in [d[0] for d in drives])
        require(isinstance(st.value.args[1],(ast.Name,ast.Constant)))
        drives.append((p,expr(st.value.args[1],None)))
    require(1 <= len(slots) <= 48 and outputs and sensors - {'clock'})
    return loop, dt, code, drives, list(slots), outputs, local, index, limit


def prepare(source, filename, scope, call, clear, motor_count):
    if len(source)>131072 or _PREFIX in source or 'SetWaitForTime' not in source:
        return None
    try:
        tree = ast.parse(source,filename)
        loop, dt, code, drives, names, writes, local, index, limit = build(tree,motor_count)
        # Keep normal iteration, line numbers and scope. Helper-only globals
        # (e.g. previous error in a PD controller) must never become task locals.
        prefix = ast.parse('''if _robomost_state_skip:
    _robomost_state_skip -= 1
    continue
_robomost_state_result = _robomost_state_run(locals())
if _robomost_state_result is not None:
    _robomost_state_skip = _robomost_state_result[0]
    continue
''').body
        for i,k in enumerate(names,1):
            if k in writes and k in local:
                prefix[-1].body.insert(-1, ast.Assign(targets=[ast.Name(id=k,ctx=ast.Store())],
                    value=ast.Subscript(value=ast.Name(id=_PREFIX+'result',ctx=ast.Load()),
                                        slice=ast.Constant(i),ctx=ast.Load())))
        init = ast.parse('_robomost_state_skip = 0').body[0]
        parent = next(n.body for n in ast.walk(tree) if isinstance(getattr(n,'body',None),list) and loop in n.body)
        parent.insert(parent.index(loop),init)
        for st in [init]+prefix:
            for n in ast.walk(st):
                if 'lineno' in n._attributes:
                    ast.copy_location(n,loop)
        loop.body[:0] = prefix
        compiled = compile(ast.fix_missing_locations(tree),filename,'exec')
    except (ValueError,TypeError,SyntaxError,KeyError,IndexError,StopIteration,OverflowError,RecursionError,AttributeError):
        return None

    warm, enabled = False, True
    def run(frame):
        nonlocal warm, enabled
        if not warm:
            warm = True
            return None
        if not enabled or threading.active_count()!=1:
            return None
        values = [(frame if k in local else scope).get(k) for k in names]
        if not all(map(scalar,values)):
            return None
        count = int(.016/dt)
        if index:
            count = min(count,limit-frame[index])
        result = call('state_scan',dt,count,code,drives,values,[type(v) is float for v in values])
        if not result:
            enabled = False
            return None
        done, vals, floats = result
        if done < count:
            enabled = False
        clear()
        restored = [float(v) if f else v for v,f in zip(vals,floats)]
        for k,v in zip(names,restored):
            if k in writes and k not in local:
                scope[k] = v
        return [done-1 if index else 0,*restored]
    scope[_PREFIX+'run'] = run
    return compiled
