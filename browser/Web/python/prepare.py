"""Prepare a device-only ZMROBO program without changing the saved project."""
import ast
import builtins
import hashlib
import io
import json
import keyword
import re
import sys
import tokenize
import unicodedata


_RU = dict(zip(
    'абвгдеёжзийклмнопрстуфхцчшщъыьэюя',
    ('a', 'b', 'v', 'g', 'd', 'e', 'yo', 'zh', 'z', 'i', 'y', 'k', 'l', 'm',
     'n', 'o', 'p', 'r', 's', 't', 'u', 'f', 'kh', 'ts', 'ch', 'sh', 'shch',
     '', 'y', '', 'e', 'yu', 'ya'),
))
_RU.update({letter.upper(): latin.capitalize() for letter, latin in tuple(_RU.items())})
_DEVICE_NAMES = {'gyro_lib', 'main', 'boot'}
_WINDOWS_RESERVED = re.compile(r'(?i)^(?:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)')


def _latin(value):
    letters = []
    for letter in value:
        if letter.isascii():
            letters.append(letter)
        elif letter in _RU:
            letters.append(_RU[letter])
        elif unicodedata.category(letter).startswith('M'):
            continue
        else:
            plain = ''.join(char for char in unicodedata.normalize('NFKD', letter)
                            if char.isascii() and char.isalnum())
            letters.append(plain or f'u{ord(letter):x}')
    return ''.join(letters)


def _device_filename(filename):
    if (not isinstance(filename, str) or len(filename) <= 3 or not filename.lower().endswith('.py')
            or re.search(r'[\\/:*?"<>|\x00-\x1f]', filename) or _WINDOWS_RESERVED.match(filename)):
        raise ValueError('Укажи корректное имя Python-файла без пути и запрещённых символов.')
    if filename.isascii():
        return filename
    stem, suffix = filename[:-3], filename[-3:]
    plain = re.sub(r'[^A-Za-z0-9_]+', '_', _latin(unicodedata.normalize('NFC', stem))).strip('_')
    if not plain or plain[0].isdigit():
        plain = 'program' + ('_' + plain if plain else '')
    elif plain.lower() in _DEVICE_NAMES or _WINDOWS_RESERVED.match(plain):
        plain = 'program_' + plain
    return plain[:50] + suffix


def _identifier_names(names, reserved):
    used = set(reserved)
    used.update(dir(builtins))
    used.update(keyword.kwlist)
    used.update(getattr(keyword, 'softkwlist', ()))
    used.update(_DEVICE_NAMES)
    replacements = {}
    for name in sorted(names):
        if name.isascii() and not keyword.iskeyword(name) and not getattr(keyword, 'issoftkeyword', lambda _: False)(name):
            continue
        stem = _latin(name)
        if not stem or stem == '_':
            stem = 'identifier'
        elif stem[0].isdigit():
            stem = '_' + stem
        candidate = stem
        suffix = 2
        while candidate in used:
            candidate = f'{stem}_{suffix}'
            suffix += 1
        used.add(candidate)
        replacements[name] = candidate
    return replacements


def _external_names(tree):
    nodes = list(ast.walk(tree))
    imports = []
    bindings = set()
    members = {node.attr for node in nodes
               if isinstance(node, ast.Attribute) and isinstance(node.ctx, (ast.Store, ast.Del))}
    parameters = {node.arg for node in nodes if isinstance(node, ast.arg)}
    for node in nodes:
        if isinstance(node, ast.ClassDef):
            for statement in node.body:
                if isinstance(statement, (ast.FunctionDef, ast.AsyncFunctionDef, ast.ClassDef)):
                    members.add(statement.name)
                elif isinstance(statement, (ast.Assign, ast.AnnAssign)):
                    targets = statement.targets if isinstance(statement, ast.Assign) else [statement.target]
                    members.update(target.id for target in targets if isinstance(target, ast.Name))
        elif isinstance(node, (ast.Import, ast.ImportFrom)):
            if isinstance(node, ast.ImportFrom):
                first = node.names[0]
                imports.append(((node.lineno, node.col_offset), (first.lineno, first.col_offset), False))
            for alias in node.names:
                start = (alias.lineno, alias.col_offset)
                end = (alias.end_lineno, alias.end_col_offset)
                if alias.asname is None:
                    bindings.add(alias.name.split('.', 1)[0])
                imports.append((start, end, alias.asname is not None))
    attributes = {(node.end_lineno, node.end_col_offset) for node in nodes
                  if isinstance(node, ast.Attribute) and node.attr not in members}
    arguments = {(node.lineno, node.col_offset) for node in nodes
                 if isinstance(node, ast.keyword) and node.arg not in parameters}
    return imports, bindings, attributes, arguments


