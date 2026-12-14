#include "EV3BasicCompiler.h"

#include "EV3BasicVm.h"
#include "EV3VmSyntax.h"
#include "Localization.h"
#include "ProgramDevices.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QVector>

// Qt Widgets renames the Windows application entry point.
#ifdef main
#undef main
#endif

namespace studio::EV3BasicCompiler {
namespace {

struct Command {
    const char *name;
    const char *arguments;
    const char *description;
    const char *implementation;
    bool returnsValue;
    bool property = false;
};

const Command Commands[] = {
    {"Motor.Start", "ports, speed", "Запустить моторы с заданной скоростью", "start($1,$2)", false},
    {"Motor.StartPower", "ports, power", "Запустить моторы с заданной мощностью", "startPower($1,$2)", false},
    {"Motor.StartSync", "ports, speed1, speed2", "Задать скорости двух моторов", "startSync($1,$2,$3)", false},
    {"Motor.Stop", "ports, brake", "Остановить моторы", "stop($1,$2)", false},
    {"Motor.Move", "ports, speed, degrees, brake", "Повернуть моторы на угол и дождаться остановки", "move($1,$2,$3,$4)", false},
    {"Motor.GetCount", "port", "Прочитать энкодер мотора", "Value(GetMotorEncoder(oneMotor($1)))", true},
    {"Motor.ResetCount", "ports", "Обнулить энкодеры моторов", "resetCount($1)", false},
    {"Motor.IsBusy", "ports", "Проверить, движется ли мотор", "Value(busy($1))", true},
    {"Motor.Wait", "ports", "Подождать остановки моторов", "waitMotor($1)", false},
    {"Compass.ReadHeading", "port", "Прочитать курс компаса HiTechnic в градусах", "compassHeading($1,b_sensorType($1))", true},
    {"Sensor.SetMode", "port, mode", "Выбрать режим датчика", "setSensorMode($1,$2)", false},
    {"Sensor.ReadPercent", "port", "Прочитать показание датчика в процентах", "readSensor($1,b_sensorType($1),0,true)", true},
    {"Sensor.ReadRawValue", "port, index", "Прочитать исходное показание датчика", "readSensor($1,b_sensorType($1),$2,false)", true},
    {"Program.Delay", "milliseconds", "Подождать указанное время", "delay($1)", false},
    {"Program.End", "", "Завершить программу", "throw EndProgram{}", false},
    {"LCD.Clear", "", "Очистить экран EV3", "ClearScreen()", false},
    {"LCD.Text", "ink, x, y, font, text", "Вывести текст на экран EV3", "lcdText($1,$2,$3,$4,$5)", false},
    {"LCD.Update", "", "Обновить экран EV3", "refreshLCD()", false},
    {"Speaker.Tone", "volume, frequency, duration", "Проиграть тон", "tone($1,$2,$3)", false},
    {"Speaker.Wait", "", "Подождать завершения звука", "waitTone()", false},
    {"Math.Abs", "number", "Модуль числа", "Value(std::abs($1.number()))", true},
    {"Math.Min", "first, second", "Меньшее из двух чисел", "Value(std::min($1.number(),$2.number()))", true},
    {"Math.Max", "first, second", "Большее из двух чисел", "Value(std::max($1.number(),$2.number()))", true},
    {"Math.Floor", "number", "Округлить вниз", "Value(std::floor($1.number()))", true},
    {"Math.Ceiling", "number", "Округлить вверх", "Value(std::ceil($1.number()))", true},
    {"Math.Round", "number", "Округлить до ближайшего целого", "Value(::round($1.number()))", true},
    {"Math.Truncate", "number", "Отбросить дробную часть числа", "Value(::trunc($1.number()))", true},
    {"Math.Power", "base, exponent", "Возвести число в степень", "Value(std::pow($1.number(),$2.number()))", true},
    {"Math.SquareRoot", "number", "Вычислить квадратный корень", "Value(std::sqrt($1.number()))", true},
    {"Math.Sin", "radians", "Вычислить синус", "Value(std::sin($1.number()))", true},
    {"Math.Cos", "radians", "Вычислить косинус", "Value(std::cos($1.number()))", true},
    {"Math.Tan", "radians", "Вычислить тангенс", "Value(std::tan($1.number()))", true},
    {"Math.Remainder", "number, divisor", "Найти остаток от деления", "modulo($1,$2)", true},
    {"Text.Append", "first, second", "Соединить два текста", "Value($1.text()+$2.text())", true},
#include "EV3BasicCommands.inc"
};

const Command *lookup(const QString &name) {
    for (const auto &command : Commands)
        if (name.compare(QLatin1String(command.name), Qt::CaseInsensitive) == 0) return &command;
    return nullptr;
}

QString quote(const QString &value) {
    QString escaped;
    for (const auto byte : value.toUtf8()) {
        const auto character = static_cast<unsigned char>(byte);
        if (character < 32 || character >= 127) {
            escaped += QLatin1Char('\\') + QString::number(character, 8).rightJustified(3, '0');
        } else {
            if (character == '\\' || character == '"') escaped += QLatin1Char('\\');
            escaped += QLatin1Char(char(character));
        }
    }
    return '"' + escaped + '"';
}

struct Invalid {
    QString message;
    int line;
    int column;
};

enum class TokenKind { Name, Number, Text, Symbol, End };
struct Token {
    TokenKind kind;
    QString input;
    int column;
};
using Tokens = QVector<Token>;

QJsonObject basicRobot(const QString &source, const QJsonObject &robot) {
    const auto recorded = ProgramDevices::readBasicText(source);
    auto defaults = robot;
    if (!defaults.contains("controller")) defaults["controller"] = "EV3";
    auto result = ProgramDevices::apply(defaults, recorded);
    if (defaults.value("controller") == "EV3" && recorded.value("controller") == "EV3") {
        for (const auto *key : {"motorNames", "sensorNames"})
            if (recorded.contains(key)) result[key] = recorded.value(key);
    }
    return result;
}

QMap<QString, QString> aliasValues(const QJsonObject &robot) {
    QMap<QString, QString> values;
    auto sensors = robot.value("sensorNames").toObject();
    for (const auto &entry : robot.value("sensors").toArray()) {
        const auto sensor = entry.toObject();
        const auto port = QString::number(sensor.value("port").toInt());
        if (!sensors.contains(port)) sensors[port] = sensor.value("name");
    }
    for (const auto *group : {"motorNames", "sensorNames"}) {
        const auto ports = QLatin1String(group) == "sensorNames" ? sensors : robot.value(group).toObject();
        for (auto entry = ports.begin(); entry != ports.end(); ++entry)
            for (const auto &name : entry.value().toString().split(',', Qt::SkipEmptyParts))
                if (!name.trimmed().isEmpty()) values.insert(name.trimmed().toLower(), entry.key());
    }
    return values;
}

Tokens lex(const QString &line, int number) {
    static const QRegularExpression tokenPattern(QStringLiteral(
        R"basic("(?:""|[^"])*"|[a-zA-Z_][a-zA-Z_0-9]*(?:\.[a-zA-Z_][a-zA-Z_0-9]*)*|(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?|<=|>=|<>|[+\-*/^=<>()[\],:])basic"));
    Tokens tokens;
    if ((line.startsWith('#') || line.startsWith("//")) && ProgramDevices::basicRecord().match(line).hasMatch()) {
        tokens.append({TokenKind::End, {}, 1});
        return tokens;
    }
    qsizetype start = 0;
    while (start < line.size()) {
        if (line[start].isSpace()) {
            ++start;
            continue;
        }
        if (line[start] == '\'') break;
        const auto match = tokenPattern.match(line, start, QRegularExpression::NormalMatch,
                                              QRegularExpression::AnchorAtOffsetMatchOption);
        if (!match.hasMatch())
            throw Invalid{Localization::text("Не удалось распознать символ BASIC."), number, int(start) + 1};
        auto word = match.captured();
        const auto first = word.front();
        auto kind = TokenKind::Symbol;
        if (first == '"') {
            kind = TokenKind::Text;
            word = word.mid(1, word.size() - 2).replace("\"\"", "\"");
        } else if (first.isLetter() || first == '_') {
            kind = TokenKind::Name;
            if (tokens.isEmpty() && word.compare("Rem", Qt::CaseInsensitive) == 0) break;
        } else if (first.isDigit() || first == '.') {
            kind = TokenKind::Number;
        }
        tokens.append({kind, word, int(start) + 1});
        start = match.capturedEnd();
        if (tokens.size() > 512)
            throw Invalid{Localization::text("Слишком длинная строка BASIC."), number, int(start) + 1};
    }
    tokens.append({TokenKind::End, {}, int(start) + 1});
    return tokens;
}

enum class Block { If, Else, For, While, Sub };

using VmExpression = EV3VmSyntax::Expression;
using VmStatement = EV3VmSyntax::Statement;

struct BasicExpression {
    QString native;
    VmExpression syntax;
};

struct BasicBlock {
    // ElseIf is an If nested in the preceding branch's Else.
    QList<VmStatement> branches;
    bool otherwise = false;
};

class Translator {
public:
    Translator(const QString &source, const QJsonObject &robot) : robot_(robot), aliases_(aliasValues(robot)) {
        const auto lines = source.split('\n');
        for (int line = 0; line < lines.size(); ++line) {
            allTokens_.append(lex(lines[line], line + 1));
            const auto &tokens = allTokens_.last();
            if (tokens.size() < 3 || tokens.front().input.compare("Sub", Qt::CaseInsensitive) != 0)
                continue;
            const auto name = tokens[1].input.toLower();
            if (subroutines_.contains(name))
                throw Invalid{Localization::text("Подпрограмма %1 объявлена дважды.").arg(name), line + 1, tokens[1].column};
            subroutines_.insert(name);
        }
    }

    void parse(const QString &path, bool tryBytecode = false) {
        vmSupported_ = tryBytecode;
        for (line_ = 1; line_ <= allTokens_.size(); ++line_) {
            tokens_ = &allTokens_[line_ - 1];
            cursor_ = 0;
            if (current().kind == TokenKind::End) continue;
            const auto code = statement();
            if (current().kind != TokenKind::End) unexpected();
            if (!code.isEmpty()) *output_ += "#line " + QString::number(line_) + ' ' + quote(path) + '\n' + code + '\n';
        }
        if (!blocks_.isEmpty())
            throw Invalid{Localization::text("Блок BASIC не закрыт."), blocks_.last().second, 1};
    }

    QByteArray bytecode() const {
        return vmSupported_ ? compileVm(syntax_, aliases_, ProgramDevices::extract(robot_))
                            : QByteArray{};
    }

    QString nativeSource() const {
        QString result = QStringLiteral(
            "#include \"ev3basic.h\"\nusing namespace rm_basic;\n"
            "static std::map<std::string,Value> b_variables{\n");
        for (auto alias = aliases_.begin(); alias != aliases_.end(); ++alias) {
            bool sensor = false;
            const auto port = alias.value().toInt(&sensor);
            const auto value = sensor ? QString::number(port) : quote(alias.value());
            result += "{" + quote(alias.key()) + ", Value(" + value + ")},\n";
        }
        result += "};\n";
        const QPair<const char *, const char *> errors[] = {
            {"InvalidRange", "Укажи конечные границы и ненулевой шаг цикла For."},
            {"SmallStep", "Шаг цикла For слишком мал для текущего значения счётчика."},
            {"MotorPort", "Укажи порт мотора EV3 от A до D."},
            {"MissingMotor", "Укажи хотя бы один порт мотора EV3."},
            {"SingleMotor", "Укажи один порт мотора EV3."},
            {"PairOfMotors", "Укажи два разных порта моторов EV3."},
            {"SensorPort", "Укажи номер порта датчика EV3 от 1 до 4."},
            {"SensorMode", "Некорректный режим датчика EV3."},
            {"SensorIndex", "Некорректный индекс показания датчика EV3."},
            {"SensorConfiguration", "Выбери поддерживаемый датчик EV3 и его режим."},
            {"SensorUnknown", "Выбери датчик EV3 с известным типом."},
            {"VectorSize", "Недопустимый размер вектора или матрицы."},
            {"InvalidCharacter", "Некорректный символ или код Unicode."},
            {"InvalidLED", "Некорректный цвет или режим индикатора."},
            {"FileHandle", "Файл с этим номером не открыт."},
            {"FileWrite", "Не удалось записать данные в файл."},
            {"FileRead", "Не удалось прочитать файл изображения."},
            {"InvalidNote", "Укажи ноту от C4 до B7."},
            {"MailboxId", "Почтовый ящик с этим номером не создан."},
            {"TextStyle", "Укажи цвет 0 или 1 и шрифт от 0 до 3."},
            {"DivisionByZero", "Деление на ноль в программе BASIC."},
        };
        result += "const char *rm_basic::errorText(Error code) { switch (code) {\n";
        for (const auto &error : errors)
            result += "case Error::" + QString::fromLatin1(error.first) + ": return " +
                      quote(Localization::text(error.second)) + ";\n";
        result += "} return \"BASIC\"; }\n";
        QJsonObject sensors;
        for (const auto &item : robot_.value("sensors").toArray()) {
            const auto sensor = item.toObject();
            sensors.insert(QString::number(sensor.value("port").toVariant().toInt()), sensor.value("type"));
        }
        result += "static Value b_sensorType(const Value &port) {\n    switch (port.integer()) {\n";
        for (int port = 1; port <= 4; ++port) {
            const auto type = sensors.value(QString::number(port)).toString();
            if (!type.isEmpty()) result += "    case " + QString::number(port) + ": return " + quote(type) + ";\n";
        }
        result += "    default: return \"\";\n    }\n}\n";
        for (const auto &name : subroutines_) result += "static void b_sub_" + name + "();\n";
        result += subCode_ + "\nint main() { try {\n" + mainCode_ +
                  "\n} catch (const EndProgram &) {} return 0;\n}\n";
        return result;
    }

private:
    VmStatement node(VmStatement::Kind kind, const VmExpression &expression = {}, const QString &name = {}) const {
        VmStatement statement;
        statement.kind = kind;
        statement.line = line_;
        statement.name = name;
        statement.expression = expression;
        return statement;
    }

    void addNode(const VmStatement &statement) {
        if (!vmSupported_) return;
        if (vmBlocks_.isEmpty()) {
            syntax_.main.append(statement);
        } else {
            auto &block = vmBlocks_.last();
            auto &branch = block.branches.last();
            (block.otherwise ? branch.otherwise : branch.body).append(statement);
        }
    }

    void openNode(const VmStatement &statement) {
        if (vmSupported_) vmBlocks_.append({{statement}, false});
    }

    VmStatement closeNode() {
        if (!vmSupported_) return {};
        auto branches = vmBlocks_.takeLast().branches;
        while (branches.size() > 1) {
            const auto branch = branches.takeLast();
            branches.last().otherwise.append(branch);
        }
        return branches.takeFirst();
    }

    VmExpression expressionNode(VmExpression::Kind kind, const QString &text,
                                const QList<VmExpression> &operands = {}) const {
        return {kind, text, operands, line_};
    }

    const Token &current() const { return tokens_->at(cursor_); }
    bool at(const QString &word) const {
        return current().kind != TokenKind::Text &&
               current().input.compare(word, Qt::CaseInsensitive) == 0;
    }
    bool accept(const QString &word) {
        if (!at(word)) return false;
        ++cursor_;
        return true;
    }
    [[noreturn]] void error(const QString &message) const { throw Invalid{message, line_, current().column}; }
    [[noreturn]] void unexpected() const {
        error(Localization::text("Неожиданный элемент BASIC: %1.").arg(
            current().kind == TokenKind::End ? Localization::text("конец строки") : current().input));
    }
    void require(const QString &word) {
        if (!accept(word)) error(Localization::text("Ожидалось %1.").arg(word));
    }
    QString name() {
        if (current().kind != TokenKind::Name || current().input.contains('.')) unexpected();
        return tokens_->at(cursor_++).input.toLower();
    }
    bool top(Block kind) const { return !blocks_.isEmpty() && blocks_.last().first == kind; }
    void push(Block kind) {
        blocks_.append({kind, line_});
        if (blocks_.size() > 64) vmSupported_ = false;
    }
    QString close(Block kind) {
        if (!top(kind)) error(Localization::text("Закрытие блока BASIC без соответствующего начала."));
        blocks_.removeLast();
        return QStringLiteral("}");
    }

    QString statement() {
        // Compass is built into the native runtime. Never expand a user file path.
        if (at("Include") && tokens_->at(cursor_ + 1).kind == TokenKind::Text) {
            ++cursor_;
            if (current().input.compare("Compass", Qt::CaseInsensitive) != 0)
                error(Localization::text("В BASIC доступна встроенная библиотека Compass. Используй Include \"Compass\"."));
            ++cursor_;
            return {};
        }
        if (accept("If")) {
            const auto condition = expression();
            require("Then");
            push(Block::If);
            openNode(node(VmStatement::Kind::If, condition.syntax));
            return "if (" + condition.native + ".truth()) {";
        }
        if (accept("ElseIf")) {
            if (!top(Block::If)) unexpected();
            const auto condition = expression();
            require("Then");
            if (vmSupported_) vmBlocks_.last().branches.append(node(VmStatement::Kind::If, condition.syntax));
            return "} else if (" + condition.native + ".truth()) {";
        }
        if (accept("Else")) {
            if (!top(Block::If)) unexpected();
            blocks_.last().first = Block::Else;
            if (vmSupported_) vmBlocks_.last().otherwise = true;
            return "} else {";
        }
        if (accept("EndIf")) {
            const auto code = close(top(Block::Else) ? Block::Else : Block::If);
            addNode(closeNode());
            return code;
        }
        if (accept("While")) {
            const auto condition = expression();
            push(Block::While);
            openNode(node(VmStatement::Kind::While, condition.syntax));
            return "while (" + condition.native + ".truth()) {";
        }
        if (accept("EndWhile")) {
            const auto code = close(Block::While);
            addNode(closeNode());
            return code;
        }
        if (accept("For")) {
            const auto variable = name();
            require("=");
            const auto first = expression();
            require("To");
            const auto end = expression();
            const auto step = accept("Step") ? expression()
                : BasicExpression{QStringLiteral("Value(1)"), expressionNode(VmExpression::Kind::Number, "1")};
            push(Block::For);
            openNode(node(VmStatement::Kind::For,
                          expressionNode(VmExpression::Kind::Call, {}, {first.syntax, end.syntax, step.syntax}),
                          variable));
            return "for (Range b_range{" + first.native + ',' + end.native + ',' + step.native
                + "}; b_range.next(" + scalar(variable) + ");) {";
        }
        if (accept("EndFor")) {
            const auto code = close(Block::For);
            addNode(closeNode());
            return code;
        }
        if (accept("Sub")) {
            if (!blocks_.isEmpty()) unexpected();
            const auto sub = name();
            if (accept("(")) require(")");
            push(Block::Sub);
            openNode(node(VmStatement::Kind::Block, {}, sub));
            output_ = &subCode_;
            return "static void b_sub_" + sub + "() {";
        }
        if (accept("EndSub")) {
            subCode_ += close(Block::Sub) + '\n';
            const auto sub = closeNode();
            if (vmSupported_) syntax_.functions.insert(sub.name, {QStringLiteral("void"), {}, sub.body});
            output_ = &mainCode_;
            return {};
        }
        if (accept("Return")) {
            if (output_ != &subCode_) unexpected();
            addNode(node(VmStatement::Kind::Return));
            return "return;";
        }
        if (accept("Break") || accept("Continue")) {
            const auto keyword = tokens_->at(cursor_ - 1).input.toLower();
            bool inLoop = false;
            for (const auto &block : blocks_) inLoop |= block.first == Block::For || block.first == Block::While;
            if (!inLoop) error(Localization::text("Эта команда BASIC доступна только внутри цикла."));
            addNode(node(keyword == "break" ? VmStatement::Kind::Break : VmStatement::Kind::Continue));
            return keyword + ';';
        }
        if (accept("folder")) {
            if (current().kind != TokenKind::Text || current().input.compare("prjs", Qt::CaseInsensitive) != 0)
                error(Localization::text("Для BASIC выбери внутреннюю память EV3: folder \"prjs\"."));
            ++cursor_;
            if (current().kind != TokenKind::Text) unexpected();
            ++cursor_;
            return {}; // The existing RoboMost uploader owns the project folder.
        }
        accept("Let");
        if (current().kind != TokenKind::Name) unexpected();
        const auto identifier = current().input;
        ++cursor_;
        if (at("(")) {
            const auto command = call(identifier, false);
            addNode(node(VmStatement::Kind::Expression, command.syntax));
            return command.native + ';';
        }
        if (identifier.contains('.')) unexpected();
        const auto variable = reference(identifier.toLower(), true);
        require("=");
        const auto value = expression();
        if (variable.syntax.kind == VmExpression::Kind::Name) {
            addNode(node(VmStatement::Kind::Assign, value.syntax, variable.syntax.text));
        } else {
            auto args = variable.syntax.operands;
            args.append(value.syntax);
            addNode(node(VmStatement::Kind::Expression, expressionNode(VmExpression::Kind::Call, "[]=", args)));
        }
        return variable.native + " = " + value.native + ';';
    }

    QString scalar(const QString &identifier) const { return "b_variables[" + quote(identifier) + ']'; }

    BasicExpression reference(const QString &identifier, bool write = false) {
        BasicExpression result{scalar(identifier), expressionNode(VmExpression::Kind::Name, identifier)};
        while (accept("[")) {
            const auto index = expression();
            require("]");
            result.native += (write ? ".at(" : ".element(") + index.native + ')';
            if (result.syntax.kind == VmExpression::Kind::Name)
                result.syntax = expressionNode(VmExpression::Kind::Call, "[]", {result.syntax});
            result.syntax.operands.append(index.syntax);
        }
        return result;
    }

    BasicExpression call(const QString &identifier, bool valueRequired) {
        require("(");
        QStringList arguments;
        QList<VmExpression> operands;
        if (!at(")")) {
            do {
                const auto argument = expression();
                arguments.append(argument.native);
                operands.append(argument.syntax);
            } while (accept(","));
        }
        require(")");
        const auto syntax = expressionNode(VmExpression::Kind::Call, identifier.toLower(), operands);
        if (subroutines_.contains(identifier.toLower()) && !valueRequired && arguments.isEmpty())
            return {"b_sub_" + identifier.toLower() + "()", syntax};
        const auto command = lookup(identifier);
        if (!command || command->property || (valueRequired && !command->returnsValue))
            error(Localization::text("Команда BASIC %1 здесь не поддерживается.").arg(identifier));
        if (identifier.compare("Compass.ReadHeading", Qt::CaseInsensitive) == 0) vmSupported_ = false;
        const auto parameters = QLatin1String(command->arguments);
        if (arguments.size() != (parameters.isEmpty() ? 0 : parameters.count(',') + 1))
            error(Localization::text("Неверное число параметров у команды %1.").arg(identifier));
        QString code = QString::fromLatin1(command->implementation);
        // Bind left to right, exactly once, including arguments also used to select a device.
        if (arguments.isEmpty()) return {code, syntax};
        QString assignments;
        for (int i = 0; i < arguments.size(); ++i) {
            const auto local = "b_arg_" + QString::number(i + 1);
            assignments += "const Value " + local + " = " + arguments[i] + ';';
            code.replace('$' + QString::number(i + 1), local);
        }
        return {"[&]() {" + assignments + (command->returnsValue ? "return " : "") + code + ";}()", syntax};
    }

    static int precedence(const QString &op) {
        if (op == "or") return 1;
        if (op == "and") return 2;
        if (QStringList{"=", "<>", "<", ">", "<=", ">="}.contains(op)) return 3;
        if (op == "+" || op == "-") return 4;
        if (op == "*" || op == "/" || op == "mod") return 5;
        if (op == "^") return 6;
        return 0;
    }
    BasicExpression expression(int minimum = 1) {
        if (++depth_ > 64) error(Localization::text("Слишком сложное выражение BASIC."));
        auto left = term();
        while (current().kind == TokenKind::Symbol || current().kind == TokenKind::Name) {
            auto op = current().input.toLower();
            const auto priority = precedence(op);
            if (priority < minimum) break;
            ++cursor_;
            const auto right = expression(priority + (op == "^" ? 0 : 1));
            left.syntax = expressionNode(VmExpression::Kind::Binary, op, {left.syntax, right.syntax});
            if (op == "+") left.native = "add(" + left.native + ',' + right.native + ')';
            else if (op == "/") left.native = "divide(" + left.native + ',' + right.native + ')';
            else if (op == "mod") left.native = "modulo(" + left.native + ',' + right.native + ')';
            else if (op == "^") left.native = "Value(std::pow(" + left.native + ".number()," + right.native + ".number()))";
            else if (op == "-" || op == "*") left.native = "Value(" + left.native + ".number()" + op + right.native + ".number())";
            else if (op == "or" || op == "and")
                left.native = "Value(" + left.native + ".truth()" + (op == "and" ? "&&" : "||") + right.native + ".truth())";
            else {
                if (op == "=") op = "==";
                if (op == "<>") op = "!=";
                left.native = "Value(compare(" + left.native + ',' + right.native + ')' + op + "0)";
            }
        }
        --depth_;
        return left;
    }
    BasicExpression term() {
        if (accept("-") || accept("+") || accept("Not")) {
            const auto op = tokens_->at(cursor_ - 1).input.toLower();
            const bool logical = op == "not";
            const auto value = expression(logical ? 3 : 6);
            return {"Value(" + (logical ? QStringLiteral("!") : op) + value.native
                         + (logical ? ".truth())" : ".number())"),
                    expressionNode(VmExpression::Kind::Unary, op, {value.syntax})};
        }
        if (accept("(")) {
            auto nested = expression();
            require(")");
            return nested;
        }
        const auto token = current();
        if (token.kind == TokenKind::Text) {
            ++cursor_;
            return {"Value(" + quote(token.input) + ")", expressionNode(VmExpression::Kind::String, token.input)};
        }
        if (token.kind == TokenKind::Number) {
            bool valid = false;
            const auto number = token.input.toDouble(&valid);
            if (!valid) unexpected();
            ++cursor_;
            return {"Value(double(" + QString::number(number, 'g', 17) + "))",
                    expressionNode(VmExpression::Kind::Number, token.input)};
        }
        if (token.kind != TokenKind::Name) unexpected();
        ++cursor_;
        const auto identifier = token.input.toLower();
        if (at("(")) return call(token.input, true);
        if (identifier == "true" || identifier == "false")
            return {"Value(" + identifier + ")", expressionNode(VmExpression::Kind::Boolean, identifier)};
        if (const auto *command = lookup(token.input); command && command->property)
            return {QString::fromLatin1(command->implementation), expressionNode(VmExpression::Kind::Call, identifier)};
        if (identifier.contains('.')) error(Localization::text("Команда BASIC %1 здесь не поддерживается.").arg(token.input));
        return reference(identifier);
    }

    const QJsonObject robot_;
    const QMap<QString, QString> aliases_;
    QVector<Tokens> allTokens_;
    const Tokens *tokens_ = nullptr;
    QVector<QPair<Block, int>> blocks_;
    QSet<QString> subroutines_;
    QString mainCode_, subCode_;
    QString *output_ = &mainCode_;
    int cursor_ = 0;
    int line_ = 0;
    int depth_ = 0;
    bool vmSupported_ = false;
    QList<BasicBlock> vmBlocks_;
    EV3VmSyntax::Program syntax_;
};
} // namespace

QString starter() {
    return QStringLiteral("Motor.Start(\"B\", 40)\nProgram.Delay(1000)\nMotor.Stop(\"B\", \"True\")\n");
}

QString validatePortNames(const QJsonObject &names) {
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z_][A-Za-z_0-9]*$"));
    static const QSet<QString> keywords{
        "and", "break", "continue", "else", "elseif", "endfor", "endif", "endsub", "endwhile",
        "false", "folder", "for", "if", "let", "mod", "not", "or", "rem", "return", "step", "sub",
        "then", "to", "true", "while"
    };
    QSet<QString> used;
    for (const auto *group : {"motorNames", "sensorNames"}) {
        for (const auto &aliases : names.value(group).toObject()) {
            for (const auto &alias : aliases.toString().split(',', Qt::SkipEmptyParts)) {
                const auto name = alias.trimmed();
                if (name.isEmpty()) continue;
                const auto key = name.toLower();
                if (!identifier.match(name).hasMatch() || keywords.contains(key))
                    return Localization::text("Имя порта BASIC «%1» недопустимо.").arg(name);
                if (used.contains(key))
                    return Localization::text("Имя порта BASIC «%1» уже используется.").arg(name);
                used.insert(key);
            }
        }
    }
    return {};
}

QJsonArray catalog() {
    static const QHash<QString, QString> groups{
        {"Motor", "Моторы"}, {"Sensor", "Датчики"}, {"Compass", "Датчики"}, {"Program", "Программа"},
        {"Buttons", "Кнопки EV3"}, {"EV3", "Контроллер"}, {"LCD", "Экран"},
        {"Speaker", "Звук"}, {"EV3File", "Файлы"}, {"Mailbox", "Bluetooth"},
        {"Assert", "Проверки"}, {"Math", "Математика"}, {"Byte", "Битовые операции"},
        {"Text", "Текст"}, {"Vector", "Векторы и матрицы"},
    };
    static const QSet<QString> basics{
        "Motor.Start", "Motor.StartPower", "Motor.StartSync", "Motor.Stop", "Motor.Move", "Motor.GetCount",
        "Motor.ResetCount", "Motor.GetSpeed", "Sensor.SetMode", "Sensor.ReadPercent", "Sensor.ReadRawValue",
        "Program.Delay", "Program.End", "Buttons.Current", "Buttons.Wait", "EV3.SetLEDColor", "EV3.Time",
        "LCD.Clear", "LCD.Text", "LCD.Update", "Speaker.Tone", "Speaker.Stop", "Math.Abs", "Text.Append"
    };
    const auto segment = [](const QString &parameter, const QString &name) -> QString {
        if (parameter == "ports" && (name.endsWith("Sync") || name.endsWith("Steer"))) return R"basic("BC")basic";
        if (parameter == "ports" || (parameter == "port" && name.startsWith("Motor."))) return R"basic("B")basic";
        if (parameter == "brake") return R"basic("True")basic";
        if (parameter == "text" || parameter == "subText" || parameter == "message") return R"basic("EV3")basic";
        if (parameter == "filename") return R"basic("data.txt")basic";
        if (parameter == "brickName") return R"basic("EV3 2")basic";
        if (parameter == "boxName") return R"basic("data")basic";
        if (parameter == "character") return R"basic("A")basic";
        if (parameter == "note") return R"basic("A4")basic";
        if (parameter == "effect") return R"basic("NORMAL")basic";
        if (parameter == "color" && name.startsWith("EV3.")) return R"basic("GREEN")basic";
        if (parameter == "milliseconds" || parameter == "duration") return "1000";
        if (parameter == "speed" || parameter == "power" || parameter == "speed1" || parameter == "speed2") return "40";
        if (parameter == "degrees" || parameter == "degrees2") return "360";
        if (parameter == "width" || parameter == "height" || parameter == "radius") return "20";
        if (parameter == "volume") return "50";
        if (parameter == "frequency") return "440";
        if (parameter == "port" || parameter == "ink" || parameter == "color" || parameter == "divisor" ||
            parameter == "size" || parameter == "start" || parameter == "values") return "1";
        return "0";
    };
    QJsonArray commands;
    for (const auto &command : Commands) {
        const auto name = QString::fromLatin1(command.name);
        const auto parameters = QString::fromLatin1(command.arguments);
        QStringList initial;
        QJsonArray arguments;
        for (const auto &parameter : parameters.split(", ", Qt::SkipEmptyParts)) {
            arguments.append(QJsonObject{{"name", parameter}});
            initial.append(segment(parameter, name));
        }
        const auto call = command.property ? name : name + '(' + initial.join(", ") + ')';
        const auto signature = command.property ? name : name + '(' + parameters + ')';
        const auto group = name.section('.', 0, 0);
        commands.append(QJsonObject{
            {"id", name}, {"name", name}, {"category", groups.value(group, group)}, {"basic", basics.contains(name)},
            {"signature", signature}, {"snippet", command.returnsValue ? "value = " + call : call},
            {"parameters", arguments}, {"description", Localization::text(command.description)},
        });
    }
    const QPair<const char *, const char *> structures[] = {
        {"If", "If ${1:1 = 1} Then\n\t' ...\nEndIf"},
        {"IfElse", "If ${1:1 = 1} Then\n\t' ...\nElse\n\t' ...\nEndIf"},
        {"While", "While ${1:1 = 0}\n\t' ...\nEndWhile"},
        {"For", "For i = 1 To ${1:10}\n\t' ...\nEndFor"},
        {"Sub", "Sub Example\n    Program.Delay(100)\nEndSub\nExample()"},
    };
    for (const auto &structure : structures) {
        const auto keyword = QString::fromLatin1(structure.first);
        commands.append(QJsonObject{{"id", "basic." + keyword}, {"name", keyword},
            {"category", keyword == "Sub" ? QStringLiteral("Циклы, условия и функции") : QStringLiteral("Циклы и условия")},
            {"basic", true}, {"controlTemplate", keyword != "Sub"},
            {"signature", keyword == "IfElse" ? QStringLiteral("If … Then / Else") : keyword}, {"snippet", QString::fromLatin1(structure.second)}});
    }
    return commands;
}

QString translate(const QString &source, const QString &path, const QJsonObject &robot, QString *error) {
    try {
        Translator translator(source, basicRobot(source, robot));
        translator.parse(QDir::fromNativeSeparators(path));
        return translator.nativeSource();
    } catch (const Invalid &invalid) {
        if (error)
            *error = QStringLiteral("%1:%2:%3: %4").arg(path).arg(invalid.line).arg(invalid.column).arg(invalid.message);
        return {};
    }
}

QString prepareSource(const QString &source, const QString &buildDirectory, const QJsonObject &robot, QString *error) {
    return prepareBrick(source, buildDirectory, robot, false, error).nativePath;
}

BrickProgram prepareBrick(const QString &source, const QString &buildDirectory, const QJsonObject &robot,
                          bool tryBytecode, QString *error) {
    QFile input(source);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error) *error = input.errorString();
        return {};
    }
    if (input.size() > 1024 * 1024) {
        if (error) *error = Localization::text("Файл BASIC превышает 1 МБ.");
        return {};
    }
    auto text = QString::fromUtf8(input.readAll());
    if (text.startsWith(QChar(0xfeff))) text.remove(0, 1);
    const auto sourcePath = QFileInfo(source).absoluteFilePath();
    const auto config = basicRobot(text, robot);
    const auto devices = ProgramDevices::extract(config);
    try {
        Translator translator(text, config);
        translator.parse(QDir::fromNativeSeparators(sourcePath), tryBytecode);
        const auto bytecode = translator.bytecode();
        if (!bytecode.isEmpty()) return {bytecode, {}, devices};

        const auto directory = QDir(buildDirectory).filePath("basic");
        QDir().mkpath(directory);
        const auto path = QDir(directory).filePath("program.cpp");
        const auto bytes = translator.nativeSource().toUtf8();
        QFile existing(path);
        if (existing.open(QIODevice::ReadOnly) && existing.readAll() == bytes) return {{}, path, devices};
        existing.close();
        QSaveFile output(path);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
            if (error) *error = output.errorString();
            return {};
        }
        return {{}, path, devices};
    } catch (const Invalid &invalid) {
        if (error)
            *error = QStringLiteral("%1:%2:%3: %4").arg(sourcePath).arg(invalid.line).arg(invalid.column).arg(invalid.message);
        return {};
    }
}
}
