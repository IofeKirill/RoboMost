"""Compile user C to a host library and connect its E6 calls to the robot model."""

import ctypes as ct
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile

from builder import ROOT, DATA, commands, executable, include, run_tool, task_definitions, used_commands

MODULES = ('rcu', 'motor', 'sensor', 'move', 'servo', 'display', 'aicam', 'bluetooth', 'sound', 'trace', 'ai')
C_TYPES = {'void': None, 'char': ct.c_byte, 'signed char': ct.c_byte, 'unsigned char': ct.c_ubyte,
           'int': ct.c_int, 'unsigned': ct.c_uint, 'unsigned int': ct.c_uint,
           'short': ct.c_int16, 'long': ct.c_long, 'unsigned long': ct.c_ulong,
           'float': ct.c_float, 'double': ct.c_double, '_Bool': ct.c_bool}
for bits in (8, 16, 32, 64):
    C_TYPES['int%d_t' % bits] = getattr(ct, 'c_int%d' % bits)
    C_TYPES['uint%d_t' % bits] = getattr(ct, 'c_uint%d' % bits)
    C_TYPES['u%d' % bits] = C_TYPES['uint%d_t' % bits]
    C_TYPES['s%d' % bits] = C_TYPES['int%d_t' % bits]


def launcher(source_path, source, board='E6', language=None):
    return (f'import sys as _rm_sys\n_rm_sys.path.insert(0, {str(ROOT)!r})\n'
            'from simulator import run as _rm_c_run\n_rm_sys.path.pop(0)\n'
            f'_rm_c_run({str(source_path.resolve())!r}, {source!r}, {board!r}, {language!r})\n')


def parameters(signature):
    text = signature['parameters'].strip()
    if not text or text == 'void':
        return []
    result = []
    for parameter in text.split(','):
        match = re.fullmatch(r'(.+?)(\b[A-Za-z_]\w*)\s*(\[.*\])?', parameter.strip())
        if not match:
            raise ValueError(f'Неподдерживаемая сигнатура {signature["name"]}.')
        type_name, name, array = match.groups()
        result.append((type_name.strip() + (' *' if array else ''), name))
    return result


def c_type(name):
    name = ' '.join(name.replace('const', '').split())
    if '*' in name:
        return ct.c_void_p
    if name not in C_TYPES:
        raise ValueError(f'Неподдерживаемый тип аргумента C {name}.')
    return C_TYPES[name]


def callback_for(name, result_type, args, bridge, failures, strings):
    callback_type = ct.CFUNCTYPE(c_type(result_type), *(c_type(type_name) for type_name, _ in args))

    def invoke(*values):
        try:
            if name == 'Stop':
                return sys.modules['rcu'].SetRcuStop()
            fn = next((getattr(sys.modules[module], name, None) for module in MODULES
                       if module in sys.modules and callable(getattr(sys.modules[module], name, None))), None)
            if fn is None:
                raise ValueError(f'Команда {name} недоступна на этой модели.')
            cooked = []
            for (type_name, _), value in zip(args, values):
                if '*' in type_name:
                    if not re.search(r'char|int8_t', type_name):
                        raise ValueError(f'Команда {name} с указателем недоступна на этой модели.')
                    value = ct.string_at(value).decode('utf-8', 'replace') if value else ''
                cooked.append(value)
            if name == 'SetMoveInitialize' and len(cooked) == 3 and isinstance(cooked[2], int):
                cooked[2] = {0: 'no_reversal', 1: 'left_reversal', 2: 'right_reversal', 3: 'all_reversal'}.get(cooked[2], cooked[2])
            result = fn(*cooked)
            out = c_type(result_type)
            if out is ct.c_void_p:
                if result is None:
                    return None
                buffer = ct.create_string_buffer(str(result).encode('utf-8'))
                strings[name] = buffer
                return ct.addressof(buffer)
            if out is None:
                return None
            return float(result or 0) if out in (ct.c_float, ct.c_double) else int(result or 0)
        except BaseException as exc:
            failures.append(exc)
            bridge.rm_e6_abort()
            return None if c_type(result_type) is None else 0

    return callback_type(invoke)


