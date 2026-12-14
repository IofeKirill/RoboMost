#include "EV3VisualCode.h"

#include "ApplicationPaths.h"
#include "EV3VmSyntax.h"
#include "Localization.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <cmath>

#ifdef main
#undef main
#endif

namespace studio::EV3VisualCode {
namespace {
using namespace EV3VmSyntax;

struct Unsupported { QString detail; };
[[noreturn]] void reject(const QString &detail) { throw Unsupported{detail}; }

QString unqualified(QString name) {
    if (name.startsWith("::")) name.remove(0, 2);
    return name;
}

QString literal(const QString &value, bool python) {
    if (!python) {
        auto escaped = value;
        if (escaped.contains('\n') || escaped.contains('\r') || escaped.contains(QChar::Null))
            reject(QStringLiteral("текст с переносом строки"));
        return '"' + escaped.replace("\"", "\"\"") + '"';
    }
    const auto json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

const QHash<QString, QString> &pythonCommands() {
    static const auto commands = [] {
        QHash<QString, QString> result;
        const QString relative = "/runtime/ev3-python/commands.json";
        QStringList paths{ApplicationPaths::dataDirectory() + relative};
#ifdef STUDIO_SOURCE_DIR
        paths.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + relative);
#endif
        for (const auto &path : paths) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            for (const auto &item : QJsonDocument::fromJson(file.readAll()).array()) {
                const auto row = item.toObject();
                result.insert(row.value("cpp").toString(), row.value("name").toString());
            }
            break;
        }
        return result;
    }();
    return commands;
}

bool mentions(const Expression &value, const QString &name) {
    if (value.kind == Expression::Kind::Name && unqualified(value.text) == name) return true;
    for (const auto &operand : value.operands) if (mentions(operand, name)) return true;
    return false;
}

bool mentions(const QList<Statement> &list, const QString &name) {
    for (const auto &item : list) {
        if (item.name == name || mentions(item.expression, name) || mentions(item.body, name) ||
            mentions(item.otherwise, name) || mentions(item.setup, name) || mentions(item.update, name)) return true;
    }
    return false;
}

class Renderer {
public:
    Renderer(const Program &program, QJsonObject robot, bool python)
        : program_(program), robot_(std::move(robot)), python_(python) {}

    QString render() {
        for (const auto &item : program_.globals) {
            variables_.insert(item.name);
            types_[item.name] = item.type;
        }
        auto names = program_.functions.keys();
        names.sort();
        if (python_) {
            emitLine("import ev3", 0);
            for (const auto &value : program_.globals) {
                for (const auto &name : names) {
                    if (!mentions(program_.functions.value(name).body, value.name)) continue;
                    static const QSet<Expression::Kind> literalKinds{Expression::Kind::None, Expression::Kind::Number,
                                                                    Expression::Kind::Boolean, Expression::Kind::Unary};
                    if (!literalKinds.contains(value.expression.kind)) reject(value.name);
                    shared_.insert(value.name);
                    emitLine(variable(value.name) + " = ev3.SharedValue(" + initial(value) + ')', 0);
                    break;
                }
            }
        } else {
            statements(program_.globals, 0);
            statements(program_.main, 0, true);
            // BASIC executes top-level code only, so definitions can follow it.
        }
        for (const auto &name : names) {
            const auto &function = program_.functions[name];
            if (python_) {
                QStringList parameters;
                for (const auto &argument : function.parameters) {
                    const auto type = argument.type == "bool" ? QStringLiteral("bool")
                        : argument.type == "int" ? QStringLiteral("int") : QStringLiteral("float");
                    parameters.append(variable(argument.name) + ": " + type);
                    variables_.insert(argument.name);
                    types_[argument.name] = argument.type;
                }
                emitLine("def " + variable(name) + '(' + parameters.join(", ") + "):", 0);
                body(function.body, 1);
            } else {
                if (!function.parameters.isEmpty() || function.type != "void") reject(name);
                emitLine("Sub " + variable(name), 0);
                statements(function.body, 1);
                emitLine("EndSub", 0);
            }
            code_ += '\n';
        }
        if (python_) {
            const bool wrap = earlyReturn(program_.main);
            if (wrap) emitLine("def rm_run_program():", 0);
            for (const auto &value : program_.globals)
                if (!shared_.contains(value.name)) statements({value}, int(wrap));
            statements(program_.main, int(wrap), true);
            if (wrap) emitLine("rm_run_program()", 0);
        }
        return code_;
    }

private:
    QString variable(const QString &name) const {
        // Prefix source identifiers so neither target confuses them with API names or keywords.
        return "rm_" + name;
    }

