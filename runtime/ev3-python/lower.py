"""Parse the RoboMost EV3 Python subset and lower it to the EV3 VM syntax tree."""

import ast
import json
import math
import sys
from pathlib import Path
from typing import NamedTuple

# The isolated interpreter does not put this script's folder on sys.path.
def renderer():
    import importlib.util
    info = importlib.util.spec_from_file_location("robomost_ev3_emit", Path(__file__).with_name("emit_cpp.py"))
    module = importlib.util.module_from_spec(info)
    info.loader.exec_module(module)
    return module



MIN_INT = -2147483647  # The remaining DATA32 value is the firmware's NaN sentinel.
MAX_INT = 2147483647
FLOAT_MAX = 3.4028234663852886e38
NUMBERS = {"int", "float", "bool"}
OPERATORS = {
    ast.Add: "+", ast.Sub: "-", ast.Mult: "*", ast.Div: "/", ast.FloorDiv: "//", ast.Mod: "%",
}
COMPARISONS = {
    ast.Lt: "<", ast.LtE: "<=", ast.Gt: ">", ast.GtE: ">=", ast.Eq: "==", ast.NotEq: "!=",
}


SENSORS = {"color", "touch", "ultrasonic", "gyro", "ir", "sensor"}
ENUMS = {
    "motor": list("ABCD"),
    "sensor": ["S1", "S2", "S3", "S4", "IN1", "IN2", "IN3", "IN4"],
    "led": ["Off", "Green", "Red", "Orange", "GreenFlash", "RedFlash", "OrangeFlash",
            "GreenPulse", "RedPulse", "OrangePulse"],
    "button": ["Up", "Enter", "Down", "Right", "Left", "Back"],
    "ColorSensorMode": ["Reflected", "Ambient", "Color", "ReflectedRaw", "RGBRaw"],
    "ScreenFont": ["Normal", "Small", "Large", "Tiny"],
    "ScreenIcon": ["Info", "Warning", "Error", "Check", "Cross", "ArrowUp", "ArrowDown", "ArrowLeft",
                   "ArrowRight", "Question", "Heart", "Robot"],
    "color_id": ["NoColor", "Black", "Blue", "GreenColor", "Yellow", "RedColor", "White", "Brown"],
}
CPP_ENUM = {"motor": "MotorPort", "sensor": "SensorPort", "led": "LEDColor", "button": "BrickButton"}
EXPORTS = {item: (group, index) for group, items in ENUMS.items()
           for index, item in enumerate(items)}
ENUM_NAMES = {CPP_ENUM.get(group, group): group for group in ENUMS if group != "color_id"}
MEMBERS = {
    "RGB": {"red": "int", "green": "int", "blue": "int", "background": "int"},
    "RawReflection": {"light": "int", "background": "int"},
    "HSV": {"hue": "float", "saturation": "float", "value": "float"},
    "GyroReading": {"angle": "float", "rate": "float"},
    "IRBeacon": {"heading": "int", "distance": "int", "detected": "bool"},
    "ScreenSize": {"width": "int", "height": "int"},
}
ANNOTATIONS = NUMBERS | set(MEMBERS) | set(ENUM_NAMES) | {"str", "Task"}
BUILTINS = NUMBERS | {"range", "len", "str"}


class Command(NamedTuple):
    opcode: str
    result: str
    arguments: tuple
    vm: bool


COMMANDS = {
    row["name"]: Command(row["cpp"], "" if row["result"] == "void" else row["result"],
                         tuple(row["args"]), row.get("vm", False))
    for row in json.loads(Path(__file__).with_name("commands.json").read_text(encoding="utf-8"))
}
PUBLIC = set(COMMANDS) | set(EXPORTS) | set(ENUM_NAMES)


def dotted(node):
    if isinstance(node, ast.Name):
        return node.id
    if isinstance(node, ast.Attribute):
        base = dotted(node.value)
        return base + "." + node.attr if base else ""
    return ""


class Diagnostic(Exception):
    def __init__(self, node, message, *arguments):
        self.node = node
        self.payload = {"line": node.lineno, "message": message, "arguments": arguments}


class Value(NamedTuple):
    type: str
    tree: dict


def expression(kind, node, text="", children=()):
    return {"kind": kind, "line": node.lineno, "text": text, "children": children}


def statement(kind, node, **fields):
    return {"kind": kind, "line": node.lineno, **fields}


def encoded(name):
    return name.encode("utf-8").hex()


def variable(name):
    return "py_var_" + encoded(name)


def function_name(name):
    return "py_func_" + encoded(name)


