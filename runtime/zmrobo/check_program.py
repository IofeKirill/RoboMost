"""Parse a program without importing or running user code; UTF-8 JSON in/out."""
import ast
import builtins
import dis
import json
import sys
from difflib import get_close_matches
from pathlib import Path
from types import CodeType

sys.path.insert(0, str(Path(__file__).resolve().parent / 'simulator'))
from error_help import explain


def editor_columns(text, start, end):
    """Python addresses code points and Qt addresses UTF-16 code units."""
    return [len(text[:column].encode('utf-16-le', errors='surrogatepass')) // 2
            for column in (start, end)]


def report(lines, line, start, end, message):
    text = lines[line - 1]
    start = max(0, min(start, max(0, len(text) - 1)))
    end = min(len(text), max(start + 1, end))
    start, end = editor_columns(text, start, end)
    return {'line': line, 'start': start, 'end': end, 'message': message}


def command_diagnostics(tree, lines, commands):
    api = {}
    for command in commands:
        module, dot, name = command.partition('.')
        if dot and module.isidentifier() and name.isidentifier():
            api.setdefault(module, set()).add(name)

    imports = {}
    for statement in tree.body:
        if isinstance(statement, ast.Import):
            for item in statement.names:
                if item.name in api:
                    imports[item.asname or item.name] = item

    # Check definite module imports only. An assignment, parameter or other
    # binding of the same name may refer to a different object.
    for node in ast.walk(tree):
        if isinstance(node, ast.alias):
            name = node.asname or node.name.split('.', 1)[0]
            if imports.get(name) is not node:
                imports.pop(name, None)
        elif isinstance(node, ast.Name) and isinstance(node.ctx, (ast.Store, ast.Del)):
            imports.pop(node.id, None)
        elif isinstance(node, ast.arg):
            imports.pop(node.arg, None)
        elif isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef, ast.ExceptHandler)):
            imports.pop(node.name, None)
        elif type(node).__name__ in ('MatchAs', 'MatchStar'):
            imports.pop(node.name, None)
        elif type(node).__name__ == 'MatchMapping':
            imports.pop(node.rest, None)

    diagnostics = []
    for node in ast.walk(tree):
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute):
            attribute = node.func
            owner = attribute.value
            if not isinstance(owner, ast.Name) or owner.id not in imports:
                continue
            module = imports[owner.id].name
            name = attribute.attr
            if name in api[module]:
                continue
            line = attribute.end_lineno
            # AST offsets are in UTF-8 bytes. Scan back over the identifier in
            # the source to preserve both non-ASCII offsets and spelling.
            text = lines[line - 1].encode('utf-8')[:attribute.end_col_offset].decode('utf-8')
            end = len(text)
            start = end
            while start > 0 and ('_' + text[start - 1]).isidentifier():
                start -= 1
            diagnostics.extend(check_command(api[module], module, name, lines, line, start, end))
        elif isinstance(node, ast.ImportFrom) and node.level == 0 and node.module in api:
            for item in node.names:
                if item.name == '*' or item.name in api[node.module]:
                    continue
                line = item.lineno
                text = lines[line - 1]
                start = len(text.encode('utf-8')[:item.col_offset].decode('utf-8'))
                end = start
                while end < len(text) and ('_' + text[end]).isidentifier():
                    end += 1
                diagnostics.extend(check_command(api[node.module], node.module, item.name,
                                                 lines, line, start, end))
        if len(diagnostics) >= 50:
            break
    return diagnostics[:50]


def check_command(names, module, name, lines, line, start, end):
    matches = get_close_matches(name.casefold(),
                                [item.casefold() for item in sorted(names)], n=1, cutoff=0.75)
    if not matches:
        return []
    suggestion = next(item for item in sorted(names) if item.casefold() == matches[0])
    message = (f'Неизвестная команда «{module}.{name}».\n'
               f'Возможно, имелось в виду «{module}.{suggestion}».')
    return [report(lines, line, start, end, message)]


