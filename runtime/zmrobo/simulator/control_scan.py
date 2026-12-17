"""Accelerate short, straight-line ZMROBO scans without advancing on stale outputs.

Only arithmetic over distinct light inputs, numeric parameters and two or more
motor commands is eligible. The first cycle always runs in Python. If the
simulator declines the plan, the original loop continues unchanged.
"""
import ast
import threading

_PREFIX = '_robomost_scan_'
_API = {'motor', 'rcu', 'sensor'}


def _literal(node):
    if isinstance(node, ast.Constant) and type(node.value) in (float, int):
        return node.value
    raise ValueError()


def _is_call(node, module, method, count):
    return (isinstance(node, ast.Call) and not node.keywords and len(node.args) == count
            and isinstance(node.func, ast.Attribute) and node.func.attr == method
            and isinstance(node.func.value, ast.Name) and node.func.value.id == module)


def _plan(loop, aliases, helpers=None, shadowed=frozenset()):
    helpers = helpers or {}
    # Do not rewrite the actual Python function. Compile a separate, bounded
    # straight-line plan, keeping the original for warm-up and fallback.
    locals_ = {}
    parameters = {}
    local_names = set()
    globals_ = set()
    in_helper = False
    # All instructions write a new register. No branch or backward jump
    # crosses the process boundary, and no user expression is evaluated there.
    if loop.orelse or not 3 <= len(loop.body) <= 24:
        raise ValueError()
    index, limit = None, None
    if isinstance(loop, ast.While):
        if not isinstance(loop.test, ast.Constant) or loop.test.value is not True:
            raise ValueError()
    else:
        if not isinstance(loop.target, ast.Name) or not isinstance(loop.iter, ast.Call):
            raise ValueError()
        it = loop.iter
        if not isinstance(it.func, ast.Name) or it.func.id != 'range' or it.keywords or len(it.args) != 1:
            raise ValueError()
        bound = it.args[0]
        # The repeat block emits range(int(N)). Only a literal N is safe.
        if (isinstance(bound,ast.Call) and isinstance(bound.func,ast.Name)
                and bound.func.id=='int' and len(bound.args)==1 and not bound.keywords):
            bound=bound.args[0]
        limit = _literal(bound)
        if type(limit) is not int or not 1 <= limit <= 2**31:
            raise ValueError()
        index = loop.target.id
    wait = loop.body[-1]
    if not isinstance(wait, ast.Expr) or not _is_call(wait.value, 'rcu', 'SetWaitForTime', 1):
        raise ValueError()
    duration = wait.value.args[0]
    if (isinstance(duration,ast.BinOp) and isinstance(duration.op,ast.Div)
            and _literal(duration.right)==1000):
        dt = _literal(duration.left) / 1000
    else:
        dt = _literal(duration)
    if dt not in (.001, .002, .003, .004):
        raise ValueError()
    code, inputs, outputs, lights, motors = [], [], {}, set(), set()
    def channel(node):
        if isinstance(node, ast.Name) and node.id in parameters:
            node = parameters[node.id]
        if isinstance(node, ast.Name) and node.id in local_names:
            raise ValueError()
        if isinstance(node, ast.Name):
            return aliases[node.id]
        return _literal(node)
    def emit(*op):
        if len(code) >= 96:
            raise ValueError()
        code.append(op)
        return len(code)-1
    def helper(call, want_value):
        nonlocal in_helper
        if in_helper or call.keywords or motors:
            raise ValueError()
        fn = helpers[call.func.id]
        args = fn.args
        if (len(fn.body) > 24 or args.vararg or args.kwarg or args.kwonlyargs or
                args.defaults or args.posonlyargs or len(args.args) != len(call.args)):
            raise ValueError()
        # Parameters must be immutable port aliases or numeric literals.
        # Avoid double evaluation of expressions, shadowing and recursion.
        for param, arg in zip(args.args, call.args):
            if isinstance(arg, ast.Name):
                if arg.id not in aliases:
                    raise ValueError()
            else:
                _literal(arg)
            parameters[param.arg] = arg
        in_helper = True
        statements = fn.body[:]
        ret = statements.pop().value if statements and isinstance(statements[-1], ast.Return) else None
        if (ret is not None) != want_value:
            raise ValueError()
        for st in statements:
            if isinstance(st, ast.Global):
                globals_.update(st.names)
            elif not (isinstance(st, ast.Assign) and len(st.targets)==1 and isinstance(st.targets[0],ast.Name)):
                raise ValueError()
        local_names.update({st.targets[0].id for st in statements if isinstance(st,ast.Assign)} - globals_)
        if (local_names & (parameters.keys() | _API) or globals_ & _API or
                any(n.id in (shadowed) and n.id not in local_names
                    and n.id not in parameters for n in ast.walk(fn) if isinstance(n,ast.Name))):
            raise ValueError()
        for st in statements:
            if isinstance(st,ast.Global):
                continue
            name = st.targets[0].id
            reg = expr(st.value)
            if name in globals_:
                if name in inputs or name in outputs or name == index:
                    raise ValueError()
                outputs[name] = reg
            else:
                locals_[name] = reg
        value = expr(ret) if want_value else None
        in_helper = False
        locals_.clear()
        globals_.clear()
        local_names.clear()
        parameters.clear()
        return value

    def expr(node):
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Name):
            return helper(node, True)
        if isinstance(node, ast.Name) and node.id in parameters:
            arg = parameters[node.id]
            return emit('num', aliases[arg.id] if isinstance(arg, ast.Name) else _literal(arg))
        if isinstance(node, ast.Name) and node.id in local_names:
            return locals_[node.id]
        if isinstance(node, ast.Name):
            name = node.id
            if name in _API or name == index or name.startswith(_PREFIX):
                raise ValueError()
            if name in outputs:
                return outputs[name]
            if name not in inputs:
                inputs.append(name)
            return emit('in', inputs.index(name))
        if _is_call(node, 'sensor', 'GetLightSensor', 1):
            port = channel(node.args[0])
            if type(port) is not int or not 1 <= port <= 8 or port in lights or motors:
                raise ValueError()
            lights.add(port)
            return emit('light', port)
        if isinstance(node, ast.BinOp):
            op = {ast.Add:'+', ast.Sub:'-', ast.Mult:'*', ast.Div:'/'}[type(node.op)]
            if op == '/' and not _literal(node.right):
                raise ValueError()
            return emit(op, expr(node.left), expr(node.right))
        if isinstance(node, ast.UnaryOp) and isinstance(node.op, ast.USub):
            return emit('-',emit('num',0),expr(node.operand))
        value = _literal(node)
        if not abs(value) <= 1e6:
            raise ValueError()
        return emit('num',value)
    for statement in loop.body[:-1]:
        if (isinstance(statement, ast.Assign) and len(statement.targets)==1
                and isinstance(statement.targets[0],ast.Name) and not motors):
            name = statement.targets[0].id
            reg = expr(statement.value)
            if name in _API or name in inputs or name == index or name in outputs:
                raise ValueError()
            outputs[name] = reg
        elif (isinstance(statement,ast.Expr) and isinstance(statement.value,ast.Call)
              and isinstance(statement.value.func,ast.Name)):
            helper(statement.value,False)
        elif isinstance(statement,ast.Expr) and _is_call(statement.value,'motor','SetMotor',2):
            port = channel(statement.value.args[0])
            if type(port) is not int or not 1 <= port <= 8 or port in motors:
                raise ValueError()
            emit('motor',port,expr(statement.value.args[1]))
            motors.add(port)
        else:
            raise ValueError()
    if not lights or len(motors)<2 or len(outputs)>24:
        raise ValueError()
    return dt,code,inputs,outputs,index,limit


