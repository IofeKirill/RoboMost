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


def _plan(loop, aliases):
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
        limit = _literal(it.args[0])
        if type(limit) is not int or not 1 <= limit <= 2**31:
            raise ValueError()
        index = loop.target.id
    wait = loop.body[-1]
    if not isinstance(wait, ast.Expr) or not _is_call(wait.value, 'rcu', 'SetWaitForTime', 1):
        raise ValueError()
    dt = _literal(wait.value.args[0])
    if dt not in (.001, .002, .003, .004):
        raise ValueError()
    code, inputs, outputs, lights, motors = [], [], {}, set(), set()
    def channel(node):
        if isinstance(node, ast.Name):
            return aliases[node.id]
        return _literal(node)
    def emit(*op):
        if len(code) >= 96:
            raise ValueError()
        code.append(op)
        return len(code)-1
    def expr(node):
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
        elif isinstance(statement,ast.Expr) and _is_call(statement.value,'motor','SetMotor',2):
            port = channel(statement.value.args[0])
            if type(port) is not int or not 1 <= port <= 8 or port in motors:
                raise ValueError()
            emit('motor',port,expr(statement.value.args[1]))
            motors.add(port)
        else:
            raise ValueError()
    if not lights or len(motors)<2:
        raise ValueError()
    return dt,code,inputs,outputs,index,limit


def prepare(source, filename, scope, call, clear):
    if len(source)>131072 or _PREFIX in source or 'GetLightSensor' not in source or 'SetWaitForTime' not in source:
        return None
    try:
        tree = ast.parse(source,filename)
        loops, modules = [], set()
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
            if isinstance(node,ast.FunctionDef) and (node.name in _API or node.name=='range' or node.decorator_list):
                return None
            if isinstance(node,ast.arg) and node.arg in _API|{'range'}|aliases.keys():
                return None
            if isinstance(node,ast.Name) and isinstance(node.ctx,ast.Store) and node.id in _API|{'range'}:
                return None
            if isinstance(node,ast.Attribute) and not isinstance(node.ctx,ast.Load):
                return None
            if isinstance(node,ast.Call) and isinstance(node.func,ast.Name) and node.func.id not in ('range','_diagram_main','task1'):
                return None
        if modules!=_API or len(loops)!=1:
            return None
        loop=loops[0]
        aliases={k:v for k,v in aliases.items() if stores[k]==1}
        dt,code,inputs,outputs,index,limit=_plan(loop,aliases)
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
    except (ValueError,TypeError,SyntaxError,KeyError,OverflowError,RecursionError):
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
