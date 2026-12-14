#include "EV3BasicVm.h"

#include "EV3VmCompiler.h"
#include "EV3VmSyntax.h"

#include <QSet>
#include <QScopedValueRollback>

#include <cmath>
#include <optional>

#ifdef main
#undef main
#endif

namespace studio::EV3BasicCompiler {
namespace {
using namespace EV3VmSyntax;

struct NativeRequired {};
[[noreturn]] void fallback() { throw NativeRequired{}; }

enum class Type { Number, Boolean, Text, Void };
struct Value {
    Type type;
    Expression expression;
};

Expression make(Expression::Kind kind, const QString &text, int line, const QList<Expression> &operands = {}) {
    return {kind, text, operands, line};
}

Expression number(int value, int line) {
    return make(Expression::Kind::Number, QString::number(value), line);
}

Expression test(bool value, int line) {
    return make(Expression::Kind::Boolean, value ? QStringLiteral("true") : QStringLiteral("false"), line);
}

Expression cast(const QString &type, const Expression &value) {
    return make(Expression::Kind::Cast, type, value.line, {value});
}

Value operation(const QString &name, const QList<Expression> &args, Type type, int line) {
    return {type, make(Expression::Kind::Call, name, line, args)};
}

std::optional<double> literal(const Expression &value) {
    if (value.kind == Expression::Kind::Unary && (value.text == "+" || value.text == "-")) {
        const auto operand = literal(value.operands.first());
        if (operand) return value.text == "-" ? -*operand : *operand;
    }
    if (value.kind != Expression::Kind::Number) return std::nullopt;
    bool valid = false;
    const auto result = value.text.toDouble(&valid);
    return valid && std::isfinite(result) ? std::optional<double>(result) : std::nullopt;
}

Statement write(Statement::Kind kind, const QString &name, const Expression &value, int line) {
    Statement statement;
    statement.kind = kind;
    statement.name = name;
    statement.type = kind == Statement::Kind::Declare ? "double" : "=";
    statement.expression = value;
    statement.line = line;
    return statement;
}

class Lowering {
public:
    Lowering(const Program &source, const QMap<QString, QString> &aliases)
        : source_(source), aliases_(aliases) {}

    Program run() {
        result_.main = statements(source_.main);
        for (auto variable = variables_.cbegin(); variable != variables_.cend(); ++variable) {
            const bool flag = flags_.contains(variable.key());
            const auto line = variable.value();
            auto decl = write(Statement::Kind::Declare, variable.key(),
                              flag ? test(false, line) : number(0, line), line);
            if (flag) decl.type = "bool";
            result_.globals.append(decl);
        }
        return result_;
    }

private:
    QString variable(const QString &name, int line, Type type = Type::Number) {
        if (aliases_.contains(name) || arrays_.contains(name)) fallback();
        const auto key = "basic_var_" + name;
        // Preserve BASIC's dynamic semantics via the native backend when the
        // same name is used as both a number and a logical value.
        if (type != Type::Boolean && type != Type::Number) fallback();
        if (variables_.contains(key) && flags_.contains(key) != (type == Type::Boolean)) fallback();
        if (type == Type::Boolean) flags_.insert(key);
        variables_.insert(key, line);
        return key;
    }

    static Expression numeric(const Value &value) {
        if (value.type != Type::Number) fallback();
        return value.expression;
    }

    static Expression truth(const Value &value) {
        if (value.type == Type::Text) {
            if (value.expression.kind != Expression::Kind::String)
                return operation("BasicTextTruth", {value.expression}, Type::Boolean, value.expression.line).expression;
            const auto &text = value.expression.text;
            return test(text == "True" || text == "true" || text == "TRUE", value.expression.line);
        }
        if (value.type == Type::Boolean || value.type == Type::Number) return value.expression;
        fallback();
    }

    static Expression text(const Value &value) {
        if (value.type != Type::Text || value.expression.kind != Expression::Kind::String) fallback();
        return value.expression;
    }