def literal_int(node):
    if isinstance(node, ast.Constant) and type(node.value) is int:
        return node.value
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub)):
        if isinstance(node.operand, ast.Constant) and type(node.operand.value) is int:
            return -node.operand.value if isinstance(node.op, ast.USub) else node.operand.value
    return None


def number(node, value):
    if type(value) is int and not MIN_INT <= value <= MAX_INT:
        raise Diagnostic(node, "Целое число вне диапазона EV3.")
    if type(value) is float and (not math.isfinite(value) or abs(value) > FLOAT_MAX):
        raise Diagnostic(node, "Вещественное число вне диапазона EV3.")
    return expression("number", node, repr(value))


def without_docstring(body):
    if body and isinstance(body[0], ast.Expr) and isinstance(body[0].value, ast.Constant):
        if isinstance(body[0].value.value, str):
            return body[1:]
    return body


class Frontend:
    def __init__(self):
        self.modules = set()
        self.imports = {}
        self.definitions = {}
        self.functions = {}
        self.active_functions = set()
        self.sensors = {}
        self.shared = {}
        self.native = None
        self.task_references = []

    def require_native(self, node, reason):
        if self.native is None:
            self.native = {"line": node.lineno, "reason": reason}

    def public_name(self, node):
        path = dotted(node).split(".")
        if path[0] in self.modules:
            path.pop(0)
        elif path[0] in self.imports:
            path[0] = self.imports[path[0]]
        elif path[0] != "round" and path[0] not in self.definitions:
            # Like #include "ev3.h", RoboMost also makes the EV3 API available
            # directly. Explicit imports remain valid Python and identify EV3 files.
            if path[0] not in PUBLIC:
                return ""
        else:
            return ""
        return ".".join(path)

    def constant(self, node, expected=""):
        name = self.public_name(node)
        group, _, item = name.rpartition(".")
        item = item if group else name
        value = EXPORTS.get(item)
        if not value or (group and ENUM_NAMES.get(group) != value[0]):
            return None
        kind, index = value
        if expected and kind != expected:
            return None
        if kind == "sensor":
            index = 1 + index % 4
        if kind == "button":
            index = 1 << index
        if kind == "color_id":
            return Value("int", number(node, index))
        cpp_type = CPP_ENUM.get(kind, kind)
        tree = expression("cast", node, cpp_type, [number(node, index)])
        if kind in ("ScreenFont", "ScreenIcon"):
            self.require_native(node, cpp_type)
        return Value(kind, tree)


    def reserved(self, name):
        return (name in self.modules or name in self.imports or name in self.definitions
                or name in BUILTINS or name in self.shared)

    def add_import(self, node):
        if isinstance(node, ast.Import):
            for item in node.names:
                if item.name != "ev3":
                    raise Diagnostic(node, "Модуль «%1» недоступен для EV3. Поддерживается только import ev3.", item.name)
                name = item.asname or item.name
                if self.reserved(name):
                    raise Diagnostic(node, "Имя «%1» уже используется.", name)
                self.modules.add(name)
        else:
            if node.module != "ev3" or node.level:
                raise Diagnostic(node, "Модуль «%1» недоступен для EV3. Поддерживается только import ev3.",
                                 "." * node.level + (node.module or ""))
            for item in node.names:
                if item.name == "*":
                    # The stock API has a closed export list, so the wildcard
                    # resolves deterministically at compile time.
                    for name in PUBLIC:
                        if name not in BUILTINS:
                            self.imports.setdefault(name, name)
                    continue
                if item.name not in PUBLIC:
                    raise Diagnostic(node, "В модуле ev3 нет команды «%1».", item.name)
                name = item.asname or item.name
                if self.reserved(name):
                    raise Diagnostic(node, "Имя «%1» уже используется.", name)
                self.imports[name] = item.name

    def lower(self, source):
        root = ast.parse(source, filename="<RoboMost EV3>")
        body = []
        for node in without_docstring(root.body):
            if isinstance(node, (ast.Import, ast.ImportFrom, ast.FunctionDef)):
                if body:
                    raise Diagnostic(node, "Размести импорты и определения функций перед командами программы.")
                if isinstance(node, ast.FunctionDef):
                    if self.reserved(node.name) or node.name in PUBLIC:
                        raise Diagnostic(node, "Имя «%1» уже используется.", node.name)
                    self.definitions[node.name] = node
                else:
                    self.add_import(node)
            elif self.shared_declaration(node, body):
                continue
            else:
                body.append(node)
        for definition in self.definitions.values():
            self.function(definition.name, definition)
        unit = Unit(self)
        main, _, _ = unit.block(body, set())
        program = {"functions": self.functions, "main": unit.declarations() + main,
                   "sensors": self.sensors, "shared": self.shared}
        for node in self.task_references:
            task = self.functions[node.id]
            if task["type"] or task["parameters"]:
                raise Diagnostic(node, "Задача «%1» должна быть функцией без параметров и возвращаемого значения.", node.id)
        if self.native:
            program["native"] = self.native
        return program

    def shared_declaration(self, node, body):
        if not isinstance(node, ast.Assign) or not isinstance(node.value, ast.Call):
            return False
        call = node.value
        if self.public_name(call.func) != "SharedValue":
            return False
        if (body or len(node.targets) != 1 or not isinstance(node.targets[0], ast.Name)
                or len(call.args) != 1 or call.keywords):
            raise Diagnostic(node, "SharedValue требует глобальное имя и начальный числовой или логический литерал.")
        name = node.targets[0].id
        if self.reserved(name):
            raise Diagnostic(node, "Имя «%1» уже используется.", name)
        literal = call.args[0]
        if not isinstance(literal, (ast.Constant, ast.UnaryOp)):
            raise Diagnostic(node, "SharedValue требует глобальное имя и начальный числовой или логический литерал.")
        value = Unit(self).read(literal, set())
        if value.type not in NUMBERS or value.tree["kind"] not in ("number", "boolean"):
            raise Diagnostic(node, "SharedValue требует глобальное имя и начальный числовой или логический литерал.")
        self.shared[name] = {"type": value.type, "line": node.lineno, "expression": value.tree}
        self.require_native(node, "SharedValue")
        return True

    def function(self, name, call):
        if name in self.functions:
            return self.functions[name]
        if name in self.active_functions:
            raise Diagnostic(call, "Рекурсивный вызов «%1» не поддерживается.", name)
        self.active_functions.add(name)
        node = self.definitions[name]
        arguments = node.args
        if (any(self.public_name(decorator) != "task" for decorator in node.decorator_list)
                or getattr(node, "type_params", None) or
                arguments.defaults or arguments.kwonlyargs or arguments.posonlyargs or
                arguments.vararg or arguments.kwarg):
            raise Diagnostic(node, "Используй простые позиционные параметры. Поддерживаемый декоратор — ev3.task.")
        unit = Unit(self, node)
        parameters = []
        assigned = set()
        for arg in arguments.args:
            annotation = arg.annotation
            kind = self.annotation(annotation) if annotation else "int"
            unit.bind(arg, arg.arg, kind)
            if arg.arg in assigned:
                raise Diagnostic(arg, "Имя «%1» уже используется.", arg.arg)
            assigned.add(arg.arg)
            parameters.append(statement("declare", arg, name=variable(arg.arg), type=kind))
        body, _, falls_through = unit.block(without_docstring(node.body), assigned.copy())
        result = unit.result or ""
        if result and falls_through:
            raise Diagnostic(node, "Функция «%1» должна возвращать значение на всех ветвях.", name)
        if node.returns and self.annotation(node.returns) != result:
            raise Diagnostic(node.returns, "Аннотация результата функции «%1» не совпадает с типом return.", name)
        if node.decorator_list and (parameters or result):
            raise Diagnostic(node, "Задача «%1» должна быть функцией без параметров и возвращаемого значения.", name)
        self.functions[name] = {"name": function_name(name), "line": node.lineno,
                                "parameters": parameters, "type": result,
                                "body": unit.declarations(assigned) + body}
        self.active_functions.remove(name)
        return self.functions[name]

    def annotation(self, node):
        if isinstance(node, ast.Constant) and node.value is None:
            return ""
        name = dotted(node).split(".")[-1]
        if name not in ANNOTATIONS:
            raise Diagnostic(node, "Аннотация типа «%1» не поддерживается.", name or type(node).__name__)
        kind = ENUM_NAMES.get(name, name)
        if kind not in NUMBERS:
            self.require_native(node, name)
        return kind

    def port(self, node, kind, unit, assigned):
        fixed = self.constant(node, kind)
        if fixed:
            return fixed
        if kind == "motor" and isinstance(node, ast.Constant) and node.value in ("A", "B", "C", "D"):
            return Value("motor", expression("cast", node, "MotorPort", [number(node, ord(node.value) - ord("A"))]))
        if kind == "sensor" and literal_int(node) in (1, 2, 3, 4):
            return Value("sensor", expression("cast", node, "SensorPort", [number(node, literal_int(node))]))
        value = unit.read(node, assigned)
        if value.type == kind:
            self.require_native(node, CPP_ENUM[kind])
            return value
        raise Diagnostic(node, "Аргумент команды «%1» должен иметь тип %2.", "EV3", CPP_ENUM[kind])

    def command_args(self, signature, name, node, unit, assigned):
        params = signature.arguments
        arguments = node.args
        if params and params[0] == "motors":
            ports = []
            if arguments and isinstance(arguments[0], (ast.Tuple, ast.List)):
                ports = arguments[0].elts
                arguments = arguments[1:]
            else:
                while arguments and (self.constant(arguments[0], "motor") or
                                     isinstance(arguments[0], ast.Constant) and arguments[0].value in tuple("ABCD")):
                    ports.append(arguments[0])
                    arguments = arguments[1:]
                if not ports and arguments:
                    ports, arguments = arguments[:1], arguments[1:]
            if not 1 <= len(ports) <= 4:
                raise Diagnostic(node, "Для «%1» укажи от одного до четырёх моторных портов.", name)
            params = ("motor",) * len(ports) + params[1:]
            arguments = ports + arguments

        variadic = bool(params and params[-1].endswith("..."))
        required = sum(not arg.endswith(("?", "...")) for arg in params)
        if len(arguments) < required or (not variadic and len(arguments) > len(params)):
            raise Diagnostic(node, "Неверное число аргументов команды «%1».", name)
        result = []
        for index, arg in enumerate(arguments):
            expected = params[min(len(params) - 1, index)].rstrip("?.")
            if expected in SENSORS or expected == "motor":
                kind = "motor" if expected == "motor" else "sensor"
                value = self.port(arg, kind, unit, assigned)
                if expected not in ("sensor", "motor") and value.tree["kind"] == "cast":
                    port = int(value.tree["children"][0]["text"])
                    if self.sensors.setdefault(port, expected) != expected:
                        raise Diagnostic(arg, "Команды требуют датчики разных типов на порту %1.", port)
            elif expected == "fn":
                if not isinstance(arg, ast.Name) or arg.id not in self.definitions:
                    raise Diagnostic(arg, "Укажи имя объявленной функции задачи.")
                self.task_references.append(arg)
                value = Value("fn", expression("function", arg, function_name(arg.id)))
            else:
                value = unit.read(arg, assigned)
                allowed = (value.type in NUMBERS if expected == "number" else
                           value.type in NUMBERS | {"str"} if expected == "scalar" else value.type == expected)
                if not allowed:
                    raise Diagnostic(arg, "Аргумент команды «%1» должен иметь тип %2.", name, expected)
            result.append(value.tree)
        return result

    def direct_command(self, name, args):
        def integer_at(index):
            if index < len(args) and args[index]["kind"] == "number":
                literal = args[index]["text"]
                if literal.lstrip("-").isdecimal():
                    return int(literal)
            return None

        def fixed(index):
            return index < len(args) and args[index]["kind"] == "cast"

        if name in {"PlayTone", "PlayImmediateTone"}:
            hz, duration, volume = (integer_at(index) for index in range(3))
            return (hz is not None and (hz == 0 or 250 <= hz <= 10000) and
                    duration is not None and 0 <= duration <= 32767 and
                    (len(args) == 2 or (volume is not None and -1 <= volume <= 100)))
        if name == "ScreenText":
            return (len(args) == 3 and args[2]["kind"] == "string" and
                    len(args[2]["text"]) <= 512 and all(32 <= ord(ch) <= 126 for ch in args[2]["text"]))
        if name in {"ButtonPressed", "SetLED", "SetColorSensorMode"}:
            return fixed(1 if name == "SetColorSensorMode" else 0)
        if name == "GetIRRemote":
            return len(args) == 1 or integer_at(1) in (1, 2, 3, 4)
        if name == "GetSensorValue":
            return len(args) == 1 or integer_at(1) in (0, 1, 2)
        if name == "SetSensorMode":
            return args[1]["kind"] == "string"
        return True

    def command(self, name, node, unit, assigned):
        signature = COMMANDS[name]
        if signature.result in ("syntax", "shared"):
            raise Diagnostic(node, "Используй объявление def для задачи или присваивание SharedValue на уровне программы.")
        args = self.command_args(signature, name, node, unit, assigned)
        if not signature.vm or not self.direct_command(name, args):
            self.require_native(node, name)
        opcode = "std::round" if name == "round" else signature.opcode
        return Value(signature.result, expression("call", node, opcode, args))


