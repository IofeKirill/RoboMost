"""Native C and C++ builds for ZMROBO controllers."""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent
DATA = ROOT.parents[2]
CATALOG = DATA / 'resources/zmrobo/e6-c/commands.json'
SDK = ROOT / 'sdk'
ARM_FLAGS = ('-mcpu=cortex-m4', '-mthumb', '-mfpu=fpv4-sp-d16', '-mfloat-abi=hard')


BOARDS = {
    'E6': (ARM_FLAGS, 0x20020000, 0x080E0000, 128 * 1024),
    'M6': (ARM_FLAGS, 0x20020000, 0x080E0000, 128 * 1024),
    'E7': (('-mcpu=cortex-m7', '-mthumb', '-mfpu=fpv5-d16', '-mfloat-abi=hard'),
           0x24080000, 0x081A0000, 256 * 1024),
}


def commands(board='E6'):
    if board not in BOARDS:
        raise ValueError(f'ZMROBO: {board}?')
    catalog = ROOT / 'boards' / board / 'commands.json'
    return {entry['name']: entry for entry in json.loads(catalog.read_bytes())}


def c_code(source):
    return re.sub(r'/\*[\s\S]*?\*/|//[^\r\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
                  lambda match: re.sub(r'[^\r\n]', ' ', match[0]), source)


def used_commands(source, catalog):
    tokens = set(re.findall(r'\b[A-Za-z_]\w*\b', c_code(source)))
    selected = tokens.intersection(catalog)
    pending = list(selected)
    while pending:
        name = pending.pop()
        entry = catalog[name]
        if entry.get('unavailable'):
            raise ValueError(f'Команда {name} недоступна в C-библиотеке E6.')
        for dependency in entry['dependencies']:
            if dependency not in selected:
                selected.add(dependency)
                pending.append(dependency)
    return selected


def task_definitions(source):
    definitions = dict(re.findall(r'^\s*#\s*define\s+(_TASK_[1-8]_)\s+([01])\b',
                                  c_code(source), re.MULTILINE))
    return definitions or {'_TASK_1_': '1'}


def executable(name, directory=None):
    if directory:
        path = Path(directory) / (name + ('.exe' if os.name == 'nt' else ''))
        if path.is_file():
            return str(path)
        raise ValueError(f'Не найден компилятор {path}.')
    path = shutil.which(name)
    if path:
        return path
    raise ValueError(f'Не найден {name}. Установи компонент ZMROBO с компилятором.')


def arm_tool(name):
    installed = DATA / 'toolchains/e6/bin'
    override = os.environ.get('ROBOMOST_E6_ARM_BIN')
    return executable('arm-none-eabi-' + name, override or (installed if installed.is_dir() else None))


def run_tool(cwd, executable_path, args):
    run = subprocess.run([executable_path, *map(str, args)], cwd=cwd,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=100,
                         encoding='utf-8', errors='replace',
                         creationflags=getattr(subprocess, 'CREATE_NO_WINDOW', 0))
    if run.returncode:
        raise ValueError(run.stdout.strip() or f'Компилятор завершился с кодом {run.returncode}.')
    if run.stdout.strip():
        print(run.stdout.rstrip(), file=sys.stderr)


def include(path):
    filename = str(path.as_posix())
    if any(c in filename for c in ('\n', '\r', '"')):
        raise ValueError('Недопустимый путь к исходному файлу C.')
    return f'#include "{filename}"\n'


def legacy_e6(source_path, output):
    source_path = source_path.resolve()
    source = source_path.read_text(encoding='utf-8-sig')
    catalog = {e['name']: e for e in json.loads(CATALOG.read_bytes())}
    selected = used_commands(source, catalog)
    definitions = task_definitions(source)
    wrapper = ''.join(f'#define {k} {v}\n' for k, v in definitions.items())
    wrapper += ''.join(f'#define {command["macro"]} 1\n' for name, command in catalog.items() if name in selected)
    wrapper += '#include "JMLib.c"\n' + include(source_path)
    gcc = arm_tool('gcc')
    with tempfile.TemporaryDirectory(prefix='robomost-e6-') as name:
        work = Path(name)
        (work / 'wrapper.c').write_text(wrapper, encoding='utf-8')
        run_tool(work, gcc, ['-I', SDK, '-I', source_path.parent, *ARM_FLAGS, '-Os', '-fsigned-char',
                             '-w', '-gdwarf-2', '-ffunction-sections', '-fcommon', '-fgnu89-inline',
                             '-DF_CPU=168000000UL', '-std=gnu99', '-c', 'wrapper.c', '-o', 'program.o'])
        objects = sorted(p for p in (SDK / 'o').glob('*.o') if p.name != 'main.o')
        args = [*ARM_FLAGS, '-specs=nano.specs', '-T', SDK / 'o/STM32F407VGTx_FLASH.ld',
                '-Wl,--gc-sections', '-Wl,-Map=program.map,-cref', *objects, 'program.o',
                '-lc', '-lm', '-lnosys', '-o', 'program.elf']
        (work / 'link.rsp').write_text('\n'.join('"' + str(arg).replace('\\', '/') + '"' for arg in args),
                                       encoding='utf-8')
        run_tool(work, gcc, ['@link.rsp'])
        run_tool(work, arm_tool('objcopy'), ['-O', 'binary', 'program.elf', 'program.bin'])
        result = (work / 'program.bin').read_bytes()
    if not 8 <= len(result) <= 128 * 1024:
        raise ValueError(f'Недопустимый размер программы E6: {len(result)} байт.')
    stack, reset = struct.unpack_from('<II', result)
    if stack != 0x20020000 or not 0x080E0000 <= reset < 0x08100000 or not reset & 1:
        raise ValueError('Недопустимая таблица векторов программы E6.')
    write_image(output, result)