def host_tool(cpp=False):
    override = os.environ.get('ROBOMOST_E6_HOST_CXX' if cpp else 'ROBOMOST_E6_HOST_CC')
    if override:
        return override
    for folder in (DATA / 'toolchains/e6-host/bin', DATA / 'toolchains/desktop/bin'):
        for name in (('g++.exe', 'g++') if cpp else ('gcc.exe', 'g++.exe', 'gcc', 'g++')):
            path = folder / name
            if path.is_file():
                return str(path)
    if sys.platform == 'darwin':
        driver = 'clang++' if cpp else 'clang'
        bundled = DATA / 'toolchains/desktop/bin' / driver
        return str(bundled) if bundled.is_file() else executable(driver)
    if cpp:
        return executable('g++')
    return shutil.which('gcc') or shutil.which('cc') or executable('gcc')


class ModelError(Exception):
    def __init__(self, phase, path, detail, number=0):
        self.report = dict(phase=phase, path=str(path), log=str(detail)[:24000], number=number or 0)
        super().__init__(str(detail))


def run(source_path, source, board='E6', language=None):
    try:
        _run(source_path, source, board, language)
    except ModelError:
        raise
    except Exception as exc:
        raise ModelError('model', source_path, exc) from exc


def _startup_cells():
    """Only numeric uint16_t values cross into C++ during library loading.
    Never enter Python, the IPC loop or another loader from a global constructor.
    """
    rcu = sys.modules.get('rcu')
    if not hasattr(rcu, '_rm_initial_cells'):
        # Standalone simulator harnesses can supply the public API alone.
        if not hasattr(rcu, 'GetData'):
            raise ValueError('GetData')
        return [int(rcu.GetData(p)) & 0xffff for p in range(1, 157)]
    count, data = rcu._rm_initial_cells()
    if not isinstance(data, dict):
        raise ValueError('GetData')
    return [int(data.get(str(p), data.get(p, 0))) & 0xffff for p in range(1, count + 1)]


