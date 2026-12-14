"""Lower the Python emitted by the visual E6 editors to GNU C99."""

import ast
import json
import re


BUILTIN = {'abs': 'fabs', 'int': '(int)', 'float': '(double)', 'bool': '(bool)',
           'min': 'fmin', 'max': 'fmax', 'pow': 'pow', 'round': 'round'}
LIBRARY = {'rcu', 'motor', 'sensor', 'move', 'servo', 'display', 'aicam', 'bluetooth', 'sound', 'led',
           'i2c', 'trace', 'ai', 'actuator', 'rf', 'iot'}
MATH = {'acos', 'asin', 'atan', 'atan2', 'ceil', 'cos', 'exp', 'floor', 'fmod', 'log', 'log10', 'pow', 'sin', 'sqrt', 'tan'}
RANGES = {'range', '_zm_range', '_diagram_range'}
INDEXES = {'_zm_index': 1, '_diagram_index': 0}
OPERATORS = {ast.Add: '+', ast.Sub: '-', ast.Mult: '*', ast.Div: '/', ast.BitAnd: '&', ast.BitOr: '|',
             ast.BitXor: '^', ast.LShift: '<<', ast.RShift: '>>', ast.Eq: '==', ast.NotEq: '!=',
             ast.Lt: '<', ast.LtE: '<=', ast.Gt: '>', ast.GtE: '>=', ast.And: '&&', ast.Or: '||',
             ast.UAdd: '+', ast.USub: '-', ast.Not: '!', ast.Invert: '~'}


def name(identifier):
    return 'rm_' + ''.join(c if c.isascii() and (c.isalnum() or c == '_') else f'_u{ord(c):x}_'
                           for c in identifier)


def instructions(body):
    for node in body:
        yield node
        if isinstance(node, (ast.If, ast.While, ast.For)):
            yield from instructions(node.body)
            yield from instructions(node.orelse)