def prepare(source, filename, scope, call, clear):
    if 'SetMotorPower' in source or len(source)>131072 or _PREFIX in source or 'GetLightSensor' not in source or 'SetWaitForTime' not in source:
        return None
    try:
        tree = ast.parse(source,filename)
        loops, modules = [], set()
        functions = [n for n in tree.body if isinstance(n, ast.FunctionDef)]
        helpers = {n.name:n for n in functions if n.name not in ('task1','_diagram_main')}
        if len({n.name for n in functions}) != len(functions):
            return None
        aliases, stores = {}, {}
        for node in tree.body:
            if (isinstance(node,ast.Assign) and len(node.targets)==1 and isinstance(node.targets[0],ast.Name)
                    and isinstance(node.value,ast.Constant) and type(node.value.value) is int):
                aliases[node.targets[0].id]=node.value.value
        for node in ast.walk(tree):
            if isinstance(node,ast.Name) and isinstance(node.ctx,ast.Store):
                stores[node.id]=stores.get(node.id,0)+1
            if isinstance(node,(ast.While,ast.For)):
                loops.append(node)
            if isinstance(node, ast.Import):
                for item in node.names:
                    if item.name not in _API or item.asname:
                        return None
                    modules.add(item.name)
            if isinstance(node,(ast.ImportFrom,ast.ClassDef,ast.AsyncFunctionDef,ast.Lambda,ast.Try,ast.With,ast.Delete)):
                return None
            if isinstance(node,ast.FunctionDef) and (node not in functions or node.name in _API or node.name in ('range','int') or node.decorator_list):
                return None
            if isinstance(node,ast.arg) and node.arg in _API|{'range','int'}|aliases.keys()|helpers.keys():
                return None
            if isinstance(node,ast.Name) and isinstance(node.ctx,ast.Store) and node.id in _API|{'range','int'}|helpers.keys():
                return None
            if isinstance(node,ast.Attribute) and not isinstance(node.ctx,ast.Load):
                return None
            if isinstance(node,ast.Call) and isinstance(node.func,ast.Name) and node.func.id not in {'range','int','_diagram_main','task1'}|helpers.keys():
                return None
        if modules!=_API or len(loops)!=1:
            return None
        loop=loops[0]
        aliases={k:v for k,v in aliases.items() if stores[k]==1}
        owner=next((fn for fn in functions if loop in ast.walk(fn)),None)
        if owner and owner.name in helpers:
            return None
        shadowed=set()
        if owner:
            declared={name for st in owner.body if isinstance(st,ast.Global) for name in st.names}
            shadowed=({n.id for n in ast.walk(owner) if isinstance(n,ast.Name) and isinstance(n.ctx,ast.Store)}
                      | {a.arg for a in owner.args.args}) - declared
        dt,code,inputs,outputs,index,limit=_plan(loop,aliases,helpers,shadowed)
        # Inserted assignments must not create locals in place of module
        # variables. This would shadow the helper's global after warm-up.
        if owner:
            helper_globals = {name for fn in helpers.values() for st in fn.body
                              if isinstance(st, ast.Global) for name in st.names}
            if (outputs.keys() & helper_globals) - declared:
                return None
        # Keep the original loop and line numbers. Consume one bounded batch
        # only when all values are plain numbers, never arbitrary Python objects.
        prefix=ast.parse('''if _robomost_scan_skip:
    _robomost_scan_skip -= 1
    continue
_robomost_scan_values = _robomost_scan_run()
if _robomost_scan_values is not None:
    _robomost_scan_skip = _robomost_scan_values[0]
    continue
''').body
        prefix[1].value.args=[ast.Name(id=n,ctx=ast.Load()) for n in inputs+([index] if index else [])]
        for i,name in enumerate(outputs,1):
            prefix[2].body.insert(-1,ast.Assign(targets=[ast.Name(id=name,ctx=ast.Store())],
                value=ast.Subscript(value=ast.Name(id=_PREFIX+'values',ctx=ast.Load()),slice=ast.Constant(i),ctx=ast.Load())))
        init=ast.parse('_robomost_scan_skip = 0').body[0]
        for added in [init]+prefix:
            for n in ast.walk(added):
                if 'lineno' in n._attributes:
                    ast.copy_location(n,loop)
        loop.body[:0]=prefix
        for parent in ast.walk(tree):
            body=getattr(parent,'body',None)
            if isinstance(body,list) and loop in body:
                body.insert(body.index(loop),init)
                break
        compiled=compile(ast.fix_missing_locations(tree),filename,'exec')
    except (ValueError,TypeError,SyntaxError,KeyError,OverflowError,RecursionError,AttributeError):
        return None
    # JSON strips the fractional part of 3.0. Preserve Python's numeric
    # types and avoid converting large integer arithmetic to double.
    def output_types(values):
        regs=[]
        for op,a,*args in code:
            if op=='num':
                bound,t=abs(a),type(a)
            elif op=='in':
                bound,t=abs(values[a]),type(values[a])
            elif op=='light':
                bound,t=4096,int
            elif op=='motor':
                bound,t=0,int
            else:
                x,xt=regs[a]
                y,yt=regs[args[0]]
                t=float if op=='/' or float in (xt,yt) else int
                if op=='/':
                    bound=x/y
                elif op=='*':
                    bound=x*y
                else:
                    bound=x+y
            if bound>2**52:
                return None
            regs.append((bound,t))
        return [regs[i][1] for i in outputs.values()]
    types=None
    warm=False
    enabled=True
    def run(*values):
        nonlocal warm,enabled,types
        if not warm:
            warm=True
            return None
        if not enabled or threading.active_count()!=1:
            return None
        count=min(16,int(.016/dt))
        if index:
            count=min(count,limit-values[-1])
            values=values[:-1]
        if count<=0 or any(type(v) not in (int,float) or not abs(v)<=1e6 for v in values):
            return None
        if types is None:
            types=output_types(values)
            if types is None:
                enabled=False
                return None
        result=call('control_scan',dt,count,code,values,list(outputs.values()))
        if result is None:
            enabled=False
            return None
        clear()
        return [count-1 if index else 0,*(t(v) for t,v in zip(types,result))]
    scope[_PREFIX+'run']=run
    return compiled