    static Expression displayText(const Value &value) {
        const auto line = value.expression.line;
        if (value.type == Type::Text) return value.expression;
        if (value.type == Type::Number)
            return operation("BasicNumberText", {value.expression}, Type::Text, line).expression;
        if (value.type == Type::Boolean)
            return operation("BasicBooleanText", {value.expression}, Type::Text, line).expression;
        fallback();
    }

    Expression exprName(const QString &name, int line) const {
        return make(Expression::Kind::Name, name, line);
    }

    Value expression(const Expression &input) {
        using Kind = Expression::Kind;
        const auto &name = input.text;
        const auto line = input.line;
        if (const auto fixed = literal(input)) {
            if (std::abs(*fixed) <= 16777216.0 && std::trunc(*fixed) == *fixed)
                return {Type::Number, number(int(*fixed), line)};
            if (!std::isfinite(float(*fixed)) || (*fixed != 0 && float(*fixed) == 0)) fallback();
            auto spelling = QString::number(*fixed, 'g', 17);
            if (!spelling.contains('.') && !spelling.contains('e')) spelling += ".0";
            return {Type::Number, make(Kind::Number, spelling, line)};
        }
        switch (input.kind) {
        case Kind::Boolean:
            return {Type::Boolean, input};
        case Kind::String:
            return {Type::Text, input};
        case Kind::Name: {
            const auto alias = aliases_.constFind(name);
            if (alias == aliases_.constEnd()) {
                const auto key = "basic_var_" + name;
                if (flags_.contains(key)) {
                    if (!assignedFlags_.contains(key)) fallback();
                    return {Type::Boolean, exprName(key, line)};
                }
                return {Type::Number, exprName(variable(name, line), line)};
            }
            bool sensor = false;
            const auto port = alias->toInt(&sensor);
            if (sensor) return {Type::Number, number(port, line)};
            return {Type::Text, make(Kind::String, *alias, line)};
        }
        case Kind::Call:
            return call(input);
        case Kind::Unary: {
            const auto value = expression(input.operands.first());
            if (name == "not") return {Type::Boolean, make(Kind::Unary, "!", line, {truth(value)})};
            return {Type::Number, make(Kind::Unary, name, line, {numeric(value)})};
        }
        case Kind::Binary: {
            const auto left = expression(input.operands[0]), right = expression(input.operands[1]);
            if (name == "and" || name == "or")
                return {Type::Boolean, make(Kind::Binary, name == "and" ? QStringLiteral("&&") : QStringLiteral("||"),
                                            line, {truth(left), truth(right)})};
            static const QHash<QString, QString> compare{
                {"=", "=="}, {"<>", "!="}, {"<", "<"}, {">", ">"}, {"<=", "<="}, {">=", ">="}
            };
            const auto comparison = compare.constFind(name);
            if (comparison != compare.constEnd() && left.type == Type::Boolean && right.type == Type::Boolean &&
                (name == "=" || name == "<>"))
                return {Type::Boolean, make(Kind::Binary, *comparison, line, {left.expression, right.expression})};
            if ((name == "=" || name == "<>") && (left.type == Type::Text || right.type == Type::Text)) {
                if (left.type == Type::Text && right.type == Type::Text &&
                    (left.expression.text == "BasicButtonsCurrent" || right.expression.text == "BasicButtonsCurrent")) {
                    const auto equal = operation("BasicTextEqual", {left.expression, right.expression}, Type::Boolean, line);
                    return name == "=" ? equal : Value{Type::Boolean, make(Kind::Unary, "!", line, {equal.expression})};
                }
                const auto &flag = left.type == Type::Text ? right : left;
                const auto &label = left.type == Type::Text ? left : right;
                if (flag.type == Type::Boolean) {
                    if (label.expression.kind != Kind::String ||
                        (label.expression.text != "True" && label.expression.text != "False"))
                        fallback();
                    return {Type::Boolean, make(Kind::Binary, *comparison, line,
                                               {flag.expression, test(label.expression.text == "True", line)})};
                }
            }
            const QList<Expression> args{cast("double", numeric(left)), cast("double", numeric(right))};
            if (comparison != compare.constEnd())
                return {Type::Boolean, make(Kind::Binary, *comparison, line, args)};
            if (name == "^") return operation("std::pow", args, Type::Number, line);
            if (name == "/") return operation("BasicDivide", args, Type::Number, line);
            if (name == "mod") return operation("BasicRemainder", args, Type::Number, line);
            return {Type::Number, make(Kind::Binary, name, line, args)};
        }
        default:
            fallback();
        }
    }