    void emitLine(const QString &line, int depth) { code_ += QString(depth * 4, ' ') + line + '\n'; }

    QString initial(const Statement &item) {
        if (item.expression.kind == Expression::Kind::None) {
            if (item.type == "bool") return "False";
            if (item.type == "double" || item.type == "float") return "0.0";
            if (item.type == "std::string") return "\"\"";
            return "0";
        }
        auto value = expression(item.expression);
        if (python_ && (item.type == "double" || item.type == "float" || item.type == "RoboMost::Variable") &&
            item.expression.kind == Expression::Kind::Number && !value.contains('.') && !value.contains('e', Qt::CaseInsensitive))
            value += ".0";
        return value;
    }

    QString assignment(const QString &rawName, const QString &value) const {
        const auto name = unqualified(rawName);
        auto typed = value;
        if (python_) {
            const auto type = types_.value(name);
            if (type == "double" || type == "float" || type == "RoboMost::Variable") typed = "float(" + value + ')';
            else if (type == "bool" || type == "int") typed = type + '(' + value + ')';
        }
        if (shared_.contains(name)) return variable(name) + ".Set(" + typed + ')';
        return variable(name) + " = " + typed;
    }

    QString readVariable(const QString &name) const {
        return variable(name) + (shared_.contains(name) ? ".Get()" : "");
    }

    QString named(const QString &name) const {
        for (const auto *group : {"motorNames", "sensorNames"}) {
            const auto aliases = robot_.value(group).toObject();
            for (auto entry = aliases.begin(); entry != aliases.end(); ++entry)
                if (entry.value().toString().split(',').contains(name))
                    return group == QStringLiteral("sensorNames") ? "S" + entry.key() : entry.key();
        }
        return name;
    }

    QString binary(const QString &op, const Expression &left, const Expression &right) {
        if (left.kind == Expression::Kind::Call && unqualified(left.text) == "RoboMost::Compare" &&
            left.operands.size() == 2 && right.kind == Expression::Kind::Number && right.text == "0")
            return binary(op, left.operands[0], left.operands[1]);

        if (op == "&" || op == "|" || op == "^" || op == "<<" || op == ">>") reject(op);
        auto token = op;
        if (op == "&&") token = python_ ? "and" : "And";
        if (op == "||") token = python_ ? "or" : "Or";
        if (!python_ && op == "==") token = "=";
        if (!python_ && op == "!=") token = "<>";
        if (!python_ && op == "%") token = "Mod";
        return '(' + expression(left) + ' ' + token + ' ' + expression(right) + ')';
    }

    QString expression(const Expression &value) {
        using Kind = Expression::Kind;
        const auto name = unqualified(value.text);
        switch (value.kind) {
        case Kind::Number: {
            auto spelling = name;
            if (spelling.endsWith('f', Qt::CaseInsensitive)) spelling.chop(1);
            return spelling;
        }
        case Kind::Boolean:
            return value.text == "true" ? "True" : "False";
        case Kind::String:
            return literal(value.text, python_);
        case Kind::Name: {
            if (variables_.contains(name)) return readVariable(name);
            const auto port = named(name);
            if (QRegularExpression("^(?:[A-D]|S[1-4]|IN[1-4])$").match(port).hasMatch()) {
                if (python_) return "ev3." + (port.startsWith("IN") ? "S" + port.mid(2) : port);
                return port.size() == 1 ? literal(port, false) : port.right(1);
            }
            if (python_) {
                static const QSet<QString> constants{
                    "Up","Enter","Down","Right","Left","Back","NoColor","Black","Blue","GreenColor","Yellow",
                    "RedColor","White","Brown","Off","Green","Red","Orange","GreenFlash","RedFlash","OrangeFlash",
                    "GreenPulse","RedPulse","OrangePulse"
                };
                if (constants.contains(name) || name.startsWith("ColorSensorMode::") ||
                    name.startsWith("ScreenFont::") || name.startsWith("ScreenIcon::")) {
                    auto qualified = name;
                    return "ev3." + qualified.replace("::", ".");
                }
            }
            const QStringList colors{"NoColor","Black","Blue","GreenColor","Yellow","RedColor","White","Brown"};
            if (!python_ && colors.contains(name)) return QString::number(colors.indexOf(name));
            reject(name);
        }
        case Kind::Unary:
            if (name == "~") reject(name);
            return '(' + (name == "!" ? (python_ ? QStringLiteral("not ") : QStringLiteral("Not ")) : name)
                + expression(value.operands.first()) + ')';
        case Kind::Binary:
            return binary(value.text, value.operands[0], value.operands[1]);
        case Kind::Conditional:
            reject(QStringLiteral("?:"));
        case Kind::Cast:
            if (python_ && (name == "int" || name == "double" || name == "float" || name == "bool"))
                return (name == "double" ? QStringLiteral("float") : name) + '(' + expression(value.operands[0]) + ')';
            if (!python_ && (name == "double" || name == "float")) return expression(value.operands[0]);
            reject(name);
        case Kind::Call:
            return call(name, value.operands);
        default:
            reject(name);
        }
    }