def compile_brick(source_path, output, board='E6', language=None, debug=False):
    if debug and board != 'E6':
        raise ValueError('Play: E6 only.')
    if board not in BOARDS:
        raise ValueError(f'ZMROBO: {board}?')
    source_path = source_path.resolve()
    source = source_path.read_text(encoding='utf-8-sig')
    cpp = language == 'cpp' if language else source_path.suffix.lower() in ('.cc', '.cpp', '.cxx')
    tasks = task_definitions(source)
    if {key for key, on in tasks.items() if on == '1'} != {'_TASK_1_'}:
        if board == 'E6' and not cpp and not debug:
            return legacy_e6(source_path, output)
        raise ValueError(f'{board}: используй одну задачу task1().')
    flags, sp, base, size = BOARDS[board]
    sdk = ROOT / 'boards' / board
    options = (['-std=gnu++17', '-fno-exceptions', '-fno-rtti', '-fno-threadsafe-statics',
                '-fno-use-cxa-atexit'] if cpp else ['-std=gnu99', '-Werror=implicit-function-declaration'])
    with tempfile.TemporaryDirectory(prefix='robomost-arm-') as name:
        work = Path(name)
        # Keep the compiler and linker inputs relative, including in non-ASCII Windows profiles.
        for item in ('board.o', 'app.ld', 'zmrobo.h'):
            shutil.copyfile(sdk / item, work / item)
        file = 'program.cpp' if cpp else 'program.c'
        (work / file).write_text(source, encoding='utf-8')
        args = [*flags, '-Os', '-fsigned-char', '-ffunction-sections', '-fdata-sections',
                *options, '-I.', '-I', source_path.parent, '-include', 'zmrobo.h', file,
                '--specs=nano.specs', '-T', 'app.ld', '-Wl,--gc-sections', 'board.o',
                '-Wl,--start-group', '-lc', '-lm', '-lnosys', '-Wl,--end-group', '-o', 'program.elf']
        if debug:
            args.extend(['-fdump-tree-optimized-raw-lineno=play.ir', '-Werror=uninitialized',
                         '-Werror=maybe-uninitialized'])
        try:
            run_tool(work, arm_tool('gcc'), args)
        except ValueError as exc:
            raise ValueError(str(exc).replace(file, source_path.name)) from exc
        run_tool(work, arm_tool('objcopy'), ['-O', 'binary', 'program.elf', 'program.bin'])
        result = (work / 'program.bin').read_bytes()
        if debug:
            ir = (work / 'play.ir').read_text(encoding='utf-8')
    if not 8 <= len(result) <= size:
        raise ValueError(f'Недопустимый размер программы {board}: {len(result)} байт.')
    stack, reset = struct.unpack_from('<II', result)
    if stack != sp or not base <= reset < base + len(result) or not reset & 1:
        raise ValueError(f'Недопустимая таблица векторов программы {board}.')
    if debug:
        from play import lower
        return lower(ir, commands(board))
    write_image(output, result)


def write_image(output, result):
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, delete=False) as staging:
        temporary = Path(staging.name)
        staging.write(result)
    try:
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('action', choices=('brick', 'visual', 'launcher', 'play'))
    parser.add_argument('source', type=Path, nargs='?')
    parser.add_argument('output', type=Path, nargs='?')
    parser.add_argument('--board', choices=BOARDS, default='E6')
    parser.add_argument('--language', choices=('c', 'cpp'))
    args = parser.parse_args()
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8')
        sys.stderr.reconfigure(encoding='utf-8')
    try:
        if args.action == 'brick':
            compile_brick(args.source, args.output, args.board, args.language)
            print(args.output.stat().st_size)
        elif args.action == 'play':
            sys.stdout.write(compile_brick(args.source, None, args.board, args.language, debug=True))
        elif args.action == 'visual':
            from visual import generate
            sys.stdout.write(generate(sys.stdin.buffer.read().decode('utf-8'), commands(args.board)))
        else:
            from simulator import launcher
            sys.stdout.write(launcher(args.source, sys.stdin.buffer.read().decode('utf-8'), args.board, args.language))
    except (OSError, ValueError, SyntaxError, subprocess.TimeoutExpired) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.path.insert(0, str(ROOT))
    raise SystemExit(main())