    Value subroutine(const QString &name, int line) {
        const auto key = "basic_sub_" + name;
        if (active_.contains(key) || active_.size() >= 32) fallback();
        if (!result_.functions.contains(key)) {
            active_.insert(key);
            const auto code = statements(source_.functions.value(name).body);
            active_.remove(key);
            result_.functions.insert(key, {QStringLiteral("void"), {}, code});
        }
        return operation(key, {}, Type::Void, line);
    }

    Value call(const Expression &input) {
        const auto &name = input.text;
        const auto line = input.line;
        if (name == "[]" || name == "[]=") return arrayAccess(input);
        if (source_.functions.contains(name) && input.operands.isEmpty()) return subroutine(name, line);
        QList<Value> args;
        for (const auto &operand : input.operands) args.append(expression(operand));
        const auto num = [&](int index) { return numeric(args.at(index)); };
        const auto str = [&](int index) { return text(args.at(index)); };
        const auto command = [&](const QString &vmName, const QList<Expression> &operands = {}, Type type = Type::Void) {
            return operation(vmName, operands, type, line);
        };

        if (name.startsWith("motor.")) {
            const auto ports = str(0).text.toUpper();
            QList<Expression> motors;
            QString used;
            for (const auto port : ports) {
                if (port < 'A' || port > 'D') fallback();
                if (used.contains(port)) continue;
                used += port;
                motors.append(cast("MotorPort", number(port.unicode() - 'A', line)));
            }
            if (motors.isEmpty()) fallback();
            if (name == "motor.start") return command("SetMotorSpeed", motors + QList<Expression>{num(1)});
            if (name == "motor.startpower") return command("SetMotorPower", motors + QList<Expression>{num(1)});
            if (name == "motor.stop") return command("StopMotor", motors + QList<Expression>{truth(args[1])});
            if (name == "motor.resetcount") return command("BasicMotorReset", motors);
            if (name == "motor.wait") return command("BasicMotorWait", motors);
            if (name == "motor.isbusy") return command("BasicMotorBusy", motors, Type::Boolean);
            if (name == "motor.getcount" && motors.size() == 1) return command("GetMotorEncoder", motors, Type::Number);
            if (name == "motor.getspeed" && motors.size() == 1) return command("BasicMotorSpeed", motors, Type::Number);
            if (name == "motor.move")
                return command("BasicMotorMove", motors + QList<Expression>{num(1), num(2), truth(args[3])});
            static const QSet<QString> synchronized{
                "motor.startsync", "motor.movesync", "motor.schedulesync", "motor.startsteer",
                "motor.movesteer", "motor.schedulesteer"
            };
            if (synchronized.contains(name) && motors.size() == 2) {
                const auto continuous = args.size() == 3;
                return command("BasicMotorSync", motors + QList<Expression>{
                    num(1), num(2), test(name.endsWith("steer"), line),
                    test(continuous, line), continuous ? number(0, line) : num(3),
                    continuous ? test(true, line) : truth(args[4]),
                    test(name.startsWith("motor.move"), line)});
            }
            fallback();
        }

        if (name.startsWith("sensor.")) {
            auto port = args[0].type == Type::Text
                ? str(0).text.toDouble() : literal(num(0)).value_or(0);
            if (port < 1 || port > 4 || std::trunc(port) != port) fallback();
            const auto sensor = cast("SensorPort", number(int(port), line));
            if (name == "sensor.readpercent") return command("BasicSensorPercent", {sensor}, Type::Number);
            if (name == "sensor.readrawvalue") {
                const auto channel = literal(num(1));
                if (!channel || *channel < 0 || *channel >= 3) fallback();
                return command("BasicSensorRaw", {sensor, number(int(*channel), line)}, Type::Number);
            }
            if (name == "sensor.setmode") {
                const auto mode = literal(num(1));
                if (!mode || *mode < 0 || *mode > 7 || std::trunc(*mode) != *mode) fallback();
                return command("BasicSensorSetMode", {sensor, number(int(*mode), line)});
            }
            if (name == "sensor.getmode") return command("BasicSensorGetMode", {sensor}, Type::Number);
            if (name == "sensor.gettype") return command("BasicSensorType", {sensor}, Type::Number);
            fallback();
        }

        if (name == "program.delay") return command("BasicDelay", {num(0)});
        if (name == "program.end") return command("BasicEnd");
        if (name == "ev3.time") return command("Time", {}, Type::Number);
        if (name == "ev3.setledcolor") {
            const auto color = str(0).text.toUpper();
            const auto index = QStringList{"OFF", "GREEN", "RED", "ORANGE"}.indexOf(color);
            if (index < 0) fallback();
            const auto effect = QStringList{"NORMAL", "FLASH", "PULSE"}.indexOf(str(1).text.toUpper());
            if (index != 0 && effect < 0) fallback();
            return command("SetLED", {cast("LEDColor", number(index == 0 ? 0 : int(index + 3 * effect), line))});
        }

        if (name == "speaker.tone") return command("BasicTone", {num(0), num(1), num(2)});
        if (name == "speaker.note") {
            const auto pitch = str(1).text.toUpper();
            if (pitch.size() != 2 && pitch.size() != 3) fallback();
            const auto key = QStringLiteral("C D EF G A B").indexOf(pitch.front());
            const auto octave = pitch.back().digitValue();
            if (key < 0 || pitch.front() == ' ' || octave < 4 || octave > 7 ||
                (pitch.size() == 3 && pitch[1] != '#')) fallback();
            const auto steps = key + (pitch.size() == 3 ? 1 : 0) + 12 * (octave - 4) - 9;
            const auto hz = int(std::round(440 * std::pow(2., steps / 12.)));
            return command("BasicTone", {num(0), number(hz, line), num(2)});
        }
        if (name == "speaker.stop") return command("StopSound");
        if (name == "speaker.wait") return command("BasicSoundWait");
        if (name == "speaker.isbusy") return command("BasicSoundBusy", {}, Type::Boolean);
        if (name == "buttons.wait") return command("BasicButtonWait");
        if (name == "buttons.flush") return command("BasicButtonFlush");
        if (name == "buttons.current") return command("BasicButtonsCurrent", {}, Type::Text);

        if (name == "text.append")
            return command("BasicTextAppend", {displayText(args[0]), displayText(args[1])}, Type::Text);
        if (name == "text.getlength" && args[0].expression.kind == Expression::Kind::String)
            return {Type::Number, number(int(str(0).text.size()), line)};
        if (name == "text.getlength")
            return command("BasicTextLength", {displayText(args[0])}, Type::Number);
        if (name == "text.startswith" || name == "text.endswith") {
            const auto first = str(0).text, second = str(1).text;
            const auto matches = name == "text.startswith" ? first.startsWith(second) : first.endsWith(second);
            return {Type::Boolean, test(matches, line)};
        }

        if (name == "lcd.clear") return command("BasicLcdClear");
        if (name == "lcd.update") return command("BasicLcdUpdate");
        if (name == "lcd.stopupdate") return command("BasicLcdHold");
        if (name == "lcd.text") return command("BasicLcdText", {num(0), num(1), num(2), num(3), displayText(args[4])});
        if (name == "lcd.write")
            return command("BasicLcdText", {number(1, line), num(0), num(1), number(0, line), displayText(args[2])});
        static const QHash<QString, QString> drawing{
            {"lcd.pixel", "BasicLcdPixel"}, {"lcd.line", "BasicLcdLine"}, {"lcd.rect", "BasicLcdRect"},
            {"lcd.fillrect", "BasicLcdFillRect"}, {"lcd.circle", "BasicLcdCircle"},
            {"lcd.fillcircle", "BasicLcdFillCircle"}, {"lcd.inverserect", "BasicLcdInvert"}
        };
        if (const auto draw = drawing.constFind(name); draw != drawing.constEnd()) {
            QList<Expression> operands;
            for (const auto &arg : args) operands.append(numeric(arg));
            return command(*draw, operands);
        }

        if (name == "math.pi")
            return {Type::Number, make(Expression::Kind::Number, "3.141592653589793", line)};
        static const QHash<QString, QString> mathematics{
            {"math.abs", "std::fabs"}, {"math.min", "std::min"}, {"math.max", "std::max"},
            {"math.floor", "std::floor"}, {"math.ceiling", "std::ceil"}, {"math.round", "std::round"},
            {"math.truncate", "std::trunc"},
            {"math.power", "std::pow"}, {"math.squareroot", "std::sqrt"}, {"math.sin", "std::sin"},
            {"math.cos", "std::cos"}, {"math.tan", "std::tan"}, {"math.remainder", "BasicRemainder"},
            {"math.arcsin", "std::asin"}, {"math.arccos", "std::acos"}, {"math.arctan", "std::atan"},
            {"math.getdegrees", "RadiansToDegrees"}, {"math.getradians", "DegreesToRadians"},
            {"math.log", "std::log10"}, {"math.naturallog", "std::log"}, {"math.getrandomnumber", "BasicRandom"}
        };
        if (const auto math = mathematics.constFind(name); math != mathematics.constEnd()) {
            QList<Expression> operands;
            for (const auto &arg : args) operands.append(cast("double", numeric(arg)));
            return command(*math, operands, Type::Number);
        }
        fallback();
    }