    QString call(const QString &name, const QList<Expression> &args) {
        if (name == "Visual::Get" && args.size() == 1) return expression(args.first());
        QStringList values;
        for (const auto &arg : args) values.append(expression(arg));
        if (program_.functions.contains(name)) return variable(name) + '(' + values.join(", ") + ')';
        if (name == "RoboMost::Value" && args.isEmpty()) return python_ ? "0.0" : "0";
        if ((name == "std::string" || name == "RoboMost::Value") && args.size() == 1) return values[0];
        if (name == "RoboMost::Number" && args.size() == 1) return python_ ? "float(" + values[0] + ')' : values[0];
        if (name == "RoboMost::Boolean" && args.size() == 1) return values[0];
        if (name == "RoboMost::Text" && args.size() == 1)
            return python_ ? "str(" + values[0] + ")" : "Text.Append(\"\", " + values[0] + ')';
        if (name == "RoboMost::Integer" && args.size() == 1)
            return python_ ? "int(" + values[0] + ")" : "Math.Truncate(" + values[0] + ')';
        if (name == "RoboMost::Milliseconds" && args.size() == 1) {
            const auto millis = values[0] + " * 1000";
            return python_ ? "int(" + millis + " + 0.5)" : "Math.Round(" + millis + ')';
        }
        static const QHash<QString, QString> math{
            {"std::abs", "Math.Abs"}, {"std::fabs", "Math.Abs"}, {"std::min", "Math.Min"}, {"std::max", "Math.Max"},
            {"std::pow", "Math.Power"}, {"std::floor", "Math.Floor"}, {"std::ceil", "Math.Ceiling"},
            {"std::sqrt", "Math.SquareRoot"}, {"std::sin", "Math.Sin"}, {"std::cos", "Math.Cos"}, {"std::tan", "Math.Tan"}
        };
        if (!python_ && math.contains(name)) return math.value(name) + '(' + values.join(", ") + ')';
        if (python_ && name == "std::abs") return "ev3.fabs(" + values.join(", ") + ')';
        if (python_ && (name == "std::min" || name == "std::max") && values.size() == 2) {
            const auto command = name == "std::min" ? "ev3.minimum" : "ev3.maximum";
            return QString(command) + "(float(" + values[0] + "), float(" + values[1] + "))";
        }
        if (name == "ev3studio::detail::CheckCancelled" && args.isEmpty())
            return python_ ? "ev3.Wait(0)" : "Program.Delay(0)";
        if (name == "RoboMost::Modulo" && args.size() == 2)
            return '(' + values[0] + (python_ ? " % " : " Mod ") + values[1] + ')';
        if ((name == "std::trunc" || name == "trunc") && args.size() == 1) {
            if (python_) return "int(" + values[0] + ')';
            return "Math.Truncate(" + values[0] + ')';
        }
        if (name == "std::isfinite" && args.size() == 1 && args[0].kind == Expression::Kind::Name)
            return '(' + values[0] + " >= -3.4e38 " + (python_ ? QStringLiteral("and") : QStringLiteral("And")) +
                ' ' + values[0] + " <= 3.4e38)";
        if (python_) {
            const auto command = pythonCommands().value(name);
            if (command.isEmpty()) reject(name);
            return "ev3." + command + '(' + values.join(", ") + ')';
        }
        return basicCall(name, values);
    }

