"""Known ZMROBO API compatibility for peripherals without a simulation model.

Only functions listed by the extension's offline metadata are installed. Real
implementations keep their validation and exceptions; this is not a general
exception handler for user Python code.
"""
from collections import defaultdict
from functools import wraps
import inspect
import json
from pathlib import Path
import sys
import types


def definitions():
    path = Path(__file__).with_name('command-compatibility.json')
    data = json.loads(path.read_text(encoding='utf-8'))
    if data.get('version') != 1 or not isinstance(data.get('modules'), list) or not isinstance(data.get('commands'), list):
        raise ValueError('Неверные данные совместимости команд ZMROBO.')
    return data


def neutral(record):
    """Return the documented empty value without inventing sensor readings."""
    kind = record.get('returnType')
    if kind in ('string', 'str'):
        return ''
    if kind in ('boolean', 'bool'):
        return False
    if kind in ('list', 'array'):
        return []
    if kind == 'tuple':
        return ()
    if kind in ('dict', 'object'):
        return {}
    if kind in ('bytes', 'bytearray'):
        return b''
    if kind in ('number', 'integer', 'int', 'float'):
        return 0
    if record.get('output') is True:
        return 0
    return None


def preferred(records, controller):
    return next((record for record in records if controller in record.get('sets', {})), records[0])


def no_model_function(name, record):
    def compatibility_call(*args, **kwargs):
        return neutral(record)
    compatibility_call.__name__ = name
    compatibility_call.__doc__ = 'Команда без физической модели: выполняется без эффекта, чтение возвращает нейтральное значение.'
    compatibility_call.__sim_mode__ = 'compat'
    return compatibility_call


def real_with_variants(real, records, controller):
    variants = [record for record in records if record.get('simMode') == 'compat']
    if not variants:
        return real
    signature = inspect.signature(real)

    @wraps(real)
    def call(*args, **kwargs):
        try:
            signature.bind(*args, **kwargs)
        except TypeError:
            # Some native firmware variants share a name but have a different
            # number of positional arguments. Do not catch errors raised by a
            # real implementation or turn misspelled keyword arguments into
            # successful no-ops.
            matches = [record for record in variants if not kwargs and len(record.get('args', [])) == len(args)]
            if matches:
                return neutral(preferred(matches, controller))
            raise
        return real(*args, **kwargs)

    call.__sim_compat_variants__ = tuple(record['id'] for record in variants)
    return call


def install(base_modules, controller='E6', metadata=None):
    """Install known modules for this robot while retaining working methods.

    ``base_modules`` must contain the fresh modules built for the current run;
    modules from an earlier robot must never capture that robot's state.
    """
    data = definitions() if metadata is None else metadata
    groups = defaultdict(list)
    modules = {}
    for name in data['modules']:
        if not isinstance(name, str) or not name.isidentifier():
            raise ValueError('Некорректный модуль совместимости ZMROBO.')
        modules[name] = base_modules.get(name) or types.ModuleType(name)
    for record in data['commands']:
        name = record.get('name', '')
        if not isinstance(name, str) or name.count('.') != 1:
            raise ValueError('Некорректная команда совместимости ZMROBO.')
        module_name, function_name = name.split('.')
        if module_name not in modules or not function_name.isidentifier() or function_name.startswith('_'):
            raise ValueError('Некорректная команда совместимости ZMROBO.')
        groups[(module_name, function_name)].append(record)
    for (module_name, function_name), records in groups.items():
        module = modules[module_name]
        actual = getattr(module, function_name, None)
        if callable(actual):
            setattr(module, function_name, real_with_variants(actual, records, controller))
        else:
            setattr(module, function_name, no_model_function(function_name, preferred(records, controller)))
    for name, module in modules.items():
        module.__all__ = tuple(key for key, value in vars(module).items() if not key.startswith('_') and callable(value))
        sys.modules[name] = module
    return modules
