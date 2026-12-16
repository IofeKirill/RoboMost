"""Generate a temporary E6 MicroPython task from the bundled ARM GCC's SSA dump.

Single-task programs support numeric values and fixed E6 chassis options. Never
interpolate source text, identifiers or unknown calls into the debug program.
Native builds do not depend on this module or on the compiler dump format.
"""
import math
import re

MODULES = {
    'motor': 'SetMotor SetMotorStop SetMotorCode GetMotorCode SetMotorSecond '
             'SetMotorAngleDelay SetMotorAngle SetMotorConstSpeed SetMotorDirection SetMotorConstSpeedValue',
    'move': 'SetMoveInitialize SetMoveRunSecond SetMoveSpeedSecond SetMoveRunAngle '
            'SetMoveRun SetMoveSpeed SetMovePower SetMoveStop SetMotorPower',
    'rcu': 'SetWaitForTime GetLeftButton GetRightButton SetSysTime GetSysTime '
           'GetRandom GetData SetData SetInBeep GetInMic SetLCDClear GetInVotage',
    'sensor': 'GetTouch GetLightSensor GetUltrasound GetColorSensor GetLaserDist',
}
API = {name: module for module, values in MODULES.items() for name in values.split()}
# GCC can emit a quoted constant for the char* selector. Only substitute a known
# option for the exact command and parameter, never a pointer or arbitrary text.
DIRECTIONS = ("forward", "backward", "turnleft", "turnright")
DRIVE_OPTIONS = {
    ("SetMoveInitialize", 2): ("no_reversal", "left_reversal", "right_reversal", "all_reversal"),
    **{(name, 0): DIRECTIONS for name in ("SetMoveRun", "SetMoveRunSecond", "SetMoveRunAngle")},
}
COMPARE = dict(eq_expr='==', ne_expr='!=', lt_expr='<', le_expr='<=', gt_expr='>', ge_expr='>=')
BINARY = dict(COMPARE, plus_expr='+', minus_expr='-', mult_expr='*', rdiv_expr='/',
              bit_and_expr='&', bit_ior_expr='|', bit_xor_expr='^', lshift_expr='<<', rshift_expr='>>')
COPY = {'integer_cst', 'real_cst', 'ssa_name', 'nop_expr', 'convert_expr'}
JUMP = re.compile(r'goto <bb (\d+)>;(?: \[[^]]+\])?')
LOCATION = re.compile(r'\[program\.c(?:pp)?:(\d+)(?::\d+)?(?: discrim \d+)?\] ')
SSA = re.compile(r'([A-Za-z_][A-Za-z_0-9]*)?_\d+')
NUMBER = re.compile(r'-?\d+(?:\.\d+)?(?:e[+-]?\d+)?')
DECL = re.compile(r'((?:(?:short|long|unsigned|signed) )*(?:int|float|double|char|bool|_Bool)) ([a-zA-Z_]\w*);')