    QString basicCall(const QString &name, const QStringList &args) {
        const auto command = [](const QString &identifier, const QStringList &values) {
            return identifier + '(' + values.join(", ") + ')';
        };
        static const QHash<QString, QString> direct{
            {"Wait", "Program.Delay"}, {"GetMotorEncoder", "Motor.GetCount"}, {"ResetMotorEncoder", "Motor.ResetCount"},
            {"IsMotorBusy", "Motor.IsBusy"}, {"WaitUntilMotorStop", "Motor.Wait"},
            {"GetColorReflected", "Sensor.ReadPercent"}, {"ClearScreen","LCD.Clear"}, {"StopSound","Speaker.Stop"}
        };
        if (direct.contains(name)) return command(direct.value(name), args);
        if (name == "WriteTextFile" && (args.size() == 2 || args.size() == 3))
            return command("EV3File.WriteText", {args[0], args[1], args.size() == 3 ? args[2] : QStringLiteral("False")});
        if (name == "GetUltrasonicDistance" || name == "GetGyroAngle") return command("Sensor.ReadRawValue", {args[0], "0"});
        if (name == "GetTouch") return '(' + command("Sensor.ReadPercent", args) + " > 0)";
        if (name == "SetMotorSpeed" || name == "SetMotorPower" || name == "StopMotor" || name == "SetMotorDegrees") {
            QString ports;
            int prefix = 0;
            static const QRegularExpression motor(R"port(^"([A-D])"$)port");
            while (prefix < args.size()) {
                const auto match = motor.match(args[prefix]);
                if (!match.hasMatch()) break;
                ports += match.captured(1);
                ++prefix;
            }
            if (ports.isEmpty()) reject(name);
            const auto port = literal(ports, false);
            const auto rest = args.mid(prefix);
            if (name == "StopMotor" && rest.size() <= 1)
                return command("Motor.Stop", {port, rest.isEmpty() ? QStringLiteral("True") : rest[0]});
            if ((name == "SetMotorSpeed" || name == "SetMotorPower") && rest.size() == 1)
                return command(name == "SetMotorSpeed" ? "Motor.Start" : "Motor.StartPower", {port, rest[0]});
            if (name == "SetMotorDegrees" && rest.size() >= 2 && rest.size() <= 4 &&
                (rest.size() < 4 || rest[3] == "True")) {
                auto degrees = rest[1];
                degrees.remove('(').remove(')');
                bool constant = false;
                const auto angle = degrees.trimmed().toDouble(&constant);
                if (!constant) reject(name);
                const auto speed = (angle < 0 ? QStringLiteral("-") : QString()) + "Math.Abs(" + rest[0] + ')';
                return command("Motor.Move", {port, speed, rest[1], rest.size() < 3 ? QStringLiteral("True") : rest[2]});
            }
            reject(name);
        }
        if (name == "StopAllMotors" && args.size() <= 1)
            return command("Motor.Stop", {"\"ABCD\"", args.isEmpty() ? QStringLiteral("True") : args[0]});
        if (name == "SetSensorMode" && args.size() == 2) {
            static const QSet<QString> defaultModes{
                "\"reflected\"", "\"distanceCm\"", "\"angle\"", "\"touch\"", "\"proximity\""
            };
            if (defaultModes.contains(args[1])) return command("Sensor.SetMode", {args[0], "0"});
        }
        if (name == "Time" && args.isEmpty()) return "EV3.Time";
        if (name == "PlayTone" && args.size() >= 2 && args.size() <= 3)
            return command("Speaker.Tone", {args.size() == 3 ? args[2] : QStringLiteral("50"), args[0], args[1]});
        if (name == "ScreenText" && args.size() == 3) return command("LCD.Write", args);
        reject(name);
    }

    void body(const QList<Statement> &rows, int depth, bool entry = false) {
        const auto before = code_.size();
        statements(rows, depth, entry);
        if (python_ && code_.size() == before) emitLine("pass", depth);
    }

