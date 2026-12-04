"""Find the SPIKE API described by a Python file's explicit imports."""
import ast

LEGO_MODULES = {'hub', 'motor', 'motor_pair', 'runloop', 'color', 'color_sensor',
                'distance_sensor', 'force_sensor', 'device', 'spike'}


def profile(source):
    modules, hubs = set(), set()
    for node in ast.walk(ast.parse(source)):
        if isinstance(node, ast.Import):
            modules.update(item.name.split('.')[0] for item in node.names)
        elif isinstance(node, ast.ImportFrom) and node.level == 0 and node.module:
            modules.add(node.module.split('.')[0])
            if node.module == 'pybricks.hubs':
                hubs.update(item.name for item in node.names)
        elif isinstance(node, ast.Attribute) and node.attr in ('PrimeHub', 'EssentialHub'):
            hubs.add(node.attr)
    if 'pybricks' in modules and modules & LEGO_MODULES:
        raise ValueError('В одной программе используй библиотеки LEGO SPIKE App 3 или Pybricks.')
    if 'spike' in modules:
        raise ValueError('Эта программа использует старую библиотеку spike. Выбери SPIKE App 3 или Pybricks.')
    firmware = 'pybricks' if 'pybricks' in modules else 'lego' if modules & LEGO_MODULES else ''
    model = {'PrimeHub': 'Prime', 'EssentialHub': 'Essential'}.get(next(iter(hubs))) if len(hubs) == 1 else ''
    return firmware, model