class Generator:
    def __init__(self, tree, catalog):
        self.catalog = catalog
        self.functions = {node.name: node for node in tree.body if isinstance(node, ast.FunctionDef)
                          and node.name not in RANGES and node.name not in INDEXES}
        self.top = [node for node in tree.body if not isinstance(node, ast.FunctionDef)]
        self.globals = self.variables(self.top)
        self.rows = []
        self.count = 0

    def error(self, node):
        raise ValueError(f'Строка {node.lineno}: конструкция «{ast.unparse(node).splitlines()[0][:100]}» недоступна при генерации C/C++ для выбранного контроллера.')

    def returned(self, node):
        return any(isinstance(item, ast.Return) and item.value is not None for item in instructions(node.body))

    def variables(self, body):
        variables = {}
        for node in instructions(body):
            target = None
            value = None
            if isinstance(node, ast.Assign) and len(node.targets) == 1:
                target, value = node.targets[0], node.value
            elif isinstance(node, (ast.AugAssign, ast.For)):
                target = node.target
            if isinstance(target, ast.Name):
                current = variables.get(target.id, '')
                if isinstance(value, (ast.List, ast.Tuple)):
                    length = max(1, len(value.elts))
                    if current and current != f'list:{length}':
                        self.error(node)
                    variables[target.id] = f'list:{length}'
                elif isinstance(value, ast.Constant) and isinstance(value.value, str):
                    if current and current != 'string':
                        self.error(node)
                    variables[target.id] = 'string'
                else:
                    variables.setdefault(target.id, 'number')
        return variables

    def expression(self, node):
        e = self.expression
        if isinstance(node, ast.Constant):
            if isinstance(node.value, bool):
                return 'true' if node.value else 'false'
            if isinstance(node.value, (int, float)):
                return repr(node.value)
            if node.value is None:
                return '0'
            if isinstance(node.value, str):
                encoded = json.dumps(node.value, ensure_ascii=False)
                return re.sub(r'\\u00([0-1][0-9a-f])', lambda m: f'\\{int(m[1], 16):03o}', encoded)
        if isinstance(node, ast.Name):
            return name(node.id)
        if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name) and node.value.id == 'math':
            constants = {'pi': '3.14159265358979323846', 'e': '2.71828182845904523536', 'inf': 'INFINITY'}
            if node.attr in constants:
                return constants[node.attr]
        if isinstance(node, ast.BinOp):
            left, right = e(node.left), e(node.right)
            if isinstance(node.op, (ast.Mod, ast.Pow, ast.FloorDiv)):
                fn = {ast.Mod: 'rm_mod', ast.Pow: 'pow', ast.FloorDiv: 'rm_floor_div'}[type(node.op)]
                return f'{fn}({left}, {right})'
            if type(node.op) in OPERATORS:
                if isinstance(node.op, (ast.BitAnd, ast.BitOr, ast.BitXor, ast.LShift, ast.RShift)):
                    left, right = f'(long)({left})', f'(long)({right})'
                if isinstance(node.op, ast.Div):
                    left = f'(double)({left})'
                return f'({left} {OPERATORS[type(node.op)]} {right})'
        if isinstance(node, ast.UnaryOp) and type(node.op) in OPERATORS:
            value = e(node.operand)
            if isinstance(node.op, ast.Invert):
                value = '(long)(' + value + ')'
            return f'({OPERATORS[type(node.op)]}{value})'
        if isinstance(node, ast.BoolOp):
            return '(' + (' ' + OPERATORS[type(node.op)] + ' ').join(map(e, node.values)) + ')'
        if isinstance(node, ast.Compare) and all(type(op) in OPERATORS for op in node.ops):
            if len(node.ops) != 1 and any(not isinstance(n, (ast.Name, ast.Constant)) for n in node.comparators[:-1]):
                self.error(node)
            operands = [e(node.left), *map(e, node.comparators)]
            return '(' + ' && '.join(f'({a} {OPERATORS[type(op)]} {b})'
                                      for a, op, b in zip(operands, node.ops, operands[1:])) + ')'
        if isinstance(node, ast.IfExp):
            return f'({e(node.test)} ? {e(node.body)} : {e(node.orelse)})'
        if isinstance(node, ast.Subscript) and not isinstance(node.slice, ast.Slice):
            return f'{e(node.value)}[(int)({e(node.slice)})]'
        if isinstance(node, ast.Call) and not node.keywords:
            target = node.func
            args = list(map(e, node.args))
            if isinstance(target, ast.Name):
                ident = target.id
                if ident == 'len' and len(args) == 1 and isinstance(node.args[0], ast.Name):
                    return f'(sizeof({args[0]}) / sizeof({args[0]}[0]))'
                if ident in INDEXES and len(args) == 1:
                    return f'((int)({args[0]}) - {INDEXES[ident]})'
                if ident in self.functions:
                    return f'{name(ident)}({", ".join(args)})'
                if ident in ('print', 'str', 'input'):
                    self.error(node)
                if ident in ('min', 'max') and len(args) >= 2:
                    result = args[0]
                    for arg in args[1:]:
                        result = f'{BUILTIN[ident]}({result}, {arg})'
                    return result
                if ident in BUILTIN:
                    return f'{BUILTIN[ident]}({", ".join(args)})'
            if isinstance(target, ast.Attribute) and isinstance(target.value, ast.Name):
                ident = target.attr
                if target.value.id == 'math' and ident in ('radians', 'degrees') and len(args) == 1:
                    rate = '0.01745329251994329577' if ident == 'radians' else '57.295779513082320877'
                    return f'(({args[0]}) * {rate})'
                if target.value.id == 'math' and ident in MATH:
                    return f'{ident}({", ".join(args)})'
                if target.value.id == 'time' and ident == 'sleep' and len(args) == 1:
                    return f'SetWaitForTime({args[0]})'
                if target.value.id in LIBRARY:
                    if ident == 'SetRcuStop' and not args:
                        ident = 'Stop'
                    spec = self.catalog.get(ident)
                    if not spec or spec.get('unavailable'):
                        self.error(node)
                    types = [] if spec['parameters'] in ('', 'void') else spec['parameters'].split(',')
                    if len(args) != len(types):
                        self.error(node)
                    for i, parameter in enumerate(types):
                        if '*' in parameter and re.search(r'char|int8_t', parameter):
                            prefix = parameter[:parameter.index('*') + 1].strip()
                            args[i] = f'({prefix})({args[i]})'
                    return f'{ident}({", ".join(args)})'
        self.error(node)

    def line(self, level, text=''):
        self.rows.append('    ' * level + text if text else '')

    def declarations(self, variables, level):
        for variable, kind in variables.items():
            ident = name(variable)
            if kind.startswith('list:'):
                self.line(level, f'double {ident}[{kind.split(":")[1]}] = {{0}};')
            elif kind == 'string':
                self.line(level, f'const char *{ident} = "";')
            else:
                self.line(level, f'double {ident} = 0;')

    def statement(self, node, level):
        e = self.expression
        line = lambda code: self.line(level, code)
        if isinstance(node, (ast.Pass, ast.Global, ast.Import, ast.ImportFrom)):
            return
        if isinstance(node, ast.Expr):
            if not isinstance(node.value, ast.Constant):
                line(f'{e(node.value)};')
            return
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], (ast.Name, ast.Subscript)):
            target = e(node.targets[0])
            if isinstance(node.value, (ast.List, ast.Tuple)):
                for index, value in enumerate(node.value.elts):
                    line(f'{target}[{index}] = {e(value)};')
            else:
                line(f'{target} = {e(node.value)};')
            return
        if isinstance(node, ast.AugAssign) and type(node.op) in OPERATORS:
            target = e(node.target)
            rhs = ast.copy_location(ast.BinOp(left=node.target, op=node.op, right=node.value), node)
            line(f'{target} = {e(rhs)};')
            return
        if isinstance(node, (ast.Return, ast.Break, ast.Continue)):
            if isinstance(node, ast.Return):
                line('return' + (' ' + e(node.value) if node.value is not None else '') + ';')
            else:
                line(type(node).__name__.lower() + ';')
            return
        if isinstance(node, (ast.If, ast.While)):
            if isinstance(node, ast.While) and node.orelse:
                self.error(node)
            line(f'{type(node).__name__.lower()} ({e(node.test)}) {{')
            self.block(node.body, level + 1)
            if node.orelse:
                line('} else {')
                self.block(node.orelse, level + 1)
            line('}')
            return
        if isinstance(node, ast.For) and isinstance(node.target, ast.Name) and not node.orelse and \
                isinstance(node.iter, ast.Call) and isinstance(node.iter.func, ast.Name) and node.iter.func.id in RANGES:
            args = list(map(e, node.iter.args))
            kind = node.iter.func.id
            if len(args) not in ((1, 2, 3) if kind == 'range' else (3,)) or node.iter.keywords:
                self.error(node)
            start, end, step = ['0', *args, '1'] if len(args) == 1 else [*args, '1'] if len(args) == 2 else args
            self.count += 1
            suffix = self.count
            target = e(node.target)
            start_name, end_name, step_name = f'rm_start_{suffix}', f'rm_end_{suffix}', f'rm_step_{suffix}'
            line('{')
            type_name = 'long' if kind == 'range' else 'double'
            self.line(level + 1, f'{type_name} {start_name} = ({start}), {end_name} = ({end}), {step_name} = ({step});')
            if kind == '_zm_range':
                self.line(level + 1, f'{step_name} = {start_name} <= {end_name} ? fabs({step_name}) : -fabs({step_name});')
            positive, negative = ('<=', '>=') if kind == '_zm_range' else ('<', '>')
            self.line(level + 1, f'for ({target} = {start_name}; {step_name} != 0 && '
                      f'({step_name} > 0 ? {target} {positive} {end_name} : {target} {negative} {end_name}); '
                      f'{target} += {step_name}) {{')
            self.block(node.body, level + 2)
            self.line(level + 1, '}')
            line('}')
            return
        self.error(node)

    def block(self, body, level):
        for node in body:
            self.statement(node, level)

    def signature(self, node):
        args = node.args
        if args.defaults or args.kwonlyargs or args.vararg or args.kwarg or args.posonlyargs or node.decorator_list:
            self.error(node)
        result = 'double' if self.returned(node) else 'void'
        parameters = ', '.join('double ' + name(arg.arg) for arg in args.args) or 'void'
        return f'static {result} {name(node.name)}({parameters})'

    def build(self):
        self.rows = ['#define _TASK_1_ 1', '#include "zmrobo.h"', '#include <stdbool.h>', '#include <math.h>', '',
                     'static double rm_floor_div(double a, double b) { return floor(a / b); }',
                     'static double rm_mod(double a, double b) { return a - floor(a / b) * b; }', '']
        self.declarations(self.globals, 0)
        for function in self.functions.values():
            self.line(0, self.signature(function) + ';')
        for function in self.functions.values():
            self.line(0)
            self.line(0, self.signature(function) + ' {')
            globals_here = {n for s in instructions(function.body) if isinstance(s, ast.Global) for n in s.names}
            locals_here = self.variables(function.body)
            for variable in (*globals_here, *(arg.arg for arg in function.args.args)):
                locals_here.pop(variable, None)
            self.declarations(locals_here, 1)
            self.block(function.body, 1)
            if self.returned(function):
                self.line(1, 'return 0;')
            self.line(0, '}')
        self.line(0)
        self.line(0, 'void task1(void) {')
        self.block(self.top, 1)
        self.line(0, '}')
        return '\n'.join(self.rows) + '\n'


def generate(source, catalog):
    return Generator(ast.parse(source), catalog).build()