    void statements(const QList<Statement> &rows, int depth, bool entry = false) {
        using Kind = Statement::Kind;
        for (qsizetype index = 0; index < rows.size(); ++index) {
            const auto &item = rows[index];
            switch (item.kind) {
            case Kind::Block:
                statements(item.body, depth, entry);
                break;
            case Kind::Declare:
                variables_.insert(item.name);
                types_[item.name] = item.type;
                emitLine(assignment(item.name, initial(item)), depth);
                break;
            case Kind::Assign: {
                if (item.type == "=" && item.expression.kind == Expression::Kind::Conditional) {
                    const auto &parts = item.expression.operands;
                    emitLine((python_ ? QStringLiteral("if ") : QStringLiteral("If ")) + expression(parts[0]) +
                             (python_ ? QStringLiteral(":") : QStringLiteral(" Then")), depth);
                    emitLine(assignment(item.name, expression(parts[1])), depth + 1);
                    emitLine(python_ ? "else:" : "Else", depth);
                    emitLine(assignment(item.name, expression(parts[2])), depth + 1);
                    if (!python_) emitLine("EndIf", depth);
                    break;
                }
                auto value = expression(item.expression);
                if (item.type != "=") {
                    const auto op = item.type.chopped(1);
                    if (op != "+" && op != "-" && op != "*" && op != "/") reject(op);
                    value = readVariable(unqualified(item.name)) + ' ' + op + ' ' + value;
                }
                emitLine(assignment(item.name, value), depth);
                break;
            }
            case Kind::Expression: {
                const auto &operation = item.expression;
                if (operation.kind == Expression::Kind::Call &&
                    (operation.text == "Visual::Set" || operation.text == "Visual::Change") &&
                    operation.operands.size() == 2) {
                    const auto target = operation.operands[0].text;
                    auto value = expression(operation.operands[1]);
                    if (operation.text == "Visual::Change") value = readVariable(unqualified(target)) + " + " + value;
                    emitLine(assignment(target, value), depth);
                } else if (!python_ && unqualified(operation.text) == "SetMotorSpeedPair" &&
                           operation.kind == Expression::Kind::Call && operation.operands.size() == 4) {
                    for (int motor : {0, 2})
                        emitLine(basicCall("SetMotorSpeed", {expression(operation.operands[motor]),
                                                            expression(operation.operands[motor + 1])}), depth);
                } else {
                    emitLine(expression(operation), depth);
                }
                break;
            }
            case Kind::If:
                emitLine((python_ ? QStringLiteral("if ") : QStringLiteral("If ")) + expression(item.expression) +
                         (python_ ? QStringLiteral(":") : QStringLiteral(" Then")), depth);
                body(item.body, depth + 1, entry);
                if (!item.otherwise.isEmpty()) {
                    emitLine(python_ ? "else:" : "Else", depth);
                    body(item.otherwise, depth + 1, entry);
                }
                if (!python_) emitLine("EndIf", depth);
                break;
            case Kind::While:
                emitLine((python_ ? QStringLiteral("while ") : QStringLiteral("While ")) + expression(item.expression) +
                         (python_ ? QStringLiteral(":") : QString()), depth);
                body(item.body, depth + 1, entry);
                if (!python_) emitLine("EndWhile", depth);
                break;
            case Kind::For: {
                if (item.type == "Visual::range") {
                    counted(item, depth, entry);
                    break;
                }
                if (hasContinue(item.body)) reject(QStringLiteral("continue внутри сгенерированного for"));
                statements(item.setup, depth);
                const auto condition = item.expression.kind == Expression::Kind::None
                    ? QStringLiteral("True") : expression(item.expression);
                emitLine((python_ ? QStringLiteral("while ") : QStringLiteral("While ")) + condition +
                         (python_ ? QStringLiteral(":") : QString()), depth);
                auto loop = item.body + item.update;
                body(loop, depth + 1, entry);
                if (!python_) emitLine("EndWhile", depth);
                break;
            }
            case Kind::Break:
                emitLine(python_ ? "break" : "Break", depth);
                break;
            case Kind::Continue:
                emitLine(python_ ? "continue" : "Continue", depth);
                break;
            case Kind::Return:
                if (entry) {
                    if (item.expression.kind != Expression::Kind::Number || item.expression.text != "0")
                        reject(QStringLiteral("return из main"));
                    if (!python_) emitLine("Program.End()", depth);
                    else if (depth > 0) emitLine("return", depth);
                    else if (index + 1 != rows.size()) reject(QStringLiteral("return из main"));
                    break;
                }
                if (item.expression.kind == Expression::Kind::None)
                    emitLine(python_ ? "return" : "Return", depth);
                else if (python_)
                    emitLine("return " + expression(item.expression), depth);
                else
                    reject(QStringLiteral("return со значением"));
                break;
            default:
                reject(QStringLiteral("структура программы C++"));
            }
        }
    }