    Expression arrayKey(const QString &name, int dimensions, int line) {
        if (aliases_.contains(name) || variables_.contains("basic_var_" + name)) fallback();
        if (dimensions < 1 || dimensions > 4) fallback();
        const auto key = make(Expression::Kind::String, name, line);
        if (!arrays_.contains(name)) {
            arrays_.insert(name, dimensions);
            const auto code = operation("BasicArrayInit", {key, number(dimensions, line)}, Type::Void, line);
            result_.globals.append(write(Statement::Kind::Expression, {}, code.expression, line));
        } else if (arrays_.value(name) != dimensions) {
            fallback();
        }
        return key;
    }

    Value arrayAccess(const Expression &input) {
        const auto &name = input.operands.first().text;
        const bool writeElement = input.text == "[]=";
        const int dimensions = int(input.operands.size()) - 1 - int(writeElement);
        const auto key = arrayKey(name, dimensions, input.line);
        QList<Expression> args{key};
        for (int i = 1; i < input.operands.size(); ++i)
            args.append(numeric(expression(input.operands[i])));
        return operation(writeElement ? "BasicArrayWrite" : "BasicArrayRead", args,
                         writeElement ? Type::Void : Type::Number, input.line);
    }

    Statement vectorBuild(const Statement &input) {
        const auto &operationName = input.expression.text;
        const auto &operands = input.expression.operands;
        const auto line = input.line;
        QList<Expression> args{arrayKey(input.name, 1, line), numeric(expression(operands[0]))};
        if (operationName == "vector.init") {
            args.append(numeric(expression(operands[1])));
        } else {
            for (int i = 1; i < operands.size(); ++i) {
                if (operands[i].kind != Expression::Kind::Name) fallback();
                args.append(arrayKey(operands[i].text, 1, line));
            }
        }
        const auto code = operation(operationName == "vector.init" ? "BasicVectorInit" : "BasicVectorAdd",
                                    args, Type::Void, line);
        return write(Statement::Kind::Expression, {}, code.expression, line);
    }

