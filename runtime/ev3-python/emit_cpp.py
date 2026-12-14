"""Emit C++ for Python programs that require the RoboMost EV3 runtime."""

HEADER = r'''#include "ev3.h"
#include <cmath>
#include <limits>
#include <random>
#include <string>
#include <vector>

namespace robomost_python {
inline int to_int(double value) {
    if (!std::isfinite(value) || value <= -2147483648.0 || value >= 2147483648.0)
        throw std::out_of_range("Python EV3 int");
    return static_cast<int>(value);
}
inline double true_div(double left, double right) {
    if (right == 0) throw std::domain_error("Python division by zero");
    return left / right;
}
inline int mod(int left, int right) {
    if (right == 0) throw std::domain_error("Python modulo by zero");
    const auto remainder = static_cast<std::int64_t>(left) % right;
    return static_cast<int>(remainder && ((remainder < 0) != (right < 0))
        ? remainder + right : remainder);
}
inline int floor_div(int left, int right) {
    return static_cast<int>((static_cast<std::int64_t>(left) - mod(left, right)) / right);
}
inline int random_int(std::mt19937 &rng, int lower, int upper) {
    if (lower > upper) throw std::out_of_range("Python EV3 randint");
    return std::uniform_int_distribution<int>(lower, upper)(rng);
}
template <typename Sequence> int length(const Sequence &sequence) {
    return static_cast<int>(sequence.size());
}
template <typename T> T at(const std::vector<T> &values, int index) {
    const auto offset = index < 0 ? static_cast<std::int64_t>(values.size()) + index : index;
    return values.at(static_cast<std::size_t>(offset));
}
inline std::string text(bool value) { return value ? "True" : "False"; }
inline std::string text(int value) { return std::to_string(value); }
inline std::string text(const std::string &value) { return value; }
inline std::string text(double value) {
    std::ostringstream stream;
    stream.precision(std::numeric_limits<double>::max_digits10);
    stream << value;
    return stream.str();
}
}
'''

TYPES = {
    "": "void", "float": "double", "str": "std::string", "rng": "std::mt19937",
    "vec_int": "std::vector<int>", "vec_float": "std::vector<double>",
    "motor": "MotorPort", "sensor": "SensorPort", "button": "BrickButton", "led": "LEDColor",
}


def cpp_type(kind):
    return TYPES.get(kind, kind)


def encode_string(value):
    # Quote arbitrary Unicode as UTF-8 bytes. No user text is emitted as C++ syntax.
    return 'std::string("' + "".join(f"\\x{byte:02x}" for byte in value.encode("utf-8")) + '")'


def ordered(values, body):
    """C++17 does not give ordinary call arguments Python's evaluation order."""
    names = [f"py_arg_{index}" for index in range(len(values))]
    declarations = " ".join(f"auto &&{name} = ({value});" for name, value in zip(names, values))
    return f"([&]() {{ {declarations} return {body(names)}; }}())"


def comparison(operator, left, right):
    return f"({left} {operator} {right})"


def emit_expression(node):
    kind, text = node["kind"], node["text"]
    if kind in {"number", "boolean", "name", "function"}:
        return text
    if kind == "string":
        return encode_string(text)
    args = [emit_expression(child) for child in node["children"]]
    if kind == "unary":
        return f"({text}({args[0]}))"
    if kind == "cast":
        if text == "PythonInt":
            return f"robomost_python::to_int({args[0]})"
        return f"static_cast<{cpp_type(text)}>({args[0]})"
    if kind == "member":
        return f"({args[0]}).{text}"
    if kind == "index":
        return ordered(args, lambda names: f"robomost_python::at({', '.join(names)})")
    if kind == "method":
        if text == "randint":
            return ordered(args, lambda names: f"robomost_python::random_int({', '.join(names)})")
        return ordered(args, lambda names: f"{names[0]}.{text}({', '.join(names[1:])})")
    if kind == "call":
        helpers = {"py_str": "robomost_python::text", "py_len": "robomost_python::length"}
        name = helpers.get(text, text)
        if name == "RGB":
            return ordered(args, lambda names: f"RGB{{{', '.join(names)}}}")
        if name == "std::mt19937":
            return ordered(args, lambda names: f"std::mt19937(static_cast<unsigned>({names[0]}))")
        # These display functions use the API's printf-style overload when
        # additional arguments are supplied. The string overload is used otherwise.
        display = {"ScreenText": 2, "ScreenInverseText": 2, "ScreenTextLine": 1,
                   "ScreenCenteredTextLine": 1, "ScreenBigTextLine": 1,
                   "ScreenCenteredBigTextLine": 1, "ScreenInverseTextLine": 1}
        if name in display and len(args) > display[name] + 1:
            def formatted(names):
                names[display[name]] += ".c_str()"
                return f"{name}({', '.join(names)})"
            return ordered(args, formatted)
        return ordered(args, lambda names: f"{name}({', '.join(names)})")
    if kind == "binary":
        if text in ("&&", "||"):
            return comparison(text, *args)
        helpers = {"py/": "true_div", "py//": "floor_div", "py%": "mod"}
        if text in helpers:
            return ordered(args, lambda names: f"robomost_python::{helpers[text]}({', '.join(names)})")
        return ordered(args, lambda names: comparison(text, *names))
    if kind == "comparison":
        parts = [f"const auto py_left_0 = ({args[0]});"]
        for index, (operator, argument) in enumerate(zip(text.split(), args[1:])):
            parts.append(f"const auto py_left_{index + 1} = ({argument});")
            test = comparison(operator, f"py_left_{index}", f"py_left_{index + 1}")
            parts.append(f"if (!{test}) return false;")
        return "([&]() { " + " ".join(parts) + " return true; }())"
    raise ValueError(f"Unknown intermediate expression {kind}")