def _device_source(source):
    if not isinstance(source, str):
        raise ValueError('Открой программу Python перед загрузкой.')
    if source.isascii():
        return source

    # Normalize line endings for token positions only. Reuse offsets into the
    # original source so comments, strings and CRLF are copied verbatim.
    lines = re.split(r'(?<=\n)|(?<=\r)(?!\n)', source)
    starts = [0]
    for line in lines:
        starts.append(starts[-1] + len(line))
    bom = source.startswith('\ufeff')
    original = source[bom:]
    tree = ast.parse(original)
    if sys.version_info < (3, 12):
        # Older tokenizers hide expression tokens inside an entire f-string.
        # Diagnose those expressions instead of uploading inconsistent names.
        if any(isinstance(expr, ast.FormattedValue) and any(
                isinstance(node, ast.Name) and not node.id.isascii()
                or isinstance(node, ast.Attribute) and not node.attr.isascii()
                or isinstance(node, ast.keyword) and node.arg is not None and not node.arg.isascii()
                for node in ast.walk(expr.value)) for expr in ast.walk(tree)):
            raise ValueError('Для латинизации имён внутри f-строк нужен Python 3.12 или новее.')

    imports, bindings, attributes, arguments = _external_names(tree)
    token_source = original.replace('\r\n', '\n').replace('\r', '\n')
    candidates = []
    names = set()
    reserved = set()
    for token in tokenize.generate_tokens(io.StringIO(token_source).readline):
        if token.type != tokenize.NAME:
            continue
        if token.string.isascii():
            reserved.add(token.string)
            continue
        name = unicodedata.normalize('NFKC', token.string)
        if name.isascii():
            reserved.add(name)
        line = token.line
        start = (token.start[0], len(line[:token.start[1]].encode('utf-8')))
        end = (token.end[0], len(line[:token.end[1]].encode('utf-8')))
        if (name in bindings or end in attributes or start in arguments
                or any(first <= start < last and not (alias and end == last) for first, last, alias in imports)):
            continue
        names.add(name)
        candidates.append((token, name))
    replacements = _identifier_names(names, reserved)
    parts = []
    last = 0
    for token, name in candidates:
        start = starts[token.start[0] - 1] + token.start[1] + int(bom and token.start[0] == 1)
        end = starts[token.end[0] - 1] + token.end[1] + int(bom and token.end[0] == 1)
        parts.extend((source[last:start], replacements.get(name, name)))
        last = end
    if not parts:
        return source
    parts.append(source[last:])
    translated = ''.join(parts)
    ast.parse(translated[bom:])
    return translated


def prepare_program(filename, source):
    return _device_filename(filename), _device_source(source)


def main():
    try:
        request = json.loads(sys.stdin.buffer.readline())
        filename, source = prepare_program(request['filename'], request['source'])
        result = dict(ok=True, filename=filename, source=source)
        if filename != request['filename']:
            origin = request.get('origin') or request['filename']
            # Keep ownership with the copy on the controller, away from its displayed name.
            result['owner'] = hashlib.sha256(origin.encode('utf-8')).hexdigest()[:32]
    except (SyntaxError, tokenize.TokenError) as error:
        line = getattr(error, 'lineno', None) or (error.args[1][0] if isinstance(error, tokenize.TokenError) else None)
        detail = f' Строка {line}.' if line else ''
        result = dict(ok=False, error='Не удалось разобрать Python-код для загрузки.' + detail)
    except (KeyError, TypeError, ValueError, RecursionError) as error:
        result = dict(ok=False, error=str(error))
    print(json.dumps(result, ensure_ascii=True), flush=True)


if __name__ == '__main__':
    main()