    QList<Statement> statements(const QList<Statement> &input) {
        // A loop may run zero times and an If branch may be skipped. A flag
        // first assigned inside one body is not initialized outside that body.
        QScopedValueRollback<QSet<QString>> restore(assignedFlags_);
        QList<Statement> result;
        for (auto statement : input) {
            switch (statement.kind) {
            case Statement::Kind::Assign:
                if (statement.expression.kind == Expression::Kind::Call &&
                    (statement.expression.text == "vector.init" || statement.expression.text == "vector.add")) {
                    statement = vectorBuild(statement);
                } else {
                    const auto value = expression(statement.expression);
                    statement.name = variable(statement.name, statement.line, value.type);
                    if (value.type == Type::Boolean) assignedFlags_.insert(statement.name);
                    statement.type = "=";
                    statement.expression = value.expression;
                }
                break;
            case Statement::Kind::Expression:
                statement.expression = expression(statement.expression).expression;
                break;
            case Statement::Kind::If:
            case Statement::Kind::While:
                statement.expression = truth(expression(statement.expression));
                statement.body = statements(statement.body);
                statement.otherwise = statements(statement.otherwise);
                break;
            case Statement::Kind::For:
                statement = countedLoop(statement);
                break;
            case Statement::Kind::Break:
            case Statement::Kind::Continue:
            case Statement::Kind::Return:
                break;
            default:
                fallback();
            }
            result.append(statement);
        }
        return result;
    }