class Unit:
    def __init__(self, frontend, function=None):
        self.frontend = frontend
        self.function = function
        self.locals = {}
        self.result = None
        self.range_count = 0

    def bind(self, node, name, kind):
        if self.frontend.reserved(name) or name in PUBLIC:
            raise Diagnostic(node, "Имя «%1» уже используется.", name)
        if name in self.locals and self.locals[name][0] != kind:
            raise Diagnostic(node, "Переменная «%1» имеет тип %2. Получено значение типа %3.",
                             name, self.locals[name][0], kind)
        self.locals.setdefault(name, (kind, node))

    def declarations(self, parameters=()):
        return [statement("declare", node, name=variable(name), type=kind)
                for name, (kind, node) in self.locals.items() if name not in parameters]

    @staticmethod
    def arity(node, name, positionals, optional=False):
        if not positionals - optional <= len(node.args) <= positionals:
            if optional:
                raise Diagnostic(node, "Для «%1» нужно %2 или %3 позиционных аргументов.",
                                 name, positionals - 1, positionals)
            raise Diagnostic(node, "Для «%1» нужно позиционных аргументов: %2.", name, positionals)

    def call(self, node, assigned):
        if node.keywords:
            raise Diagnostic(node.keywords[0], "Именованные аргументы в вызове не поддерживаются.")
        callee = node.func
        name = self.frontend.public_name(callee)
        if name in COMMANDS:
            return self.frontend.command(name, node, self, assigned)
        if name and dotted(callee).split(".")[0] in self.frontend.modules:
            raise Diagnostic(node, "В модуле ev3 нет команды «%1».", name)
        if isinstance(callee, ast.Attribute):
            receiver = self.read(callee.value, assigned)
            methods = {"shared": {"Get": (0, receiver.type.partition(":")[2]),
                                  "Set": (1, "")},
                       "rng": {"randint": (2, "int")}}
            method = methods.get(receiver.type.split(":")[0], {}).get(callee.attr)
            if method:
                count, kind = method
                self.arity(node, callee.attr, count)
                arguments = [self.read(arg, assigned) for arg in node.args]
                required = "int" if receiver.type == "rng" else receiver.type.partition(":")[2]
                for arg, value in zip(node.args, arguments):
                    if value.type != required:
                        raise Diagnostic(arg, "Аргумент команды «%1» должен иметь тип %2.", callee.attr, required)
                return Value(kind, expression("method", node, callee.attr,
                                               [receiver.tree] + [value.tree for value in arguments]))
        if not isinstance(callee, ast.Name):
            raise Diagnostic(node, "Разрешены вызовы функций по имени и команды модуля ev3.")
        name = callee.id
        if name in NUMBERS:
            self.arity(node, name, 1)
            value = self.read(node.args[0], assigned)
            if value.type not in NUMBERS:
                raise Diagnostic(node, "Преобразование %1 требует число или логическое значение.", name)
            kind = expression("cast", node, "PythonInt" if name == "int" else name, [value.tree])
            return Value(name, kind)
        if name in {"len", "str"}:
            self.arity(node, name, 1)
            value = self.read(node.args[0], assigned)
            if (value.type not in {"str", "vec_int", "vec_float"} if name == "len" else
                    value.type not in NUMBERS | {"str"}):
                raise Diagnostic(node, "Преобразование %1 не поддерживает тип %2.", name, value.type)
            self.frontend.require_native(node, name)
            return Value("int" if name == "len" else "str", expression("call", node, "py_" + name, [value.tree]))
        if name in self.frontend.definitions:
            function = self.frontend.function(name, node)
            parameters = function["parameters"]
            self.arity(node, name, len(parameters))
            arguments = []
            for arg, parameter in zip(node.args, parameters):
                value = self.read(arg, assigned)
                if value.type != parameter["type"]:
                    raise Diagnostic(arg, "Аргумент функции «%1» должен иметь тип %2. Получен %3.",
                                     name, parameter["type"], value.type)
                arguments.append(value.tree)
            return Value(function["type"], expression("call", node, function["name"], arguments))
        raise Diagnostic(node, "Неизвестная функция «%1».", name)

    def arithmetic(self, node, operator, left, right):
        if left.type == right.type == "str" and isinstance(operator, ast.Add):
            self.frontend.require_native(node, "str")
            return Value("str", expression("binary", node, "+", [left.tree, right.tree]))
        if left.type not in NUMBERS or right.type not in NUMBERS:
            raise Diagnostic(node, "Арифметическая операция требует числа или логические значения.")
        symbol = OPERATORS.get(type(operator))
        if not symbol:
            raise Diagnostic(node, "Операция «%1» не поддерживается.", type(operator).__name__)
        if symbol in ("//", "%") and "float" in (left.type, right.type):
            raise Diagnostic(node, "Операция «%1» поддерживается только для целых чисел.", symbol)
        if symbol in ("/", "//", "%"):
            if right.tree["kind"] in ("number", "boolean"):
                if right.tree["text"] == "false" or (right.tree["kind"] == "number" and float(right.tree["text"]) == 0):
                    raise Diagnostic(node, "Деление на ноль.")
            operations = {"/": "py/", "//": "py//", "%": "py%"}
            symbol = operations[symbol]
        kind = "float" if symbol == "py/" or "float" in (left.type, right.type) else "int"
        return Value(kind, expression("binary", node, symbol, [left.tree, right.tree]))

    def read(self, node, assigned, allow_void=False):
        if isinstance(node, ast.Constant):
            value = node.value
            if type(value) is bool:
                return Value("bool", expression("boolean", node, str(value).lower()))
            if type(value) in (int, float):
                return Value(type(value).__name__, number(node, value))
            if isinstance(value, str):
                if "\0" in value or any(0xd800 <= ord(ch) <= 0xdfff for ch in value):
                    raise Diagnostic(node, "Текст не может содержать нулевой символ или непарный суррогат Unicode.")
                return Value("str", expression("string", node, value))
        elif isinstance(node, ast.Name):
            if node.id in self.frontend.shared:
                kind = self.frontend.shared[node.id]["type"]
                return Value("shared:" + kind, expression("name", node, variable(node.id)))
            if node.id not in assigned:
                fixed = self.frontend.constant(node)
                if fixed:
                    return fixed
                raise Diagnostic(node, "Переменная «%1» не получила значение до чтения.", node.id)
            return Value(self.locals[node.id][0], expression("name", node, variable(node.id)))
        elif isinstance(node, ast.Attribute):
            fixed = self.frontend.constant(node)
            if fixed:
                return fixed
            value = self.read(node.value, assigned)
            field = MEMBERS.get(value.type, {}).get(node.attr)
            if field:
                self.frontend.require_native(node, node.attr)
                return Value(field, expression("member", node, node.attr, [value.tree]))
            raise Diagnostic(node, "Значение типа %1 не имеет поля «%2».", value.type, node.attr)
        elif isinstance(node, ast.Subscript):
            value = self.read(node.value, assigned)
            if value.type not in ("vec_int", "vec_float"):
                raise Diagnostic(node, "Индекс поддерживается только для списка значений датчика.")
            offset = node.slice.value if isinstance(node.slice, ast.Index) else node.slice
            index = self.read(offset, assigned)
            if index.type != "int":
                raise Diagnostic(offset, "Индекс должен быть целым числом.")
            self.frontend.require_native(node, "index")
            return Value(value.type[4:], expression("index", node, "", [value.tree, index.tree]))
        elif isinstance(node, ast.Call):
            value = self.call(node, assigned)
            if not value.type and not allow_void:
                raise Diagnostic(node, "Этот вызов не возвращает значение.")
            return value
        elif isinstance(node, ast.UnaryOp):
            if isinstance(node.op, (ast.USub, ast.UAdd)):
                integer = literal_int(node)
                if integer is not None:
                    return Value("int", number(node, integer))
                if isinstance(node.operand, ast.Constant) and type(node.operand.value) is float:
                    value = node.operand.value
                    return Value("float", number(node, -value if isinstance(node.op, ast.USub) else value))
                operand = self.read(node.operand, assigned)
                if operand.type not in NUMBERS:
                    raise Diagnostic(node, "Арифметическая операция требует числа или логические значения.")
                return Value("float" if operand.type == "float" else "int",
                             expression("unary", node, "-" if isinstance(node.op, ast.USub) else "+", [operand.tree]))
            if isinstance(node.op, ast.Not):
                return Value("bool", expression("unary", node, "!", [self.truth(node.operand, assigned)]))
            raise Diagnostic(node, "Операция «%1» не поддерживается.", type(node.op).__name__)
        elif isinstance(node, ast.BinOp):
            if isinstance(node.op, ast.BitOr):
                left = self.read(node.left, assigned)
                right = self.read(node.right, assigned)
                if (left.type == right.type == "button" and
                        left.tree["kind"] == right.tree["kind"] == "cast"):
                    mask = int(left.tree["children"][0]["text"]) | int(right.tree["children"][0]["text"])
                    return Value("button", expression("cast", node, "BrickButton", [number(node, mask)]))
            return self.arithmetic(node, node.op, self.read(node.left, assigned), self.read(node.right, assigned))
        elif isinstance(node, ast.Compare):
            operands = [self.read(value, assigned) for value in (node.left, *node.comparators)]
            for left, right in zip(operands, operands[1:]):
                if left.type in NUMBERS and right.type in NUMBERS:
                    continue
                if left.type == right.type and left.type in (set(ENUMS) | {"str"}):
                    if left.type == "str":
                        self.frontend.require_native(node, "str")
                    continue
                raise Diagnostic(node, "Сравнение типов %1 и %2 не поддерживается.", left.type, right.type)
            values = [value.tree for value in operands]
            operators = []
            for operator in node.ops:
                symbol = COMPARISONS.get(type(operator))
                if not symbol:
                    raise Diagnostic(node, "Операция «%1» не поддерживается.", type(operator).__name__)
                operators.append(symbol)
            if len(operators) == 1:
                return Value("bool", expression("binary", node, operators[0], values))
            return Value("bool", expression("comparison", node, " ".join(operators), values))
        elif isinstance(node, ast.BoolOp):
            operands = [self.read(item, assigned) for item in node.values]
            if any(value.type != "bool" for value in operands):
                raise Diagnostic(node, "Операторы and и or требуют логические значения.")
            operator = "&&" if isinstance(node.op, ast.And) else "||"
            tree = operands[0].tree
            for value in operands[1:]:
                tree = expression("binary", node, operator, [tree, value.tree])
            return Value("bool", tree)
        raise Diagnostic(node, "Выражение «%1» не поддерживается.", type(node).__name__)

    def truth(self, node, assigned):
        value = self.read(node, assigned)
        if value.type not in NUMBERS:
            raise Diagnostic(node, "Условие требует число или логическое значение.")
        return value.tree

    def range_loop(self, node, assigned, depth):
        call = node.iter
        if not (isinstance(node.target, ast.Name) and isinstance(call, ast.Call) and
                isinstance(call.func, ast.Name) and call.func.id == "range" and not call.keywords and
                1 <= len(call.args) <= 3):
            raise Diagnostic(node, "Цикл for должен иметь вид for имя in range(…).")
        step = literal_int(call.args[2]) if len(call.args) == 3 else 1
        if step is None or step == 0:
            raise Diagnostic(call.args[2], "Шаг range должен быть целым ненулевым литералом.")
        step_value = number(node, step)
        args = [self.read(arg, assigned) for arg in call.args[:2]]
        if any(value.type != "int" for value in args):
            raise Diagnostic(call, "Границы range должны быть целыми числами.")
        start, stop = (number(node, 0), args[0].tree) if len(args) == 1 else (args[0].tree, args[1].tree)
        self.range_count += 1
        cursor_name = "py_range_" + str(self.range_count)
        limit_name = cursor_name + "_limit"
        cursor = expression("name", node, cursor_name)
        limit = expression("name", node, limit_name)
        self.bind(node, node.target.id, "int")
        body, _, _ = self.block(node.body, assigned | {node.target.id}, depth + 1)
        operator = "<" if step > 0 else ">"
        end_guard = expression("binary", node, ">" if step > 0 else "<",
                               [cursor, number(node, (MAX_INT if step > 0 else MIN_INT) - step)])
        update = expression("binary", node, "+", [cursor, step_value])
        return statement("for", node, expression=expression("binary", node, operator, [cursor, limit]),
                         setup=[statement("declare", node, name=cursor_name, type="int", expression=start),
                                statement("declare", node, name=limit_name, type="int", expression=stop)],
                         body=[statement("assign", node, name=variable(node.target.id), type="=", expression=cursor)] + body,
                         update=[statement("if", node, expression=end_guard, body=[statement("break", node)]),
                                 statement("assign", node, name=cursor_name, type="=", expression=update)])

    def block(self, nodes, assigned, depth=0):
        result = []
        falls_through = True
        for node in nodes:
            out, assigned, continues = self.lower_statement(node, assigned, depth)
            if out is not None:
                result.append(out)
            falls_through = falls_through and continues
        return result, assigned, falls_through

    def lower_statement(self, node, assigned, depth):
        if isinstance(node, (ast.Assign, ast.AugAssign)):
            targets = node.targets if isinstance(node, ast.Assign) else [node.target]
            if len(targets) != 1 or not isinstance(targets[0], ast.Name):
                raise Diagnostic(node, "Присваивание требует одного простого имени переменной.")
            name = targets[0].id
            value = self.read(node.value, assigned)
            if isinstance(node, ast.AugAssign):
                value = self.arithmetic(node, node.op, self.read(node.target, assigned), value)
            if value.type.startswith("shared:"):
                raise Diagnostic(node, "Доступ к SharedValue выполняется методами Get и Set.")
            if value.type not in NUMBERS:
                self.frontend.require_native(node, value.type)
            self.bind(node, name, value.type)
            return statement("assign", node, name=variable(name), type="=", expression=value.tree), assigned | {name}, True
        if isinstance(node, ast.Expr):
            value = self.read(node.value, assigned, allow_void=True)
            if value.type == "str":
                self.frontend.require_native(node, "str")
            return statement("expression", node, expression=value.tree), assigned, True
        if isinstance(node, ast.If):
            test = self.truth(node.test, assigned)
            yes, yes_names, yes_continues = self.block(node.body, assigned, depth)
            no, no_names, no_continues = self.block(node.orelse, assigned, depth)
            names = (yes_names & no_names if yes_continues == no_continues else
                     yes_names if yes_continues else no_names)
            return statement("if", node, expression=test, body=yes, otherwise=no), names, yes_continues or no_continues
        if isinstance(node, (ast.While, ast.For)):
            if node.orelse:
                raise Diagnostic(node.orelse[0], "Блок else у цикла не поддерживается.")
            if isinstance(node, ast.For):
                return self.range_loop(node, assigned, depth), assigned, True
            test = self.truth(node.test, assigned)
            body, _, _ = self.block(node.body, assigned, depth + 1)
            return statement("while", node, expression=test, body=body), assigned, True
        if isinstance(node, (ast.Break, ast.Continue)):
            if not depth:
                raise Diagnostic(node, "Команда %1 допустима только внутри цикла.", type(node).__name__.lower())
            return statement(type(node).__name__.lower(), node), assigned, False
        if isinstance(node, ast.Return):
            if not self.function:
                raise Diagnostic(node, "Команда return допустима только внутри функции.")
            value = (Value("", None) if node.value is None or
                     isinstance(node.value, ast.Constant) and node.value.value is None
                     else self.read(node.value, assigned))
            if value.type and value.type not in NUMBERS:
                self.frontend.require_native(node, value.type)
            if self.result is not None and self.result != value.type:
                raise Diagnostic(node, "Все команды return функции должны возвращать значения одного типа.")
            self.result = value.type
            fields = {"expression": value.tree} if value.tree else {}
            return statement("return", node, **fields), assigned, False
        if isinstance(node, ast.Pass):
            return None, assigned, True
        raise Diagnostic(node, "Конструкция «%1» не поддерживается.", type(node).__name__)