class Generator:
    def __init__(self):
        self.lines = [HEADER]
        self.next_label = 0

    def add(self, depth, text):
        self.lines.append("    " * depth + text)

    def locate(self, node):
        self.lines.append(f'#line {node["line"]} "ROBOMOST_PYTHON_SOURCE"')

    def body(self, statements, depth, continue_label=""):
        for node in statements:
            kind = node["kind"]
            self.locate(node)
            value = emit_expression(node["expression"]) if "expression" in node else ""
            if kind == "declare":
                self.add(depth, f'{cpp_type(node["type"])} {node["name"]}{{{value}}};')
            elif kind == "assign":
                self.add(depth, f'{node["name"]} = {value};')
            elif kind == "expression":
                self.add(depth, value + ";")
            elif kind == "if":
                self.add(depth, f"if ({value}) {{")
                self.body(node.get("body", []), depth + 1, continue_label)
                if node.get("otherwise"):
                    self.add(depth, "} else {")
                    self.body(node["otherwise"], depth + 1, continue_label)
                self.add(depth, "}")
            elif kind == "while":
                self.add(depth, f"while ({value}) {{")
                self.add(depth + 1, "ev3studio::detail::CheckCancelled();")
                self.body(node["body"], depth + 1)
                self.add(depth, "}")
            elif kind == "for":
                self.next_label += 1
                label = f"py_continue_{self.next_label}"
                self.add(depth, "{")
                self.body(node["setup"], depth + 1)
                self.locate(node)
                self.add(depth + 1, f"while ({value}) {{")
                self.add(depth + 2, "ev3studio::detail::CheckCancelled();")
                self.add(depth + 2, "{")
                self.body(node["body"], depth + 3, label)
                self.add(depth + 2, "}")
                self.add(depth + 2, label + ":;")
                self.body(node["update"], depth + 2)
                self.add(depth + 1, "}")
                self.add(depth, "}")
            elif kind == "return":
                self.add(depth, f"return {value};" if value else "return;")
            elif kind == "continue":
                self.add(depth, f"goto {continue_label};" if continue_label else "continue;")
            elif kind == "break":
                self.add(depth, "break;")
            else:
                raise ValueError(f"Unknown intermediate statement {kind}")

    def function_signature(self, entry):
        params = ", ".join(f'{cpp_type(item["type"])} {item["name"]}' for item in entry["parameters"])
        return f'static {cpp_type(entry["type"])} {entry["name"]}({params})'

    def generate(self, program):
        for name, entry in program["shared"].items():
            self.locate(entry)
            identifier = "py_var_" + name.encode("utf-8").hex()
            value = emit_expression(entry["expression"])
            self.add(0, f'SharedValue<{cpp_type(entry["type"])}> {identifier}{{{value}}};')
        for entry in program["functions"].values():
            self.locate(entry)
            self.add(0, self.function_signature(entry) + ";")
        for entry in program["functions"].values():
            self.locate(entry)
            self.add(0, self.function_signature(entry) + " {")
            self.add(1, "ev3studio::detail::CheckCancelled();")
            self.body(entry["body"], 1)
            self.add(0, "}")
        self.add(0, "int main() {")
        self.body(program["main"], 1)
        self.add(1, "return 0;")
        self.add(0, "}")
        return "\n".join(self.lines) + "\n"


def generate(program):
    return Generator().generate(program)