def lower(ir, catalog):
    funcs = re.split(r'^;; Function ', ir, flags=re.M)
    if len(funcs) != 2 or not funcs[1].startswith('task1 (task1,'):
        raise ValueError('E6 Play: task1()')
    parts = re.split(r'^  <bb (\d+)>[^:\n]*?(?:\[local count: \d+\])?:[ \t]*$', funcs[1], flags=re.M)
    if len(parts) < 3 or not parts[-1].rstrip().endswith('}'):
        raise ValueError('E6 Play: GCC / task1()')
    parts[-1] = parts[-1].rstrip()[:-1]
    blocks = dict(zip(parts[1::2], parts[2::2]))
    if len(blocks) * 2 + 1 != len(parts) or len(blocks) > 80:
        raise ValueError('E6 Play: CFG')
    types = {}
    for entry in parts[0].splitlines():
        decl = DECL.fullmatch(entry.strip())
        if decl:
            types[decl[2]] = decl[1]
    line = '?'
    methods = {}
    names, defined, used = {}, set(), set()
    edges, merges = {b: set() for b in blocks}, {}
    output = []
    indent = ' '
    multi = len(blocks) > 1 or 'goto <bb ' in parts[-1]

    def error(detail):
        raise ValueError(f'E6 Play · task1() · {line} · {detail[:90]}')

    def name(x):
        if not SSA.fullmatch(x):
            error(x)
        return names.setdefault(x, f'v{len(names)}')

    def value(x):
        if NUMBER.fullmatch(x):
            numeric = float(x) if '.' in x or 'e' in x else int(x)
            if not math.isfinite(numeric):
                error(x)
            return repr(numeric)
        used.add(x)
        return name(x)

    def target(x):
        if x in defined:
            error(x)
        defined.add(x)
        return name(x)

    def assign(x, expr):
        dst = target(x)
        kind = types.get(x, types.get(x.rsplit('_', 1)[0], ''))
        if not kind or 'long long' in kind:
            error(x)
        if 'unsigned' in kind:
            bits = 8 if 'char' in kind else 16 if 'short' in kind else 32
            expr = f'({expr})&{(1 << bits) - 1}'
        elif 'char' in kind or 'short' in kind:
            mask = 128 if 'char' in kind else 32768
            expr = f'((({expr})+{mask})&{mask*2-1})-{mask}'
        emit(dst + '=' + expr)

    def emit(s):
        output.append(indent + s)

    def goto(dst):
        if dst not in blocks:
            error('goto')
        edges[dst].add(block)
        emit(f'd,p={block},{dst}')

    def expression(op, a, b, c):
        if c != 'NULL':
            error(op)
        if op in BINARY:
            return f'{value(a)}{BINARY[op]}{value(b)}'
        if op in ('min_expr', 'max_expr'):
            return f'{op[:3]}({value(a)},{value(b)})'
        if b != 'NULL':
            error(op)
        if op in COPY:
            return value(a)
        if op in ('negate_expr', 'bit_not_expr'):
            return ('-' if op == 'negate_expr' else '~') + value(a)
        func = {'float_expr': 'float', 'fix_trunc_expr': 'int', 'abs_expr': 'abs'}.get(op)
        if not func:
            error(op)
        return f'{func}({value(a)})'

    if multi:
        emit('d,p=0,' + next(iter(blocks)))
        emit('while True:')
    for index, (block, body) in enumerate(blocks.items()):
        if multi:
            indent = '  '
            emit('if p==' + block + ':')
            indent = '   '
        statements = [s.strip() for s in body.splitlines() if s.strip()]
        phi, incoming = [], {}
        while statements and statements[0].startswith('# gimple_phi '):
            phi_match = re.fullmatch(r'# gimple_phi <([^<>]+)>', LOCATION.sub('', statements.pop(0)))
            if not phi_match:
                error('phi')
            dst, *items = phi_match[1].split(', ')
            phi.append(target(dst))
            for item in items:
                pair = re.fullmatch(r'([^()]+)\((\d+)\)', item)
                if not pair:
                    error('phi')
                incoming.setdefault(pair[2], []).append(value(pair[1]))
        if phi:
            merges[block] = set(incoming)
            for prev, values in incoming.items():
                if len(values) != len(phi):
                    error('phi')
                emit(f'if d=={prev}: ' + ','.join(phi) + '=' + ','.join(values))
        end = False
        while statements:
            raw = statements.pop(0)
            loc = LOCATION.match(raw)
            if loc:
                line = loc[1]
            stmt = LOCATION.sub('', raw)
            if end:
                error(stmt)
            jump = JUMP.fullmatch(stmt)
            if jump:
                goto(jump[1])
                end = True
                continue
            if stmt == 'gimple_return <NULL>':
                emit('return')
                end = True
                continue
            match = re.fullmatch(r'gimple_(call|assign|cond) <([^<>]+)>(?: \[tail call\])?', stmt)
            if not match:
                error(stmt)
            fields = match[2].split(', ')
            if match[1] == 'call' and len(fields) >= 2:
                func, dst, *args = fields
                if func not in API or func not in catalog:
                    error(func)
                params = catalog[func]['parameters'].strip()
                argc = 0 if params in ('', 'void') else len(params.split(','))
                if len(args) != argc:
                    error(func)
                actual = []
                for index, (arg, param) in enumerate(zip(args, params.split(','))):
                    if '*' not in param:
                        actual.append(value(arg))
                        continue
                    choices = DRIVE_OPTIONS.get((func, index), ())
                    selector = next((choice for choice in choices if arg == '"' + choice + '"'), None)
                    if selector is None:
                        error(func)
                    actual.append(repr(selector))
                method = methods.setdefault(func, f'f{len(methods)}')
                call = method + '(' + ','.join(actual) + ')'
                if dst == 'NULL':
                    emit(call)
                else:
                    assign(dst, call)
            elif match[1] == 'assign' and len(fields) == 5:
                op, dst, a, b, c = fields
                assign(dst, expression(op, a, b, c))
            elif match[1] == 'cond' and len(fields) == 5 and len(statements) == 3:
                op, a, b, t, f = fields
                yes, no = JUMP.fullmatch(statements[0]), JUMP.fullmatch(statements[2])
                if op not in COMPARE or (t, f) != ('NULL', 'NULL') or not yes or not no or statements[1] != 'else':
                    error(op)
                emit('if ' + value(a) + COMPARE[op] + value(b) + ':')
                indent += ' '
                goto(yes[1])
                indent = indent[:-1]
                emit('else:')
                indent += ' '
                goto(no[1])
                indent = indent[:-1]
                statements.clear()
                end = True
            else:
                error(stmt)
        if not end:
            if index + 1 >= len(blocks):
                error('return')
            goto(list(blocks)[index+1])
        if multi:
            emit('continue')
    if used - defined or any(edges[key] != pred for key, pred in merges.items()):
        error('SSA')
    if not methods:
        error('task1()')
    modules = sorted({API[k] for k in methods} | {'rcu'})
    lines = ['# RoboMost E6 Play', *['import ' + m for m in modules],
             *[f'{var}={API[k]}.{k}' for k, var in methods.items()],
             '_rm_stop=rcu.SetRcuStop', 'def _rm_run():', *output,
             'try:', " print('RM:E6:BEGIN')", ' _rm_run()', 'except:', ' _rm_stop()', ' raise',
             "print('RM:E6:END')"]
    script = '\n'.join(lines) + '\n'
    if len(script.encode('ascii')) > 12288:
        error('> 12 KiB')
    compile(script, '<E6>', 'exec')
    return script