    static bool hasContinue(const QList<Statement> &rows) {
        for (const auto &row : rows)
            if (row.kind == Statement::Kind::Continue || hasContinue(row.body) || hasContinue(row.otherwise))
                return true;
        return false;
    }

    void counted(const Statement &item, int depth, bool entry) {
        const auto id = QString::number(++loops_);
        const auto start = "rm_range_start_" + id, limit = "rm_range_limit_" + id;
        const auto step = "rm_range_step_" + id, index = "rm_range_index_" + id;
        const auto counter = variable(item.name);
        const auto &bounds = item.expression.operands;
        variables_.insert(item.name);
        types_[item.name] = "double";
        const auto asFloat = [&](const Expression &value) {
            const auto source = expression(value);
            return python_ ? "float(" + source + ')' : source;
        };
        emitLine(start + " = " + asFloat(bounds[0]), depth);
        emitLine(limit + " = " + asFloat(bounds[1]), depth);
        emitLine(step + " = " + asFloat(bounds[2]), depth);
        emitLine(index + " = 0", depth);
        emitLine(python_ ? "while True:" : "While True", depth);
        emitLine(counter + " = " + start + " + " + index + " * " + step, depth + 1);
        const QString orOp = python_ ? " or " : " Or ", andOp = python_ ? " and " : " And ";
        const auto condition = step + (python_ ? " == 0" : " = 0") + orOp +
            '(' + step + " > 0" + andOp + counter + " >= " + limit + ')' + orOp +
            '(' + step + " < 0" + andOp + counter + " <= " + limit + ')';
        emitLine((python_ ? QStringLiteral("if ") : QStringLiteral("If ")) + condition +
                 (python_ ? QStringLiteral(":") : QStringLiteral(" Then")), depth + 1);
        emitLine(python_ ? "break" : "Break", depth + 2);
        if (!python_) emitLine("EndIf", depth + 1);
        emitLine(index + " = " + index + " + 1", depth + 1);
        body(item.body, depth + 1, entry);
        if (!python_) emitLine("EndWhile", depth);
    }

    static bool earlyReturn(const QList<Statement> &rows) {
        for (qsizetype i = 0; i < rows.size(); ++i) {
            const auto &row = rows[i];
            if ((row.kind == Statement::Kind::Return && i + 1 != rows.size()) ||
                containsReturn(row.body) || containsReturn(row.otherwise)) return true;
        }
        return false;
    }

    static bool containsReturn(const QList<Statement> &rows) {
        for (const auto &row : rows)
            if (row.kind == Statement::Kind::Return || containsReturn(row.body) || containsReturn(row.otherwise))
                return true;
        return false;
    }

    const Program &program_;
    QJsonObject robot_;
    bool python_;
    QSet<QString> variables_, shared_;
    QHash<QString, QString> types_;
    int loops_ = 0;
    QString code_;
};
}

QString languageName(const QString &language) {
    if (language == "python") return QStringLiteral("Python");
    if (language == "basic") return QStringLiteral("BASIC");
    return QStringLiteral("C++");
}

QString generate(const QString &source, const QJsonObject &robot, const QString &language, QString *error) {
    if (language == "cpp") return source;
    if (language != "python" && language != "basic") return {};
    try {
        Program program;
        QString reason;
        if (!parseVisualSource(source, &program, &reason)) reject(reason);
        auto devices = robot;
        devices["controller"] = "EV3";
        // Aliases also occur in projects which inherit port names from the robot.
        static const QRegularExpression declaration(R"(\bconstexpr\s+(MotorPort|SensorPort)\s+(\w+)\s*=\s*([A-D]|S[1-4])\s*;)");
        auto aliases = declaration.globalMatch(source);
        while (aliases.hasNext()) {
            const auto row = aliases.next();
            const auto group = row.captured(1) == "MotorPort" ? "motorNames" : "sensorNames";
            auto ports = devices.value(group).toObject();
            ports[row.captured(3).right(1)] = row.captured(2);
            devices[group] = ports;
        }
        return Renderer(program, devices, language == "python").render();
    } catch (const Unsupported &issue) {
        if (error) *error = Localization::text("Не удалось сгенерировать %1 для этой программы. Конструкция: %2")
            .arg(languageName(language), issue.detail);
        return {};
    }
}
}
