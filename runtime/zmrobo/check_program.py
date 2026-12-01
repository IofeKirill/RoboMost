"""Parse a program without importing or running user code; UTF-8 JSON in/out."""
import ast
import json
import sys
from difflib import get_close_matches
from pathlib import Path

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


def live_diagnostics(source, filename, commands):
    lines = source.split('\n')
    try:
        compile(source, filename, 'exec')
    except SyntaxError as error:
        detail = explain(error, filename)
        line = max(1, min(error.lineno or 1, len(lines)))
        start = (error.offset or 1) - 1
        end = ((getattr(error, 'end_offset', None) or 0) - 1
               if getattr(error, 'end_lineno', line) == line else len(lines[line - 1]))
        return [report(lines, line, start, end, detail['message'] + '\n' + detail['hint'])]
    if not commands:
        return []
    return command_diagnostics(ast.parse(source, filename), lines, commands)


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