def editor_range(line, start, end):
    start = min(len(line), max(0, start))
    end = min(len(line), max(start + 1, end))
    if start == end and start:
        start -= 1
    return {"start": len(line[:start].encode("utf-16-le")) // 2,
            "end": len(line[:end].encode("utf-16-le")) // 2}


def main():
    source = sys.stdin.buffer.read().decode("utf-8-sig")
    check_only = sys.argv[1:] == ["--check"]
    lines = source.split("\n") if check_only else []
    diagnostic = None
    try:
        result = Frontend().lower(source)
        if not check_only and ("native" in result or sys.argv[1:] == ["--native"]):
            result = {"cpp": renderer().generate(result), "native": result.get("native", {}),
                      "sensors": result["sensors"]}
    except Diagnostic as error:
        diagnostic = error.payload
        if check_only:
            node = error.node
            line = lines[node.lineno - 1]
            binary = line.encode("utf-8")
            begin = len(binary[:node.col_offset].decode("utf-8", errors="ignore"))
            end = (len(binary[:node.end_col_offset].decode("utf-8", errors="ignore"))
                   if node.end_lineno == node.lineno else len(line))
            diagnostic.update(editor_range(line, begin, end))
    except SyntaxError as error:
        diagnostic = {"line": error.lineno or 1, "message": "Ошибка синтаксиса Python: %1",
                      "arguments": [error.msg]}
        if check_only and diagnostic["line"] <= len(lines):
            begin = (error.offset or 1) - 1
            end = (getattr(error, "end_offset", None) or begin + 2) - 1
            diagnostic.update(editor_range(lines[diagnostic["line"] - 1], begin, end))
    except RecursionError:
        diagnostic = {"line": 1 if check_only else 0,
                      "message": "Программа превышает допустимую глубину вложенности.",
                      "start": 0, "end": 1}
    if check_only:
        result = {"ok": True, "diagnostics": [diagnostic] if diagnostic else []}
    elif diagnostic:
        result = {"error": diagnostic}
    sys.stdout.buffer.write(json.dumps(result, ensure_ascii=False).encode("utf-8"))


if __name__ == "__main__":
    main()