    Statement countedLoop(const Statement &input) {
        const auto &bounds = input.expression.operands;
        const auto line = input.line;
        const auto prefix = "basic_for_" + QString::number(line);
        const auto counter = prefix + "_counter", limit = prefix + "_limit", step = prefix + "_step";
        const auto ref = exprName(counter, line), end = exprName(limit, line), delta = exprName(step, line);
        auto result = input;
        result.setup = {
            write(Statement::Kind::Declare, counter, numeric(expression(bounds[0])), line),
            write(Statement::Kind::Declare, limit, numeric(expression(bounds[1])), line),
            write(Statement::Kind::Declare, step, numeric(expression(bounds[2])), line),
            write(Statement::Kind::Expression, {},
                  operation("BasicForCheck", {ref, end, delta}, Type::Void, line).expression, line)
        };
        const auto increasing = make(Expression::Kind::Binary, ">", line, {delta, number(0, line)});
        const auto up = make(Expression::Kind::Binary, "<=", line, {ref, end});
        const auto down = make(Expression::Kind::Binary, ">=", line, {ref, end});
        result.expression = make(Expression::Kind::Conditional, {}, line, {increasing, up, down});
        result.body = {
            write(Statement::Kind::Assign, variable(input.name, line), ref, line),
            write(Statement::Kind::Assign, counter, operation("BasicForAdvance", {ref, delta}, Type::Number, line).expression, line)
        };
        result.body += statements(input.body);
        return result;
    }

    const Program &source_;
    const QMap<QString, QString> &aliases_;
    QMap<QString, int> variables_;
    QSet<QString> flags_, assignedFlags_;
    QHash<QString, int> arrays_;
    QSet<QString> active_;
    Program result_;
};
} // namespace

QByteArray compileVm(const Program &syntax, const QMap<QString, QString> &aliases, const QJsonObject &devices) {
    try {
        return EV3VmCompiler::compileBasicSyntax(Lowering(syntax, aliases).run(), devices).program;
    } catch (const NativeRequired &) {
        return {};
    }
}
}