def undefined_names(code, tree, lines):
    # A star import or dynamic execution can supply names unavailable to the editor.
    nodes = list(ast.walk(tree))
    for node in nodes:
        if isinstance(node, ast.ImportFrom) and any(item.name == '*' for item in node.names):
            return []
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == 'exec':
            return []

    # The compiler already distinguishes locals, globals and captured variables,
    # including inside lambdas, classes and comprehensions. Inspect only loads
    # that must resolve against a namespace, without running any bytecode.
    scopes = [code]
    for scope in scopes:
        scopes.extend(item for item in scope.co_consts if isinstance(item, CodeType))
    instructions = [list(dis.get_instructions(scope)) for scope in scopes]
    module_names = set(vars(builtins)) | {'__file__', '__builtins__', '__package__', '__spec__',
                                         '__loader__', '__cached__', '__doc__'}
    module_names.update(item.argval for item in instructions[0] if item.opname == 'STORE_NAME')
    module_names.update(item.argval for scope in instructions for item in scope
                        if item.opname == 'STORE_GLOBAL')

    # Restrict diagnostics to names in the source. The compiler can also emit
    # synthetic loads such as __annotations__ in an annotated assignment.
    locations = {}
    for node in nodes:
        if isinstance(node, ast.Name) and isinstance(node.ctx, ast.Load):
            locations.setdefault((node.lineno, node.id), set()).add((node.col_offset, node.end_col_offset))

    unresolved = set()
    for scope in instructions:
        local_names = {item.argval for item in scope if item.opname == 'STORE_NAME'}
        line = None
        for item in scope:
            line = item.starts_line or line
            if item.opname not in ('LOAD_GLOBAL', 'LOAD_NAME') or item.argval in module_names:
                continue
            if item.opname == 'LOAD_NAME' and item.argval in local_names:
                continue
            position = getattr(item, 'positions', None)
            if position:
                columns = position.col_offset, position.end_col_offset
                if columns in locations.get((position.lineno, item.argval), ()):
                    unresolved.add((position.lineno, *columns, item.argval))
            # Before Python 3.11, use the AST range if the line has one match.
            elif len(locations.get((line, item.argval), ())) == 1:
                start, end = next(iter(locations[line, item.argval]))
                unresolved.add((line, start, end, item.argval))

    diagnostics = []
    for line, start_byte, end_byte, name in sorted(unresolved)[:50]:
        text = lines[line - 1].encode('utf-8')
        start = len(text[:start_byte].decode('utf-8'))
        end = len(text[:end_byte].decode('utf-8'))
        diagnostics.append(report(lines, line, start, end, f'Имя «{name}» не определено.'))
    return diagnostics


def live_diagnostics(source, filename, commands):
    lines = source.split('\n')
    try:
        code = compile(source, filename, 'exec', dont_inherit=True, optimize=0)
    except SyntaxError as error:
        detail = explain(error, filename)
        line = max(1, min(error.lineno or 1, len(lines)))
        start = (error.offset or 1) - 1
        end = ((getattr(error, 'end_offset', None) or 0) - 1
               if getattr(error, 'end_lineno', line) == line else len(lines[line - 1]))
        return [report(lines, line, start, end, detail['message'] + '\n' + detail['hint'])]
    tree = ast.parse(source, filename)
    missing = undefined_names(code, tree, lines)
    if commands:
        missing.extend(command_diagnostics(tree, lines, commands))
    return missing[:50]


if hasattr(sys.stdin, 'reconfigure'):
    sys.stdin.reconfigure(encoding='utf-8', errors='strict')
try:
    request = json.loads(sys.stdin.readline())
    raw_source = request['source']
    source = raw_source.lstrip('\ufeff')
    filename = request['filename']
    if request.get('live'):
        result = live_diagnostics(source, filename, request.get('commands', []))
        bom_columns = len(raw_source) - len(source)
        for diagnostic in result:
            if diagnostic['line'] == 1:
                diagnostic['start'] += bom_columns
                diagnostic['end'] += bom_columns
        print(json.dumps({'ok': True, 'diagnostics': result}), flush=True)
    else:
        compile(source, filename, 'exec')
        print(json.dumps({'ok': True}), flush=True)
except Exception as error:
    print(json.dumps({'ok': False, 'details': explain(error, (locals().get('request') or {}).get('filename'))}), flush=True)
    sys.exit(1)