def _run(source_path, source, board='E6', language=None):
    source_path = Path(source_path)
    cpp = language == 'cpp' if language else source_path.suffix.lower() in ('.cc', '.cpp', '.cxx')
    entries = commands(board)
    selected = used_commands(source, entries)
    catalog = [sig for name, sig in entries.items() if name in selected]
    tasks = [key for key, value in task_definitions(source).items() if value == '1']
    if tasks != ['_TASK_1_']:
        raise ValueError('Модель выполняет одну задачу C/C++. Для симуляции включи task1.')
    with tempfile.TemporaryDirectory(prefix='robomost-e6-model-') as name:
        work = Path(name)
        original = str(source_path.as_posix()).replace('"', r'\"').replace('\n', '')
        (work / 'program.c').write_text(f'#line 1 "{original}"\n' + source, encoding='utf-8')
        header = ['#pragma once', '#include <stddef.h>', '#include <stdbool.h>', '#include <stdint.h>', 'typedef uint8_t u8;', 'typedef uint16_t u16;',
                  'typedef uint32_t u32;', 'typedef int8_t s8;', 'typedef int16_t s16;', 'typedef int32_t s32;']
        code = ['#include "zmrobo.h"', '#include <setjmp.h>',
                '#ifdef __cplusplus', '#define C_ABI extern "C"', '#else', '#define C_ABI', '#endif',
                '#ifdef _WIN32', '#define EXPORT C_ABI __declspec(dllexport)', '#else', '#define EXPORT C_ABI', '#endif',
                'static jmp_buf task_exit;', 'static int failed;', 'static const char *rm_e6_early_command;',
                'EXPORT const char *rm_e6_early(void) { return rm_e6_early_command; }',
                'static int rm_e6_running;',
                f'static void *callbacks[{max(1, len(catalog))}];',
                'EXPORT void rm_e6_bind(int i, void *callback) { callbacks[i] = callback; }',
                'EXPORT void rm_e6_abort(void) { failed = 1; }']
        # GetData may run during C++ dynamic initialization, before CDLL returns.
        # Snapshot once per run and robot. SetData and all task reads stay live.
        startup = _startup_cells() if cpp and 'GetData' in selected else None
        if startup is not None:
            code.extend(('static const uint16_t rm_e6_initial[] = {' + ','.join(map(str, startup)) + '};',
                         'static int rm_e6_bad_cell;',
                         'EXPORT int rm_e6_invalid_address(void) { return rm_e6_bad_cell; }'))
        for i, signature in enumerate(catalog):
            function = signature['name']
            result = signature['returnType']
            args = parameters(signature)
            declaration = ', '.join(f'{kind} {arg}' for kind, arg in args) or 'void'
            types = ', '.join(kind for kind, _ in args) or 'void'
            names = ', '.join(arg for _, arg in args)
            header.append(f'{result} {function}({declaration});')
            code.append(f'{result} {function}({declaration}) {{')
            if startup is not None and function == 'GetData':
                addr = args[0][1]
                code.extend((f'    if (!rm_e6_running && !callbacks[{i}]) {{',
                             f'        if ({addr} >= 1 && {addr} <= {len(startup)}) return rm_e6_initial[{addr}-1];',
                             f'        if (!rm_e6_early_command) {{ rm_e6_early_command = "GetData"; rm_e6_bad_cell = {addr}; }}',
                             '        return 0;',
                             '    }'))
            code.extend((f'    {result} (*invoke)({types}) = ({result} (*)({types}))callbacks[{i}];',
                         f'    if (!rm_e6_running || !invoke) {{ if (!rm_e6_early_command) rm_e6_early_command = "{function}"; return{"" if result == "void" else " 0"}; }}',
                         f'    {"" if result == "void" else result + " value = "}invoke({names});',
                         '    if (failed) longjmp(task_exit, 1);'))
            if result != 'void':
                code.append('    return value;')
            code.append('}')
        code.extend(('#include "program.c"', 'EXPORT void rm_e6_run(void) {',
                     '    failed = 0; rm_e6_running = 1;', '    if (setjmp(task_exit) == 0) task1();', '    rm_e6_running = 0;', '}'))
        (work / 'bridge.c').write_text('\n'.join(code) + '\n', encoding='utf-8')
        (work / 'zmrobo.h').write_text('\n'.join(header) + '\n', encoding='utf-8')
        library = work / ('e6.dll' if os.name == 'nt' else 'e6.so')
        flags = ['-x', 'c++', '-std=gnu++17', '-fno-exceptions', '-fno-rtti'] if cpp else ['-x', 'c', '-std=gnu99', '-Werror=implicit-function-declaration']
        if cpp and os.name == 'nt':
            flags.extend(['-static-libgcc', '-static-libstdc++'])
        apple = sys.platform == 'darwin'
        shared = '-dynamiclib' if apple else '-shared'
        limit = '-ferror-limit=20' if apple else '-fmax-errors=20'
        symbols = '-Wl,-undefined,error' if apple else '-Wl,--no-undefined'
        try:
            run_tool(work, host_tool(cpp), [*flags, '-fsigned-char', shared, '-fPIC',
                '-fdiagnostics-color=never', limit, '-I', work, '-I', source_path.parent,
                'bridge.c', symbols, '-lm', '-o', library])
        except ValueError as exc:
            raise ModelError('compile', source_path, exc) from exc
        try:
            bridge = ct.CDLL(str(library))
        except OSError as exc:
            raise ModelError('load', source_path, exc, getattr(exc, 'winerror', 0)) from exc
        try:
            bridge.rm_e6_early.restype = ct.c_char_p
            early = bridge.rm_e6_early()
            if early == b'GetData' and startup is not None:
                raise ModelError('memory', source_path, bridge.rm_e6_invalid_address(), len(startup))
            if early:
                raise ModelError('initialization', source_path, early.decode('ascii'))
            bridge.rm_e6_bind.argtypes = [ct.c_int, ct.c_void_p]
            bridge.rm_e6_bind.restype = None
            bridge.rm_e6_run.restype = None
            bridge.rm_e6_abort.restype = None
            failures, strings, callbacks = [], {}, []
            for i, signature in enumerate(catalog):
                callback = callback_for(signature['name'], signature['returnType'], parameters(signature), bridge, failures, strings)
                callbacks.append(callback)
                bridge.rm_e6_bind(i, callback)
            bridge.rm_e6_run()
        finally:
            # Release before removing the temporary tree, including failed binding.
            if os.name == 'nt':
                import _ctypes
                _ctypes.FreeLibrary(bridge._handle)
        if failures:
            raise ModelError('runtime', source_path, failures[0]) from failures[0]
