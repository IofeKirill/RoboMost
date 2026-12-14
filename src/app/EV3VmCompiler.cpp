#include "EV3VmCompiler.h"
#include "EV3VmSyntax.h"

#include <QCoreApplication>
#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <optional>
#include <utility>

namespace EV3VmCompiler {
namespace {

using EV3VmSyntax::Expression;
using EV3VmSyntax::Statement;

constexpr int MaxLocals = 32768;
constexpr int MaxBytecode = 256 * 1024;

// Stock LEGO EV3 VM opcodes and parameter encodings. Arithmetic and conversion
// variants are consecutive in operand order (DATA8, DATA16, DATA32, DATAF).
enum Opcode : quint8 {
    ObjectEnd = 0x0a, Add = 0x10, Subtract = 0x14, Multiply = 0x18,
    Divide = 0x1c, BitOr = 0x20, BitAnd = 0x24, BitXor = 0x28, Move = 0x30,
    Jump = 0x40, JumpFalse = 0x41, JumpTrue = 0x42, JumpNan = 0x43,
    Less = 0x44, Greater = 0x48, Equal = 0x4c, NotEqual = 0x50,
    LessEqual = 0x54, GreaterEqual = 0x58,
    JumpLessInt = 0x66, JumpLessFloat = 0x67, JumpEqualByte = 0x6c, JumpEqualInt = 0x6e, JumpEqualFloat = 0x6f,
    JumpNotEqualByte = 0x70, JumpNotEqualInt = 0x72, JumpGreaterEqualFloat = 0x7b,
    Info = 0x7c, Strings = 0x7d, UiRead = 0x81, UiWrite = 0x82, UiButton = 0x83, UiDraw = 0x84,
    TimerWait = 0x85, TimerReady = 0x86, TimerRead = 0x87, Math = 0x8d, Random = 0x8e,
    Sound = 0x94, SoundTest = 0x95, SoundReady = 0x96, InputDevice = 0x99, OutputStop = 0xa3, OutputPower = 0xa4,
    OutputSpeed = 0xa5, OutputStart = 0xa6, OutputPolarity = 0xa7,
    OutputRead = 0xa8, OutputTest = 0xa9, OutputReady = 0xaa, OutputStepSpeed = 0xae,
    OutputStepSync = 0xb0, OutputClearCount = 0xb2, OutputGetCount = 0xb3,
    Array = 0xc1, ArrayWrite = 0xc2, ArrayRead = 0xc3, ArrayAppend = 0xc4
};

enum class Type {
    Void, Bool, Byte, Short, Int, Float, MotorPort, SensorPort, Led, Button, ColorMode, String
};

struct Value {
    Type type = Type::Void;
    QByteArray operand;
    std::optional<qint32> integer;
    std::optional<float> real;
    std::optional<QString> string;
    int stringBytes = 0;
};

struct Symbol {
    Value value;
    bool constant = false;
};

struct Unsupported {
    QString reason;
    int line = 0;
};

QString vmText(const char *source) {
    return QCoreApplication::translate("EV3VmCompiler", source);
}

[[noreturn]] void unsupported(const QString &reason) {
    throw Unsupported{reason};
}

template <typename T>
void littleEndian(QByteArray &bytes, T value) {
    char data[sizeof(T)];
    qToLittleEndian(value, data);
    bytes.append(data, sizeof(data));
}

QByteArray constant(qint32 value) {
    QByteArray bytes;
    if (value >= -32 && value <= 31) {
        bytes.append(char(value & 0x3f));
    } else if (value >= -128 && value <= 127) {
        bytes.append(char(0x81));
        bytes.append(char(value));
    } else if (value >= -32768 && value <= 32767) {
        bytes.append(char(0x82));
        littleEndian(bytes, qint16(value));
    } else {
        bytes.append(char(0x83));
        littleEndian(bytes, value);
    }
    return bytes;
}

Value integer(qint32 value, Type type = Type::Int) {
    return {type, constant(value), value, {}, {}};
}

Value real(float value) {
    quint32 bits;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    QByteArray bytes(1, char(0x83));
    littleEndian(bytes, bits);
    return {Type::Float, bytes, {}, value, {}};
}

Value stringValue(const QString &text) {
    return {Type::String, {}, {}, {}, text};
}

bool numeric(Type type) {
    return type == Type::Bool || type == Type::Byte || type == Type::Int || type == Type::Float || type == Type::Short;
}

int vmType(Type type) {
    switch (type) {
    case Type::Bool:
    case Type::Byte:
    case Type::MotorPort:
    case Type::SensorPort:
    case Type::Led:
    case Type::Button:
    case Type::ColorMode:
        return 0;
    case Type::Short: return 1;
    case Type::Int: return 2;
    case Type::Float: return 3;
    default: unsupported(vmText("тип значения"));
    }
}

Type valueType(const QString &type) {
    static const QHash<QString, Type> types{
        {QStringLiteral("bool"), Type::Bool},
        {QStringLiteral("int"), Type::Int},
        {QStringLiteral("signed"), Type::Int},
        {QStringLiteral("signed int"), Type::Int},
        {QStringLiteral("int32_t"), Type::Int},
        {QStringLiteral("std::int32_t"), Type::Int},
        {QStringLiteral("float"), Type::Float},
        {QStringLiteral("double"), Type::Float},
        {QStringLiteral("MotorPort"), Type::MotorPort},
        {QStringLiteral("SensorPort"), Type::SensorPort},
        {QStringLiteral("LEDColor"), Type::Led},
        {QStringLiteral("BrickButton"), Type::Button},
        {QStringLiteral("ColorSensorMode"), Type::ColorMode}
    };
    return types.value(type, Type::Void);
}

QByteArray local(int offset) {
    QByteArray bytes;
    if (offset <= 31) {
        bytes.append(char(0x40 | offset));
    } else if (offset <= 255) {
        bytes.append(char(0xc1));
        bytes.append(char(offset));
    } else {
        bytes.append(char(0xc2));
        littleEndian(bytes, quint16(offset));
    }
    return bytes;
}

QString unqualifiedGlobal(QString name) {
    if (name.startsWith(QStringLiteral("::")))
        name.remove(0, 2);
    return name;
}

class Emitter {
public:
    enum class Language { Cpp, Python, Basic };
    explicit Emitter(const QJsonObject &configuration, Language language = Language::Cpp);
    QByteArray generate(const EV3VmSyntax::Program &program);

private:
    struct Fixup { int at, label; };
    struct Loop { int breakLabel, continueLabel; };
    struct ReturnTarget { int label; Value destination; };
    struct SensorMode { QString name; int index, format, count; };
    struct SensorType { int id; QList<SensorMode> modes; };
    struct Sensor {
        QString type;
        QString mode;
        QJsonObject settings;
        Value currentMode;
        Value detectedType;
        Value gyroOrigin;
        Value gyroInitialized;
    };

    void op(int opcode, std::initializer_list<QByteArray> operands = {}) {
        code_.append(char(opcode));
        for (const auto &operand : operands)
            code_.append(operand);
        if (code_.size() > MaxBytecode)
            unsupported(vmText("слишком большая программа EV3"));
    }

    int label() { labels_.append(-1); return int(labels_.size()) - 1; }
    void place(int marker) { labels_[marker] = int(code_.size()); }
    void branch(int opcode, int marker, std::initializer_list<QByteArray> operands = {}) {
        op(opcode, operands);
        code_.append(char(0x83));
        fixups_.append({int(code_.size()), marker});
        littleEndian(code_, qint32(0));
    }
    void jump(int marker) { branch(Jump, marker); }
    Value reserve(Type type);
    Value convert(Value input, Type target);
    Value cast(const QString &name, Value input);
    void write(Value from, const Value &to);
    Value math(int command, Value input);
    Value binary(const QString &name, Value a, Value b);
    Value pythonDivision(const QString &name, Value left, Value right);
    Value comparisonChain(const Expression &input);
    Value pythonInt(Value value);
    Value subroutine(const EV3VmSyntax::Function &function, const QList<Value> &arguments);
    Value compare(int opcode, Value a, Value b);
    Value clamp(Value value, float lower, float upper);
    Value conditional(const Expression &expression);
    Value expression(const Expression &input);
    Value resolve(const QString &name);
    Value call(const QString &inputName, const QList<Expression> &operands);
    void statement(const Statement &input, bool global = false);
    void statements(const QList<Statement> &list, bool scope = true);
    Symbol &assignmentTarget(const QString &name);
    void declare(const Statement &input, bool global);
    void loop(const Statement &input);
    void wait(Value milliseconds);
    void stopMotors(int mask, Value brake);
    void driveMotors(int mask, bool regulated, Value speed, bool start = true);
    int motorPort(const Value &value) const;
    int motorMask(const QList<Value> &arguments, int count) const;
    bool hasMotor(int port) const;
    Value speedByte(Value speed);
    Value motorCommand(const QString &name, const QList<Value> &arguments);
    Value basicCommand(const QString &name, const QList<Value> &arguments);
    Value basicMotor(const QString &name, const QList<Value> &arguments);
    Value basicSync(const QList<Value> &arguments);
    Value basicSensor(const QString &name, const QList<Value> &arguments);
    Value detectBasicSensor(int port);
    Value basicLcd(const QString &name, const QList<Value> &arguments);
    Value basicString(const QString &name, const QList<Value> &arguments);
    Value stringStorage(int size);
    static Value printable(Value value);
    Value basicArray(const QString &name, const QList<Value> &arguments);
    Value basicVector(const QString &name, const QList<Value> &arguments);
    Value sensorCommand(const QString &name, const QList<Value> &arguments);
    static const SensorType *sensorType(const QString &type);
    static const SensorMode *sensorMode(const SensorType &type, const QString &key);
    static QString defaultMode(const QString &type);
    int sensorPort(const Value &value) const;
    Value currentMode(int port);
    void setMode(int port, const SensorMode &mode);
    Value readSensor(int port, const SensorMode &mode, int channel = 0, bool required = true,
                     const QString &detectedType = {});
    Value genericSensor(int port, int channel);
    Value gyroscope(int port, Value raw);
    void addNames(const QJsonObject &configuration);
    void argc(const QString &name, const QList<Value> &args, int min, int max) const;
    static int fixedNumber(const Value &arg, const QString &what, int min, int max);

    QByteArray code_;
    QList<int> labels_;
    QList<Fixup> fixups_;
    QList<QHash<QString, Symbol>> scopes_{QHash<QString, Symbol>{}};
    QHash<QString, Value> fixedNames_;
    QList<Loop> loops_;
    QList<ReturnTarget> returns_;
    const QHash<QString, EV3VmSyntax::Function> *functions_ = nullptr;
    Language language_;
    Value lcdAutoUpdate_;
    QHash<QString, QList<Value>> basicArrays_;
    int end_ = -1;
    int memory_ = 0;
    int drivenMotors_ = 0;

    std::array<Sensor, 4> sensors_;
    std::array<bool, 4> configuredMotors_{};
    std::array<bool, 4> reversedMotors_{};
    std::array<QString, 4> motorTypes_;
};

Value Emitter::reserve(Type type) {
    const int kind = vmType(type);
    const int size = kind == 0 ? 1 : kind == 1 ? 2 : 4;
    memory_ = (memory_ + size - 1) & ~(size - 1);
    Value value{type, local(memory_), {}, {}, {}};
    memory_ += size;
    if (memory_ > MaxLocals)
        unsupported(vmText("слишком много переменных EV3"));
    return value;
}

Value Emitter::convert(Value value, Type type) {
    if (value.type == type)
        return value;
    if (!numeric(value.type) || !numeric(type))
        unsupported(vmText("несовместимые типы"));
    if (type == Type::Bool) {
        if (value.integer)
            return integer(*value.integer != 0, type);
        if (value.real)
            return integer(*value.real != 0, type);
        return compare(NotEqual, value, value.type == Type::Float ? real(0) : integer(0));
    }
    if (type == Type::Float && value.integer)
        return real(float(*value.integer));
    if ((type == Type::Int || type == Type::Short) && value.integer &&
        (type != Type::Short || (*value.integer >= -32767 && *value.integer <= 32767)))
        return integer(*value.integer, type);
    if ((type == Type::Int || type == Type::Short) && value.real) {
        const double number = *value.real;
        if (std::isfinite(number) && number > std::numeric_limits<qint32>::min() &&
            number <= std::numeric_limits<qint32>::max() &&
            (type != Type::Short || (number >= -32767 && number <= 32767)))
            return integer(qint32(number), type);
    }
    const auto output = reserve(type);
    op(Move + vmType(value.type) * 4 + vmType(type), {value.operand, output.operand});
    return output;
}

Value Emitter::cast(const QString &name, Value value) {
    if (name == QStringLiteral("PythonInt"))
        return pythonInt(value);
    const Type type = valueType(name);
    if (type == Type::Void)
        unsupported(vmText("преобразование в %1").arg(name));
    if (numeric(type)) {
        if (value.type == Type::MotorPort || value.type == Type::SensorPort || value.type == Type::Led ||
            value.type == Type::Button || value.type == Type::ColorMode)
            value.type = value.integer ? Type::Int : Type::Byte;
        return convert(value, type);
    }
    if (value.type == type)
        return value;
    const int limit = type == Type::MotorPort ? 3 : type == Type::Led ? 9 : type == Type::Button ? 63 : 4;
    return integer(fixedNumber(value, name, type == Type::SensorPort ? 1 : 0, limit), type);
}

void Emitter::write(Value from, const Value &to) {
    from = convert(from, to.type);
    const int kind = vmType(to.type);
    op(Move + kind * 5, {from.operand, to.operand});
}

Value Emitter::math(int command, Value value) {
    value = convert(value, Type::Float);
    const auto output = reserve(Type::Float);
    op(Math, {constant(command), value.operand, output.operand});
    return output;
}

Value Emitter::compare(int opcode, Value left, Value right) {
    if (left.type == right.type && !numeric(left.type) && left.type != Type::Void && left.type != Type::String) {
        const auto result = reserve(Type::Bool);
        op(opcode, {left.operand, right.operand, result.operand});
        return result;
    }
    const Type type = left.type == Type::Float || right.type == Type::Float ? Type::Float : Type::Int;
    left = convert(left, type);
    right = convert(right, type);
    const auto output = reserve(Type::Bool);
    op(opcode + vmType(type), {left.operand, right.operand, output.operand});
    return output;
}

Value Emitter::binary(const QString &name, Value left, Value right) {
    if (name.startsWith(QStringLiteral("py")))
        return pythonDivision(name, left, right);
    static const QHash<QString, int> arithmetic{
        {QStringLiteral("+"), Add}, {QStringLiteral("-"), Subtract},
        {QStringLiteral("*"), Multiply}, {QStringLiteral("/"), Divide},
        {QStringLiteral("|"), BitOr}, {QStringLiteral("&"), BitAnd}, {QStringLiteral("^"), BitXor}
    };
    static const QHash<QString, int> comparisons{
        {QStringLiteral("<"), Less}, {QStringLiteral(">"), Greater},
        {QStringLiteral("=="), Equal}, {QStringLiteral("!="), NotEqual},
        {QStringLiteral("<="), LessEqual}, {QStringLiteral(">="), GreaterEqual}
    };
    if (comparisons.contains(name))
        return compare(comparisons.value(name), left, right);
    const Type type = left.type == Type::Float || right.type == Type::Float ? Type::Float : Type::Int;
    const int opcode = arithmetic.value(name, -1);
    const bool modulo = name == QStringLiteral("%");
    if ((opcode < 0 && !modulo) || (type == Type::Float && (opcode >= BitOr || modulo)))
        unsupported(vmText("операция %1").arg(name));
    left = convert(left, type);
    right = convert(right, type);
    const auto output = reserve(type);
    if (modulo)
        op(Math, {constant(19), left.operand, right.operand, output.operand}); // MOD32
    else
        op(opcode + vmType(type), {left.operand, right.operand, output.operand});
    return output;
}

Value Emitter::pythonDivision(const QString &name, Value left, Value right) {
    const bool realDivision = name == QStringLiteral("py/");
    if (right.integer == 0 || right.real == 0.f)
        unsupported(vmText("Деление на ноль."));
    if (realDivision) {
        right = convert(right, Type::Float);
        branch(JumpEqualFloat, end_, {right.operand, real(0).operand});
        return binary(QStringLiteral("/"), convert(left, Type::Float), right);
    }
    left = convert(left, Type::Int);
    right = convert(right, Type::Int);
    branch(JumpEqualInt, end_, {right.operand, constant(0)});
    const auto remainder = binary(QStringLiteral("%"), left, right);
    const bool quotient = name == QStringLiteral("py//");
    const auto result = quotient ? binary(QStringLiteral("/"), left, right) : remainder;
    const int done = label();
    branch(JumpEqualInt, done, {remainder.operand, constant(0)});
    const auto divisorNegative = compare(Less, right, integer(0));
    const auto remainderNegative = compare(Less, remainder, integer(0));
    const auto oppositeSigns = compare(NotEqual, divisorNegative, remainderNegative);
    branch(JumpFalse, done, {oppositeSigns.operand});
    if (quotient)
        op(Subtract + vmType(Type::Int), {result.operand, constant(1), result.operand});
    else
        op(Add + vmType(Type::Int), {result.operand, right.operand, result.operand});
    place(done);
    return result;
}

Value Emitter::comparisonChain(const Expression &input) {
    const auto operators = input.text.split(' ');
    const auto output = reserve(Type::Bool);
    const int done = label();
    auto left = expression(input.operands.first());
    for (qsizetype index = 0; index < operators.size(); ++index) {
        const auto right = expression(input.operands[index + 1]);
        write(binary(operators[index], left, right), output);
        branch(JumpFalse, done, {output.operand});
        left = right;
    }
    place(done);
    return output;
}

Value Emitter::pythonInt(Value value) {
    if (value.type != Type::Float)
        return convert(value, Type::Int);
    if (value.real) {
        if (double(*value.real) <= -2147483648.0 || double(*value.real) >= 2147483648.0)
            unsupported(vmText("Число вне диапазона целого EV3."));
        return integer(qint32(*value.real));
    }
    branch(JumpNan, end_, {value.operand});
    branch(JumpGreaterEqualFloat, end_, {value.operand, real(2147483648.f).operand});
    branch(JumpGreaterEqualFloat, end_, {real(-2147483648.f).operand, value.operand});
    const auto truncated = reserve(Type::Float);
    op(Math, {constant(21), value.operand, constant(0), truncated.operand}); // TRUNC
    return convert(truncated, Type::Int);
}

Value Emitter::clamp(Value input, float lower, float upper) {
    if (input.integer)
        return integer(std::clamp(*input.integer, qint32(lower), qint32(upper)));
    if (input.real)
        return real(std::clamp(*input.real, lower, upper));

    input = convert(input, Type::Float);
    const auto output = reserve(Type::Float);
    write(input, output);
    for (const auto &[code, bound] : {std::pair{Less, lower}, std::pair{Greater, upper}}) {
        const int unchanged = label();
        const auto outside = compare(code, output, real(bound));
        branch(JumpFalse, unchanged, {outside.operand});
        write(real(bound), output);
        place(unchanged);
    }
    return output;
}

Value Emitter::conditional(const Expression &input) {
    const auto test = convert(expression(input.operands[0]), Type::Bool);
    const int otherwise = label(), copyYes = label(), end = label();
    branch(JumpFalse, otherwise, {test.operand});
    const auto yes = expression(input.operands[1]);
    jump(copyYes);
    place(otherwise);
    const auto no = expression(input.operands[2]);
    if (!numeric(yes.type) || !numeric(no.type))
        unsupported(vmText("тип ветвей условного выражения"));
    const Type type = yes.type == no.type ? yes.type
        : yes.type == Type::Float || no.type == Type::Float ? Type::Float : Type::Int;
    const auto output = reserve(type);
    write(no, output);
    jump(end);
    place(copyYes);
    write(yes, output);
    place(end);
    return output;
}

Value Emitter::resolve(const QString &qualified) {
    const auto name = unqualifiedGlobal(qualified);
    if (qualified.startsWith(QStringLiteral("::"))) {
        const auto global = scopes_.first().constFind(name);
        if (global != scopes_.first().constEnd())
            return global->value;
    } else {
        for (auto i = scopes_.crbegin(); i != scopes_.crend(); ++i) {
            const auto found = i->constFind(name);
            if (found != i->constEnd())
                return found->value;
        }
    }
    const auto found = fixedNames_.constFind(name);
    if (found != fixedNames_.constEnd())
        return *found;
    unsupported(vmText("имя %1").arg(name));
}

Value Emitter::expression(const Expression &input) try {
    using Kind = Expression::Kind;
    switch (input.kind) {
    case Kind::None:
        return {};
    case Kind::Number: {
        auto literal = input.text;
        if (literal.endsWith('f', Qt::CaseInsensitive))
            literal.chop(1);
        bool ok = false;
        const auto i = literal.toInt(&ok, 10);
        if (ok && i > std::numeric_limits<qint32>::min())
            return integer(i);
        const auto f = literal.toFloat(&ok);
        if (!ok || !std::isfinite(f) ||
            !(literal.contains('.') || literal.contains('e', Qt::CaseInsensitive)))
            unsupported(vmText("число %1").arg(literal));
        return real(f);
    }
    case Kind::Boolean:
        return integer(input.text == QStringLiteral("true"), Type::Bool);
    case Kind::String:
        return stringValue(input.text);
    case Kind::Name:
        return resolve(input.text);
    case Kind::Cast:
        return cast(input.text, expression(input.operands[0]));
    case Kind::Conditional:
        return conditional(input);
    case Kind::Comparison:
        return comparisonChain(input);
    case Kind::Unary: {
        auto value = expression(input.operands[0]);
        if (input.text == QStringLiteral("!")) {
            value = convert(value, Type::Bool);
            if (value.integer)
                return integer(!*value.integer, Type::Bool);
            const auto result = reserve(Type::Bool);
            op(BitXor, {value.operand, constant(1), result.operand});
            return result;
        }
        if (!numeric(value.type))
            unsupported(vmText("операция %1").arg(input.text));
        if (input.text == QStringLiteral("+"))
            return convert(value, value.type == Type::Float ? Type::Float : Type::Int);
        if (input.text == QStringLiteral("-")) {
            if (value.real)
                return real(-*value.real);
            if (value.integer && *value.integer != std::numeric_limits<qint32>::min())
                return integer(-*value.integer);
            return binary(QStringLiteral("-"), integer(0), value);
        }
        if (input.text == QStringLiteral("~"))
            return binary(QStringLiteral("^"), value, integer(-1));
        unsupported(vmText("операция %1").arg(input.text));
    }
    case Kind::Binary: {
        auto left = expression(input.operands[0]);
        if (input.text == QStringLiteral("&&") || input.text == QStringLiteral("||")) {
            const auto output = reserve(Type::Bool);
            write(left, output);
            const int end = label();
            branch(input.text == QStringLiteral("&&") ? JumpFalse : JumpTrue, end, {output.operand});
            write(expression(input.operands[1]), output);
            place(end);
            return output;
        }
        return binary(input.text, left, expression(input.operands[1]));
    }
    case Kind::Call:
        return call(input.text, input.operands);
    }
    unsupported(vmText("выражение"));
} catch (Unsupported &error) {
    if (!error.line)
        error.line = input.line;
    throw;
}

Symbol &Emitter::assignmentTarget(const QString &qualified) {
    const auto name = unqualifiedGlobal(qualified);
    const bool global = qualified.startsWith(QStringLiteral("::"));
    for (int i = global ? 0 : int(scopes_.size()) - 1; i >= 0; --i) {
        auto match = scopes_[i].find(name);
        if (match != scopes_[i].end() && !match->constant)
            return *match;
        if (match != scopes_[i].end())
            break;
    }
    unsupported(vmText("присваивание %1").arg(name));
}

void Emitter::declare(const Statement &input, bool global) {
    const auto name = input.name;
    if (scopes_.last().contains(name) || (global && fixedNames_.contains(name)))
        unsupported(vmText("повторное имя %1").arg(name));
    auto initial = expression(input.expression);
    auto type = valueType(input.type);
    if (input.type == QStringLiteral("auto"))
        type = initial.type;
    if (type == Type::Void || type == Type::String)
        unsupported(vmText("объявление %1").arg(name));
    if (initial.type == Type::Void) {
        if (input.constant || !numeric(type))
            unsupported(vmText("начальное значение %1").arg(name));
        // Defined C++ never reads an uninitialized automatic scalar. Reserving
        // zero here also covers the usual declaration followed by assignment.
        initial = integer(0);
    }
    initial = convert(initial, type);
    if (input.constant && (initial.integer || initial.real)) {
        scopes_.last().insert(name, {initial, true});
        return;
    }
    if (!numeric(type))
        unsupported(vmText("динамическое значение %1").arg(name));
    const auto destination = reserve(type);
    write(initial, destination);
    scopes_.last().insert(name, {destination, input.constant});
}

void Emitter::statements(const QList<Statement> &list, bool scope) {
    if (scope)
        scopes_.append(QHash<QString, Symbol>{});
    for (const auto &item : list)
        statement(item);
    if (scope)
        scopes_.removeLast();
}

void Emitter::loop(const Statement &input) {
    using Kind = Statement::Kind;
    const int start = label(), again = label(), end = label();
    scopes_.append(QHash<QString, Symbol>{});
    statements(input.setup, false);
    place(start);
    if (input.kind != Kind::DoWhile && input.expression.kind != Expression::Kind::None) {
        const auto test = convert(expression(input.expression), Type::Bool);
        branch(JumpFalse, end, {test.operand});
    }
    loops_.append({end, again});
    statements(input.body);
    place(again);
    statements(input.update, false);
    loops_.removeLast();
    if (input.kind == Kind::DoWhile) {
        const auto test = convert(expression(input.expression), Type::Bool);
        branch(JumpTrue, start, {test.operand});
    } else {
        jump(start);
    }
    place(end);
    scopes_.removeLast();
}

void Emitter::statement(const Statement &input, bool global) try {
    using Kind = Statement::Kind;
    switch (input.kind) {
    case Kind::Block:
        statements(input.body);
        break;
    case Kind::Declare:
        declare(input, global);
        break;
    case Kind::Assign: {
        auto &target = assignmentTarget(input.name);
        auto result = expression(input.expression);
        if (input.type != QStringLiteral("="))
            result = binary(input.type.chopped(1), target.value, result);
        write(result, target.value);
        break;
    }
    case Kind::Expression:
        expression(input.expression);
        break;
    case Kind::If: {
        const auto test = convert(expression(input.expression), Type::Bool);
        const int other = label();
        branch(JumpFalse, other, {test.operand});
        statements(input.body);
        if (input.otherwise.isEmpty()) {
            place(other);
        } else {
            const int end = label();
            jump(end);
            place(other);
            statements(input.otherwise);
            place(end);
        }
        break;
    }
    case Kind::While:
    case Kind::DoWhile:
    case Kind::For:
        loop(input);
        break;
    case Kind::Break:
    case Kind::Continue:
        if (loops_.isEmpty())
            unsupported(vmText("выход вне цикла"));
        jump(input.kind == Kind::Break ? loops_.last().breakLabel : loops_.last().continueLabel);
        break;
    case Kind::Return:
        if (!returns_.isEmpty()) {
            const auto target = returns_.last();
            if (target.destination.type != Type::Void)
                write(expression(input.expression), target.destination);
            jump(target.label);
            break;
        }
        if (input.expression.kind == Expression::Kind::None)
            unsupported(vmText("возврат без значения из main"));
        convert(expression(input.expression), Type::Int);
        jump(end_);
        break;
    case Kind::Label:
    case Kind::Goto:
        unsupported(vmText("переход goto"));
    }
} catch (Unsupported &error) {
    if (!error.line)
        error.line = input.line;
    throw;
}

void Emitter::argc(const QString &name, const QList<Value> &args, int minimum, int maximum) const {
    if (args.size() < minimum || args.size() > maximum)
        unsupported(vmText("аргументы %1").arg(name));
}

int Emitter::fixedNumber(const Value &value, const QString &what, int minimum, int maximum) {
    if (value.integer && *value.integer >= minimum && *value.integer <= maximum)
        return *value.integer;
    if (value.real && *value.real >= float(minimum) && double(*value.real) <= double(maximum) &&
        std::trunc(*value.real) == *value.real)
        return int(*value.real);
    unsupported(vmText("%1 требует постоянное значение в диапазоне %2–%3")
                    .arg(what).arg(minimum).arg(maximum));
}

void Emitter::wait(Value milliseconds) {
    milliseconds = convert(milliseconds, Type::Int);
    if (milliseconds.integer) {
        if (*milliseconds.integer < 0)
            unsupported(vmText("отрицательное время ожидания"));
        if (*milliseconds.integer == 0)
            return;
    } else {
        branch(JumpLessInt, end_, {milliseconds.operand, constant(0)});
    }
    const auto timer = reserve(Type::Int);
    op(TimerWait, {milliseconds.operand, timer.operand});
    op(TimerReady, {timer.operand});
}

bool Emitter::hasMotor(int port) const {
    return language_ == Language::Python || (configuredMotors_[port] && motorTypes_[port] != QStringLiteral("none"));
}

int Emitter::motorPort(const Value &value) const {
    if (value.type != Type::MotorPort || !value.integer || *value.integer < 0 || *value.integer > 3)
        unsupported(vmText("порт мотора должен быть константой A–D"));
    return *value.integer;
}

int Emitter::motorMask(const QList<Value> &args, int count) const {
    int mask = 0;
    for (int index = 0; index < count; ++index) {
        const auto bit = 1 << motorPort(args[index]);
        if (mask & bit)
            unsupported(vmText("для списка моторов нужны разные порты"));
        mask |= bit;
    }
    return mask;
}

void Emitter::stopMotors(int mask, Value brake) {
    brake = convert(brake, Type::Bool);
    op(OutputStop, {constant(0), constant(mask), brake.operand});
}

Value Emitter::speedByte(Value speed) {
    speed = clamp(speed, -100.f, 100.f);
    if (speed.integer)
        return integer(*speed.integer, Type::Byte);
    if (speed.real)
        return integer(qint32(std::round(*speed.real)), Type::Byte);
    speed = math(5, speed); // ROUND, halves away from zero, like the ARM motor bridge.
    branch(JumpNan, end_, {speed.operand});
    return convert(speed, Type::Byte);
}

void Emitter::driveMotors(int mask, bool regulated, Value speed, bool start) {
    int forward = 0;
    for (int port = 0; port < 4; ++port) {
        if ((mask & (1 << port)) == 0)
            continue;
        if (!hasMotor(port))
            unsupported(vmText("мотор не настроен для порта %1").arg(QChar('A' + port)));
        if (!reversedMotors_[port])
            forward |= 1 << port;
    }
    drivenMotors_ |= mask;
    op(OutputPolarity, {constant(0), constant(mask), constant(1)});
    if (forward) {
        const auto value = speedByte(speed);
        op(regulated ? OutputSpeed : OutputPower, {constant(0), constant(forward), value.operand});
    }
    if (const int reverse = mask & ~forward) {
        const auto reversed = speed.real ? real(-*speed.real)
            : speed.integer && *speed.integer != std::numeric_limits<qint32>::min() ? integer(-*speed.integer)
            : binary(QStringLiteral("-"), real(0), speed);
        const auto value = speedByte(reversed);
        op(regulated ? OutputSpeed : OutputPower, {constant(0), constant(reverse), value.operand});
    }
    if (start)
        op(OutputStart, {constant(0), constant(mask)});
}

Value Emitter::motorCommand(const QString &name, const QList<Value> &args) {
    const auto boolean = [&](int index) {
        return index < args.size() ? convert(args[index], Type::Bool) : integer(1, Type::Bool);
    };
    if (name == QStringLiteral("StopAllMotors")) {
        argc(name, args, 0, 1);
        stopMotors(15, boolean(0));
        return {};
    }
    if (name == QStringLiteral("SetMotorSpeedPair")) {
        argc(name, args, 4, 4);
        const int mask = motorMask({args[0], args[2]}, 2);
        driveMotors(1 << motorPort(args[0]), true, args[1], false);
        driveMotors(1 << motorPort(args[2]), true, args[3], false);
        op(OutputStart, {constant(0), constant(mask)});
        return {};
    }
    int ports = 1;
    while (ports < args.size() && args[ports].type == Type::MotorPort)
        ++ports;
    if (ports > 4)
        unsupported(vmText("можно указать до четырёх моторных портов"));
    if (ports > 1 && name.startsWith(QStringLiteral("Motor")))
        unsupported(vmText("%1 для списка моторов").arg(name));
    if (name == QStringLiteral("StopMotor")) {
        argc(name, args, ports, ports + 1);
        stopMotors(motorMask(args, ports), boolean(ports));
        return {};
    }
    if (name == QStringLiteral("SetMotorSpeed") || name == QStringLiteral("SetMotorPower") ||
        name == QStringLiteral("Motor") || name == QStringLiteral("MotorSpeed")) {
        argc(name, args, ports + 1, ports + 1);
        auto speed = args[ports];
        if (name == QStringLiteral("MotorSpeed")) {
            const int port = motorPort(args[0]);
            speed = binary(QStringLiteral("/"), speed,
                           real(motorTypes_[port] == QStringLiteral("medium") ? 15.f : 10.5f));
        }
        driveMotors(motorMask(args, ports), name == QStringLiteral("SetMotorSpeed") ||
                    name == QStringLiteral("MotorSpeed"), speed);
        return {};
    }
    if (name == QStringLiteral("SetMotorTime") || name == QStringLiteral("MotorTime")) {
        argc(name, args, ports + 2, ports + 3);
        const int mask = motorMask(args, ports);
        const auto duration = convert(args[ports + 1], Type::Int);
        const auto brake = boolean(ports + 2);
        if (duration.integer && *duration.integer < 0)
            unsupported(vmText("отрицательное время мотора"));
        const int stop = label();
        if (!duration.integer) {
            branch(JumpLessInt, end_, {duration.operand, constant(0)});
            branch(JumpEqualInt, stop, {duration.operand, constant(0)});
        }
        if (!duration.integer || *duration.integer != 0) {
            driveMotors(mask, name == QStringLiteral("SetMotorTime"), args[ports]);
            wait(duration);
        }
        place(stop);
        stopMotors(mask, brake);
        return {};
    }
    if (name == QStringLiteral("SetMotorDegrees") || name == QStringLiteral("MotorDegrees")) {
        argc(name, args, ports + 2, ports + 4);
        const int mask = motorMask(args, ports);
        const auto brake = boolean(ports + 2);
        const auto shouldWait = boolean(ports + 3);
        const auto signedDegrees = convert(args[ports + 1], Type::Float);
        const auto absoluteDegrees = signedDegrees.real ? real(std::abs(*signedDegrees.real))
                                                       : math(6, signedDegrees);
        auto speed = clamp(convert(args[ports], Type::Float), -100.f, 100.f);
        speed = speed.real ? real(std::abs(*speed.real)) : math(6, speed);
        const int stop = label(), done = label();
        branch(JumpNan, end_, {absoluteDegrees.operand});
        branch(JumpGreaterEqualFloat, end_, {absoluteDegrees.operand, real(2147483648.f).operand});
        branch(JumpLessFloat, stop, {absoluteDegrees.operand, real(.5f).operand});
        branch(JumpEqualFloat, stop, {speed.operand, real(0.f).operand});
        const auto steps = convert(absoluteDegrees, Type::Int);
        if (absoluteDegrees.real && *absoluteDegrees.real < 1.f)
            unsupported(vmText("поворот меньше одного градуса"));
        // A zero step means continuous movement to the firmware.
        branch(JumpEqualInt, stop, {steps.operand, constant(0)});
        drivenMotors_ |= mask;

        int reverse = 0;
        for (int port = 0; port < 4; ++port) {
            if (!(mask & (1 << port)))
                continue;
            if (!hasMotor(port))
                unsupported(vmText("мотор не настроен для порта %1").arg(QChar('A' + port)));
            if (reversedMotors_[port])
                reverse |= 1 << port;
        }
        op(OutputPolarity, {constant(0), constant(mask), constant(1)});
        const int backward = label(), moved = label();
        branch(JumpLessFloat, backward, {signedDegrees.operand, real(0).operand});
        const auto positive = speedByte(speed);
        const auto negative = speedByte(speed.real ? real(-*speed.real) : math(7, speed));
        const auto step = [&](int selected, const Value &value) {
            if (selected)
                op(OutputStepSpeed, {constant(0), constant(selected), value.operand, constant(0),
                    steps.operand, constant(0), brake.operand});
        };
        step(mask & ~reverse, positive);
        step(reverse, negative);
        jump(moved);
        place(backward);
        // The conversion operands must have been produced on both paths.
        step(mask & ~reverse, speedByte(speed.real ? real(-*speed.real) : math(7, speed)));
        step(reverse, speedByte(speed));
        place(moved);
        branch(JumpFalse, done, {shouldWait.operand});
        op(OutputReady, {constant(0), constant(mask)});
        jump(done);
        place(stop);
        stopMotors(mask, brake);
        place(done);
        return {};
    }
    argc(name, args, 1, 1);
    const int port = motorPort(args[0]);
    if (!hasMotor(port))
        unsupported(vmText("мотор не настроен для порта %1").arg(QChar('A' + port)));
    if (name == QStringLiteral("ResetMotorEncoder") || name == QStringLiteral("ResetEncoder")) {
        op(OutputClearCount, {constant(0), constant(1 << port)});
        return {};
    }
    if (name == QStringLiteral("GetMotorEncoder") || name == QStringLiteral("Encoder")) {
        const auto result = reserve(Type::Int);
        op(OutputGetCount, {constant(0), constant(port), result.operand});
        return convert(result, Type::Float);
    }
    if (name == QStringLiteral("IsMotorBusy") || name == QStringLiteral("MotorBusy")) {
        const auto result = reserve(Type::Bool);
        op(OutputTest, {constant(0), constant(1 << port), result.operand});
        return result;
    }
    if (name == QStringLiteral("WaitUntilMotorStop")) {
        op(OutputReady, {constant(0), constant(1 << port)});
        return {};
    }
    unsupported(name);
}

const Emitter::SensorType *Emitter::sensorType(const QString &type) {
    constexpr int raw = 28, si = 29;
    static const QHash<QString, SensorType> definitions{
        {QStringLiteral("color"), {29, {
            {QStringLiteral("reflected"), 0, raw, 1}, {QStringLiteral("ambient"), 1, raw, 1},
            {QStringLiteral("color"), 2, raw, 1}, {QStringLiteral("reflectedRaw"), 3, raw, 2},
            {QStringLiteral("rgbRaw"), 4, raw, 3}}}},
        {QStringLiteral("touch"), {16, {{QStringLiteral("touch"), 0, si, 1}}}},
        {QStringLiteral("ultrasonic"), {30, {
            {QStringLiteral("distanceCm"), 0, raw, 1}, {QStringLiteral("distanceInches"), 1, raw, 1},
            {QStringLiteral("listen"), 2, raw, 1}}}},
        {QStringLiteral("gyro"), {32, {
            {QStringLiteral("angle"), 0, raw, 1}, {QStringLiteral("rate"), 1, raw, 1},
            {QStringLiteral("angleAndRate"), 3, raw, 2}}}},
        {QStringLiteral("ir"), {33, {
            {QStringLiteral("proximity"), 0, raw, 1}, {QStringLiteral("remote"), 2, raw, 4}}}}
    };
    const auto match = definitions.constFind(type);
    return match == definitions.constEnd() ? nullptr : &match.value();
}

const Emitter::SensorMode *Emitter::sensorMode(const SensorType &type, const QString &key) {
    for (const auto &mode : type.modes)
        if (mode.name == key)
            return &mode;
    return nullptr;
}

QString Emitter::defaultMode(const QString &type) {
    const auto *description = sensorType(type);
    return description ? description->modes.first().name : QString();
}

int Emitter::sensorPort(const Value &value) const {
    if (value.type != Type::SensorPort || !value.integer || *value.integer < 1 || *value.integer > 4)
        unsupported(vmText("порт датчика должен быть константой S1–S4"));
    return *value.integer - 1;
}

Value Emitter::currentMode(int port) {
    const auto &sensor = sensors_[port];
    if (sensor.currentMode.type == Type::Void)
        unsupported(vmText("режим датчика S%1").arg(port + 1));
    return sensor.currentMode;
}

Value Emitter::gyroscope(int port, Value raw) {
    const auto &sensor = sensors_[port];
    const auto result = convert(raw, Type::Float);
    if (sensor.gyroOrigin.type == Type::Void)
        return result;
    if (sensor.gyroInitialized.type != Type::Void) {
        const auto ready = label();
        branch(JumpTrue, ready, {sensor.gyroInitialized.operand});
        const auto offset = real(float(sensor.settings.value("offset").toDouble(0)));
        write(binary("-", result, offset), sensor.gyroOrigin);
        write(integer(1, Type::Bool), sensor.gyroInitialized);
        place(ready);
    }
    return binary(QStringLiteral("-"), result, sensor.gyroOrigin);
}

Value Emitter::readSensor(int port, const SensorMode &mode, int channel, bool required,
                          const QString &detectedType) {
    auto &sensor = sensors_[port];
    const auto &type = detectedType.isEmpty() ? sensor.type : detectedType;
    const auto *description = sensorType(type);
    if (!description || channel < 0 || channel >= mode.count)
        unsupported(vmText("режим или канал датчика S%1").arg(port + 1));
    const bool si = mode.format == 29;
    // READY_RAW / READY_SI return one operand per requested dataset. Capture the
    // selected dataset in an aligned local and use earlier locals as scratch.
    const auto result = reserve(si ? Type::Float : Type::Int);
    const auto scratch = channel ? reserve(result.type) : Value{};
    auto parameters = std::array<QByteArray, 4>{};
    for (int i = 0; i <= channel; ++i)
        parameters[i] = i == channel ? result.operand : scratch.operand;
    const auto readHeader = {constant(mode.format), constant(0), constant(port),
                             constant(description->id), constant(mode.index), constant(channel + 1)};
    const bool retry = !detectedType.isEmpty();
    int readAgain = -1;
    Value attempts;
    if (retry) {
        attempts = reserve(Type::Int);
        write(integer(8), attempts);
        readAgain = label();
        place(readAgain);
    }
    op(InputDevice, readHeader);
    for (int i = 0; i <= channel; ++i)
        code_.append(parameters[i]);
    if (!required)
        return result;
    if (retry) {
        const auto invalid = label(), ready = label();
        if (si) {
            branch(JumpNan, invalid, {result.operand});
            jump(ready);
        } else {
            branch(JumpNotEqualInt, ready, {result.operand, constant(std::numeric_limits<qint32>::min())});
        }
        place(invalid);
        op(Subtract + vmType(Type::Int), {attempts.operand, constant(1), attempts.operand});
        branch(JumpEqualInt, end_, {attempts.operand, constant(0)});
        wait(integer(20));
        jump(readAgain);
        place(ready);
    } else if (si) {
        branch(JumpNan, end_, {result.operand});
    } else {
        branch(JumpEqualInt, end_, {result.operand, constant(std::numeric_limits<qint32>::min())});
    }
    if (type == QStringLiteral("ultrasonic") && mode.index < 2)
        return binary(QStringLiteral("/"), result, real(10.f));
    if (type == QStringLiteral("gyro") &&
        (mode.index == 0 || (mode.index == 3 && channel == 0)))
        return gyroscope(port, result);
    return result;
}

void Emitter::setMode(int port, const SensorMode &mode) {
    write(integer(mode.index), currentMode(port));
    // A stock READY operation is how the VM selects the physical sensor mode.
    // A missing device must not stop a program that only declares its mode.
    readSensor(port, mode, 0, false);
}

Value Emitter::genericSensor(int port, int channel) {
    const auto &sensor = sensors_[port];
    const auto *description = sensorType(sensor.type);
    if (!description)
        unsupported(vmText("тип датчика S%1").arg(port + 1));
    const auto mode = currentMode(port);
    const auto output = reserve(Type::Float);
    const int finished = label();
    for (const auto &option : description->modes) {
        if (channel >= option.count)
            continue;
        const int next = label();
        branch(JumpNotEqualInt, next, {mode.operand, constant(option.index)});
        int dataset = channel;
        if (sensor.type == QStringLiteral("ir") && option.index == 2) {
            dataset = sensor.settings.value(QStringLiteral("channel")).toInt(1) - 1;
            if (dataset < 0 || dataset >= option.count)
                unsupported(vmText("канал датчика IR S%1").arg(port + 1));
        }
        auto selected = readSensor(port, option, dataset);
        if (sensor.type == QStringLiteral("ultrasonic") && option.index < 2) {
            const auto configured = sensor.settings.value(QStringLiteral("maxDistance")).toDouble(255);
            const auto maximum = real(float(configured / (option.index == 1 ? 2.54 : 1.0)));
            const auto exceeds = compare(Greater, selected, maximum);
            const int keep = label();
            write(selected, output);
            branch(JumpFalse, keep, {exceeds.operand});
            write(maximum, output);
            place(keep);
        } else {
            write(selected, output);
        }
        jump(finished);
        place(next);
    }
    jump(end_); // The program requested a dataset not available in this mode.
    place(finished);
    return output;
}

Value Emitter::sensorCommand(const QString &name, const QList<Value> &args) {
    argc(name, args, 1, 2);
    const int port = sensorPort(args[0]);
    const auto &sensor = sensors_[port];
    const auto *description = sensorType(sensor.type);
    if (!description)
        unsupported(vmText("тип датчика S%1").arg(port + 1));
    if (name == QStringLiteral("GetColorSensorMode")) {
        argc(name, args, 1, 1);
        if (sensor.type != QStringLiteral("color"))
            unsupported(vmText("режим датчика цвета"));
        auto mode = convert(currentMode(port), Type::Byte);
        mode.type = Type::ColorMode;
        return mode;
    }
    if (name == QStringLiteral("GetSensorValue")) {
        const int index = args.size() == 1 ? 0 : fixedNumber(args[1], name, 0, 2);
        if (sensor.type == QStringLiteral("ir") && index != 0)
            unsupported(vmText("канал IR в общем чтении датчика"));
        return genericSensor(port, index);
    }
    if (name == QStringLiteral("SetSensorMode") || name == QStringLiteral("SetColorSensorMode")) {
        argc(name, args, 2, 2);
        if (name == QStringLiteral("SetSensorMode")) {
            const auto *mode = args[1].string ? sensorMode(*description, *args[1].string) : nullptr;
            if (!mode)
                unsupported(vmText("режим датчика S%1").arg(port + 1));
            setMode(port, *mode);
        } else {
            if (sensor.type != QStringLiteral("color") || args[1].type != Type::ColorMode)
                unsupported(vmText("режим датчика цвета"));
            const int mode = fixedNumber(args[1], name, 0, 4);
            setMode(port, description->modes[mode]);
        }
        return {};
    }

    struct Reader {
        QString type;
        QString mode;
        Type result;
    };
    static const QHash<QString, Reader> readers{
        {QStringLiteral("GetColorReflected"), {QStringLiteral("color"), QStringLiteral("reflected"), Type::Int}},
        {QStringLiteral("ReadColorLight"), {QStringLiteral("color"), QStringLiteral("reflected"), Type::Int}},
        {QStringLiteral("GetColorAmbient"), {QStringLiteral("color"), QStringLiteral("ambient"), Type::Int}},
        {QStringLiteral("ReadAmbientLight"), {QStringLiteral("color"), QStringLiteral("ambient"), Type::Int}},
        {QStringLiteral("GetColor"), {QStringLiteral("color"), QStringLiteral("color"), Type::Int}},
        {QStringLiteral("ReadColor"), {QStringLiteral("color"), QStringLiteral("color"), Type::Int}},
        {QStringLiteral("GetTouch"), {QStringLiteral("touch"), QStringLiteral("touch"), Type::Bool}},
        {QStringLiteral("ReadTouch"), {QStringLiteral("touch"), QStringLiteral("touch"), Type::Bool}},
        {QStringLiteral("GetUltrasonicDistance"), {QStringLiteral("ultrasonic"), QStringLiteral("distanceCm"), Type::Float}},
        {QStringLiteral("ReadUltrasonic"), {QStringLiteral("ultrasonic"), QStringLiteral("distanceCm"), Type::Float}},
        {QStringLiteral("GetUltrasonicDistanceInches"), {QStringLiteral("ultrasonic"), QStringLiteral("distanceInches"), Type::Float}},
        {QStringLiteral("GetUltrasonicListen"), {QStringLiteral("ultrasonic"), QStringLiteral("listen"), Type::Bool}},
        {QStringLiteral("GetGyroAngle"), {QStringLiteral("gyro"), QStringLiteral("angle"), Type::Float}},
        {QStringLiteral("ReadGyro"), {QStringLiteral("gyro"), QStringLiteral("angle"), Type::Float}},
        {QStringLiteral("GetGyroRate"), {QStringLiteral("gyro"), QStringLiteral("rate"), Type::Float}},
        {QStringLiteral("ReadGyroRate"), {QStringLiteral("gyro"), QStringLiteral("rate"), Type::Float}},
        {QStringLiteral("GetIRProximity"), {QStringLiteral("ir"), QStringLiteral("proximity"), Type::Int}},
        {QStringLiteral("ReadIR"), {QStringLiteral("ir"), QStringLiteral("proximity"), Type::Int}},
        {QStringLiteral("GetIRRemote"), {QStringLiteral("ir"), QStringLiteral("remote"), Type::Int}}
    };
    const auto entry = readers.constFind(name);
    if (entry == readers.constEnd() || entry->type != sensor.type)
        unsupported(vmText("%1 для датчика S%2").arg(name).arg(port + 1));
    const bool remote = name == QStringLiteral("GetIRRemote");
    argc(name, args, 1, remote ? 2 : 1);
    const int channel = remote && args.size() == 2 ? fixedNumber(args[1], name, 1, 4) - 1 : 0;
    const auto *mode = sensorMode(*description, entry->mode);
    if (!mode)
        unsupported(vmText("режим датчика S%1").arg(port + 1));
    write(integer(mode->index), currentMode(port));
    return convert(readSensor(port, *mode, channel), entry->result);
}

Value Emitter::basicMotor(const QString &name, const QList<Value> &args) {
    if (name == "BasicMotorSync") return basicSync(args);
    if (name == "BasicMotorMove") {
        auto movement = args;
        const auto speed = convert(movement[movement.size() - 3], Type::Float);
        const auto degrees = math(5, math(6, movement[movement.size() - 2]));
        const auto signedDegrees = reserve(Type::Float);
        const int backward = label(), ready = label();
        branch(JumpLessFloat, backward, {speed.operand, real(0).operand});
        write(degrees, signedDegrees);
        jump(ready);
        place(backward);
        write(math(7, degrees), signedDegrees);
        place(ready);
        movement[movement.size() - 2] = signedDegrees;
        return motorCommand(QStringLiteral("SetMotorDegrees"), movement);
    }
    const auto mask = motorMask(args, int(args.size()));
    if (name == "BasicMotorReset") {
        op(OutputClearCount, {constant(0), constant(mask)});
        return {};
    }
    if (name == "BasicMotorWait") {
        op(OutputReady, {constant(0), constant(mask)});
        return {};
    }
    if (name == "BasicMotorBusy") {
        const auto busy = reserve(Type::Bool);
        op(OutputTest, {constant(0), constant(mask), busy.operand});
        return busy;
    }
    if (name == "BasicMotorSpeed") {
        const auto port = motorPort(args.first());
        const auto first = reserve(Type::Int), last = reserve(Type::Int);
        const auto start = reserve(Type::Int), finish = reserve(Type::Int);
        op(OutputGetCount, {constant(0), constant(port), first.operand});
        op(TimerRead, {start.operand});
        wait(integer(20));
        op(OutputGetCount, {constant(0), constant(port), last.operand});
        op(TimerRead, {finish.operand});
        const auto degrees = binary("-", last, first);
        const auto milliseconds = binary("-", finish, start);
        const auto factor = real(motorTypes_[port] == "medium" ? 15.f : 10.5f);
        const auto scale = binary("*", milliseconds, factor);
        return clamp(binary("/", binary("*", degrees, real(1000.f)), scale), -100.f, 100.f);
    }
    unsupported(name);
}

Value Emitter::basicSync(const QList<Value> &args) {
    const int mask = motorMask(args, 2);
    int reversed = 0;
    for (int port = 0; port < 4; ++port) {
        if (!(mask & (1 << port))) continue;
        if (!hasMotor(port)) unsupported(vmText("мотор не настроен для порта %1").arg(QChar('A' + port)));
        if (reversedMotors_[port]) reversed |= 1 << port;
    }

    auto speed = clamp(args[2], -100.f, 100.f);
    auto turn = convert(args[3], Type::Float);
    const bool steering = args[4].integer == 1;
    const bool continuous = args[5].integer == 1;
    if (!steering) {
        const auto first = convert(speed, Type::Float);
        const auto second = convert(clamp(turn, -100.f, 100.f), Type::Float);
        speed = reserve(Type::Float);
        turn = reserve(Type::Float);
        const auto useFirst = label(), ready = label(), stopped = label();
        const auto fastest = compare(GreaterEqual, math(6, first), math(6, second));
        branch(JumpTrue, useFirst, {fastest.operand});
        write(second, speed);
        write(binary("*", real(-50.f), binary("-", real(1.f), binary("/", first, second))), turn);
        jump(ready);
        place(useFirst);
        write(first, speed);
        write(real(0.f), turn);
        branch(JumpEqualFloat, stopped, {first.operand, real(0.f).operand});
        write(binary("*", real(50.f), binary("-", real(1.f), binary("/", second, first))), turn);
        place(stopped);
        place(ready);
    } else {
        branch(JumpLessFloat, end_, {turn.operand, real(-100.f).operand});
        branch(JumpGreaterEqualFloat, end_, {turn.operand, real(100.00001f).operand});
    }

    const auto brake = convert(args[7], Type::Bool);
    const auto stopped = label(), finished = label();
    const auto power = speedByte(speed);
    branch(JumpFalse, stopped, {power.operand});
    auto steps = integer(0);
    if (!continuous) {
        const auto distance = math(5, math(6, args[6]));
        branch(JumpNan, end_, {distance.operand});
        branch(JumpGreaterEqualFloat, end_, {distance.operand, real(2147483648.f).operand});
        steps = convert(distance, Type::Int);
        branch(JumpEqualInt, stopped, {steps.operand, constant(0)});
    }
    if (reversed) op(OutputPolarity, {constant(0), constant(reversed), constant(-1)});
    if (mask & ~reversed) op(OutputPolarity, {constant(0), constant(mask & ~reversed), constant(1)});
    drivenMotors_ |= mask;
    op(OutputStepSync, {constant(0), constant(mask), power.operand, convert(math(5, turn), Type::Short).operand,
                        steps.operand, brake.operand});
    if (args[8].integer == 1) op(OutputReady, {constant(0), constant(mask)});
    jump(finished);
    place(stopped);
    stopMotors(mask, brake);
    place(finished);
    return {};
}

static const QStringList BasicSensorTypes{"color", "touch", "ultrasonic", "gyro", "ir"};

Value Emitter::detectBasicSensor(int port) {
    const auto type = sensors_[port].detectedType;
    const auto attempts = reserve(Type::Int);
    const auto mode = reserve(Type::Byte);
    const auto retry = label(), ready = label();
    branch(JumpTrue, ready, {type.operand});
    write(integer(16), attempts);
    place(retry);
    op(InputDevice, {constant(5), constant(0), constant(port), type.operand, mode.operand}); // GET_TYPEMODE
    for (const auto &candidate : BasicSensorTypes)
        branch(JumpEqualByte, ready, {type.operand, constant(sensorType(candidate)->id)});
    op(Subtract + vmType(Type::Int), {attempts.operand, constant(1), attempts.operand});
    branch(JumpEqualInt, end_, {attempts.operand, constant(0)});
    wait(integer(20));
    jump(retry);
    place(ready);
    return type;
}

Value Emitter::basicSensor(const QString &name, const QList<Value> &args) {
    const auto port = sensorPort(args.first());
    const auto mode = currentMode(port);
    if (name == "BasicSensorGetMode") return mode;
    if (name == "BasicSensorSetMode") {
        write(args[1], mode);
        return {};
    }
    if (name == "BasicSensorType") {
        const auto type = reserve(Type::Byte), physicalMode = reserve(Type::Byte);
        op(InputDevice, {constant(5), constant(0), constant(port), type.operand, physicalMode.operand});
        return type;
    }

    const auto &configured = sensors_[port].type;
    if (!configured.isEmpty() && configured != "none" && !sensorType(configured))
        unsupported(vmText("тип датчика S%1").arg(port + 1));
    const bool percent = name == "BasicSensorPercent";
    const int channel = percent ? 0 : fixedNumber(args[1], name, 0, 2);
    const auto detected = detectBasicSensor(port);
    const auto output = reserve(Type::Float);
    const int complete = label();
    for (const auto &type : BasicSensorTypes) {
        const auto *description = sensorType(type);
        const int nextType = label();
        branch(JumpNotEqualByte, nextType, {detected.operand, constant(description->id)});
        for (const auto &option : description->modes) {
            if ((type == "color" && option.index == 3) ||
                (type == "ultrasonic" && option.index == 2) ||
                (type == "ir" && option.index != 0))
                continue;
            // The BASIC runtime uses the first dataset in the single-value modes.
            const bool multiple = (type == "color" && option.index == 4) ||
                                  (type == "gyro" && option.index == 3);
            if (multiple && channel >= option.count) continue;
            const int next = label();
            branch(JumpNotEqualInt, next, {mode.operand, constant(option.index)});
            auto reading = readSensor(port, option, multiple ? channel : 0, true, type);
            if (type == "touch") {
                reading = convert(convert(reading, Type::Bool), Type::Float);
                if (percent) reading = binary("*", reading, real(100.f));
            }
            if (type == "ultrasonic" && option.index == 0 && percent)
                reading = clamp(binary("*", reading, real(100.f / 255.f)), 0.f, 100.f);
            write(reading, output);
            jump(complete);
            place(next);
        }
        jump(end_); // The physical sensor does not support this BASIC mode or channel.
        place(nextType);
    }
    jump(end_);
    place(complete);
    return output;
}

Value Emitter::basicLcd(const QString &name, const QList<Value> &args) {
    if (name == "BasicLcdHold") {
        write(integer(0, Type::Bool), lcdAutoUpdate_);
        return {};
    }
    if (name == "BasicLcdUpdate") {
        write(integer(1, Type::Bool), lcdAutoUpdate_);
        op(UiDraw, {constant(0)});
        return {};
    }
    if (name == "BasicLcdClear") {
        op(UiDraw, {constant(19), constant(0), constant(0), constant(0)});
    } else if (name == "BasicLcdText") {
        const auto ink = fixedNumber(convert(args[0], Type::Int), name, 1, 1);
        const auto font = fixedNumber(convert(args[3], Type::Int), name, 0, 3);
        const auto message = printable(args[4]);
        op(UiDraw, {constant(17), constant(font)}); // SELECT_FONT
        op(UiDraw, {constant(5), constant(ink), convert(args[1], Type::Short).operand,
                    convert(args[2], Type::Short).operand, message.operand});
        op(UiDraw, {constant(17), constant(0)});
    } else {
        static const QHash<QString, int> shapes{
            {"BasicLcdPixel", 2}, {"BasicLcdLine", 3}, {"BasicLcdCircle", 4}, {"BasicLcdFillCircle", 24},
            {"BasicLcdFillRect", 9}, {"BasicLcdRect", 10}, {"BasicLcdInvert", 16}
        };
        const auto shape = shapes.value(name, -1);
        if (shape < 0) unsupported(name);
        const bool inkArgument = shape != 16;
        QByteArray operands = constant(shape);
        if (inkArgument) {
            const auto ink = convert(convert(args.first(), Type::Int), Type::Bool);
            if (shape == 4 && ink.integer != 1) unsupported(name);
            operands += ink.operand;
        }
        for (int i = inkArgument ? 1 : 0; i < args.size(); ++i)
            operands += convert(args[i], Type::Short).operand;
        op(UiDraw, {operands});
    }
    const auto skip = label();
    branch(JumpFalse, skip, {lcdAutoUpdate_.operand});
    op(UiDraw, {constant(0)}); // UPDATE
    place(skip);
    return {};
}

Value Emitter::printable(Value value) {
    if (value.string) {
        auto bytes = value.string->toUtf8();
        if (bytes.size() > 512 ||
            std::any_of(bytes.cbegin(), bytes.cend(), [](unsigned char ch) { return ch < 32 || ch > 126; }))
            unsupported(vmText("текст дисплея содержит символы вне стандартного шрифта EV3"));
        value.stringBytes = int(bytes.size()) + 1;
        bytes.prepend(char(0x84));
        bytes.append(char(0));
        value.operand = bytes;
    }
    if (value.type != Type::String || value.stringBytes == 0) unsupported(vmText("текст BASIC"));
    return value;
}

Value Emitter::stringStorage(int size) {
    if (size > 513 || memory_ + size > MaxLocals) unsupported(vmText("слишком большая программа EV3"));
    auto storage = Value{Type::String, local(memory_), {}, {}, {}, size};
    memory_ += size;
    return storage;
}

Value Emitter::basicString(const QString &name, const QList<Value> &args) {
    if (name == "BasicNumberText") {
        const auto value = convert(args[0], Type::Float);
        const auto formatted = stringStorage(32);
        op(Strings, {constant(11), value.operand, printable(stringValue("%.7g")).operand,
                     constant(formatted.stringBytes), formatted.operand});
        return formatted;
    }
    if (name == "BasicBooleanText") {
        const auto text = stringStorage(6);
        const auto state = convert(args[0], Type::Bool);
        const int yes = label(), ready = label();
        branch(JumpTrue, yes, {state.operand});
        op(Strings, {constant(5), printable(stringValue("False")).operand, text.operand});
        jump(ready);
        place(yes);
        op(Strings, {constant(5), printable(stringValue("True")).operand, text.operand});
        place(ready);
        return text;
    }
    if (name == "BasicButtonsCurrent") {
        const auto button = reserve(Type::Bool);
        auto current = printable(stringValue(""));
        const std::pair<int, const char *> keys[]{{1, "U"}, {3, "D"}, {5, "L"}, {4, "R"}, {2, "E"}};
        for (const auto &[id, letter] : keys) {
            const auto next = stringStorage(current.stringBytes + 1);
            const int skip = label(), ready = label();
            op(UiButton, {constant(9), constant(id), button.operand});
            branch(JumpFalse, skip, {button.operand});
            op(Strings, {constant(2), current.operand, printable(stringValue(QLatin1String(letter))).operand, next.operand});
            jump(ready);
            place(skip);
            op(Strings, {constant(5), current.operand, next.operand});
            place(ready);
            current = next;
        }
        return current;
    }

    const auto left = printable(args[0]);
    if (name == "BasicTextLength") {
        const auto result = reserve(Type::Short);
        op(Strings, {constant(1), left.operand, result.operand});
        return result;
    }
    if (name == "BasicTextTruth") {
        const auto result = reserve(Type::Bool);
        const auto complete = label();
        for (const auto *candidate : {"True", "true", "TRUE"}) {
            op(Strings, {constant(3), left.operand, printable(stringValue(QLatin1String(candidate))).operand, result.operand});
            branch(JumpTrue, complete, {result.operand});
        }
        place(complete);
        return result;
    }
    const auto right = printable(args[1]);
    if (name == "BasicTextEqual") {
        const auto result = reserve(Type::Bool);
        op(Strings, {constant(3), left.operand, right.operand, result.operand});
        return result;
    }
    const auto joined = stringStorage(left.stringBytes + right.stringBytes - 1);
    op(Strings, {constant(2), left.operand, right.operand, joined.operand});
    return joined;
}

Value Emitter::basicCommand(const QString &name, const QList<Value> &args) {
    if (name.startsWith("BasicMotor")) return basicMotor(name, args);
    if (name.startsWith("BasicSensor")) return basicSensor(name, args);
    if (name.startsWith("BasicLcd")) return basicLcd(name, args);
    if (name.startsWith("BasicArray")) return basicArray(name, args);
    if (name.startsWith("BasicVector")) return basicVector(name, args);
    if (name.startsWith("BasicText") || name == "BasicNumberText" || name == "BasicBooleanText" ||
        name == "BasicButtonsCurrent") return basicString(name, args);
    if (name == "BasicDelay") {
        wait(convert(clamp(args[0], 0.f, 2147483520.f), Type::Int));
        return {};
    }
    if (name == "BasicEnd") {
        jump(end_);
        return {};
    }
    if (name == "BasicForCheck") {
        const auto limit = std::numeric_limits<float>::max();
        for (const auto &value : args) {
            branch(JumpNan, end_, {value.operand});
            branch(JumpLessFloat, end_, {value.operand, real(-limit).operand});
            const auto overflow = compare(Greater, value, real(limit));
            branch(JumpTrue, end_, {overflow.operand});
        }
        branch(JumpEqualFloat, end_, {args[2].operand, real(0.f).operand});
        return {};
    }
    if (name == "BasicForAdvance") {
        const auto next = binary("+", args[0], args[1]);
        branch(JumpEqualFloat, end_, {next.operand, args[0].operand});
        return next;
    }
    if (name == "BasicDivide") return pythonDivision("py/", args[0], args[1]);
    if (name == "BasicRemainder") {
        const auto right = convert(args[1], Type::Float);
        if (right.real == 0.f) unsupported(vmText("Деление на ноль."));
        branch(JumpEqualFloat, end_, {right.operand, real(0.f).operand});
        const auto result = reserve(Type::Float);
        op(Math, {constant(2), convert(args[0], Type::Float).operand, right.operand, result.operand});
        return result;
    }
    if (name == "BasicTone") {
        const auto volume = fixedNumber(convert(args[0], Type::Int), name, 0, 100);
        const auto hz = fixedNumber(convert(args[1], Type::Int), name, 250, 10000);
        const auto duration = fixedNumber(convert(args[2], Type::Int), name, 0, 32767);
        op(Sound, {constant(0)});
        if (duration && volume)
            op(Sound, {constant(1), constant(volume), constant(hz), constant(duration)});
        return {};
    }
    if (name == "BasicSoundWait") {
        op(SoundReady);
        return {};
    }
    if (name == "BasicSoundBusy") {
        const auto isPlaying = reserve(Type::Bool);
        op(SoundTest, {isPlaying.operand});
        return isPlaying;
    }
    if (name == "BasicButtonFlush") {
        op(UiButton, {constant(4)});
        return {};
    }
    if (name == "BasicButtonWait") {
        const auto again = label(), pressed = label();
        const auto active = reserve(Type::Bool);
        place(again);
        // The BASIC button list excludes the Back key.
        for (int button = 1; button <= 5; ++button) {
            op(UiButton, {constant(12), constant(button), active.operand}); // TESTSHORTPRESS
            branch(JumpTrue, pressed, {active.operand});
        }
        wait(integer(5));
        jump(again);
        place(pressed);
        return {};
    }
    if (name == "BasicRandom") {
        const auto maximum = fixedNumber(convert(args[0], Type::Int), name, -32767, 32767);
        if (maximum < 1) return integer(0);
        const auto value = reserve(Type::Short);
        op(Random, {constant(1), constant(maximum), value.operand});
        return value;
    }
    unsupported(name);
}

Value Emitter::basicArray(const QString &name, const QList<Value> &args) {
    if (!args[0].string) unsupported(name);
    const auto key = *args[0].string;
    if (name == "BasicArrayInit") {
        const int dimensions = fixedNumber(args[1], name, 1, 4);
        QList<Value> handles;
        for (int i = 0; i <= dimensions; ++i) {
            const auto handle = reserve(Type::Short);
            op(Array, {constant(4), constant(0), handle.operand}); // CREATEF
            handles.append(handle);
        }
        basicArrays_.insert(key, handles);
        return {};
    }
    const auto handles = basicArrays_.value(key);
    if (handles.isEmpty()) unsupported(name);
    const bool writing = name == "BasicArrayWrite";
    const int dimensions = int(handles.size()) - 1;
    argc(name, args, 1 + dimensions + int(writing), 1 + dimensions + int(writing));
    QList<Value> keys;
    for (int dim = 0; dim < dimensions; ++dim)
        keys.append(convert(args[1 + dim], Type::Float));
    const auto newValue = writing ? convert(args.last(), Type::Float) : Value{};
    const auto handle = handles.last();
    const auto size = reserve(Type::Int), position = reserve(Type::Int);
    const auto savedKey = reserve(Type::Float);
    const auto again = label(), next = label(), found = label(), exhausted = label(), done = label();
    op(Array, {constant(12), handle.operand, size.operand}); // SIZE
    write(integer(0), position);
    place(again);
    branch(JumpEqualInt, exhausted, {position.operand, size.operand});
    for (int dim = 0; dim < dimensions; ++dim) {
        op(ArrayRead, {handles[dim].operand, position.operand, savedKey.operand});
        const auto same = compare(Equal, savedKey, keys[dim]);
        branch(JumpFalse, next, {same.operand});
    }
    jump(found);
    place(next);
    op(Add + vmType(Type::Int), {position.operand, constant(1), position.operand});
    jump(again);
    place(found);
    if (writing) {
        op(ArrayWrite, {handle.operand, position.operand, newValue.operand});
        jump(done);
        place(exhausted);
        for (int dim = 0; dim < dimensions; ++dim)
            op(ArrayAppend, {handles[dim].operand, keys[dim].operand});
        op(ArrayAppend, {handle.operand, newValue.operand});
        place(done);
        return {};
    }
    const auto value = reserve(Type::Float);
    op(ArrayRead, {handle.operand, position.operand, value.operand});
    jump(done);
    place(exhausted);
    write(real(0.f), value);
    place(done);
    return value;
}

Value Emitter::basicVector(const QString &name, const QList<Value> &args) {
    const auto target = basicArrays_.value(*args[0].string);
    const bool initialize = name == "BasicVectorInit";
    const auto count = convert(args[1], Type::Float);
    branch(JumpNan, end_, {count.operand});
    branch(JumpLessFloat, end_, {count.operand, real(0.f).operand});
    branch(JumpGreaterEqualFloat, end_, {count.operand, real(32769.f).operand});
    const auto size = convert(count, Type::Int);
    const auto partial = compare(NotEqual, count, convert(size, Type::Float));
    branch(JumpTrue, end_, {partial.operand});

    const auto tempIndices = reserve(Type::Short);
    const auto tempValues = reserve(Type::Short);
    op(Array, {constant(4), constant(0), tempIndices.operand});
    op(Array, {constant(4), constant(0), tempValues.operand});
    const auto index = reserve(Type::Int);
    const auto fill = initialize ? convert(args[2], Type::Float) : Value{};
    const auto again = label(), complete = label();
    write(integer(0), index);
    place(again);
    branch(JumpEqualInt, complete, {index.operand, size.operand});
    const auto key = convert(index, Type::Float);
    Value value = fill;
    if (!initialize) {
        const auto a = basicArray("BasicArrayRead", {args[2], key});
        const auto b = basicArray("BasicArrayRead", {args[3], key});
        value = binary("+", a, b);
    }
    op(ArrayAppend, {tempIndices.operand, key.operand});
    op(ArrayAppend, {tempValues.operand, value.operand});
    op(Add + vmType(Type::Int), {index.operand, constant(1), index.operand});
    jump(again);
    place(complete);
    // Replace both handles only after reading all source elements. The
    // destination is allowed to be one of the source vectors.
    op(Array, {constant(0), target[0].operand});
    op(Array, {constant(0), target[1].operand});
    write(tempIndices, target[0]);
    write(tempValues, target[1]);
    return {};
}

Value Emitter::subroutine(const EV3VmSyntax::Function &function, const QList<Value> &arguments) {
    const auto type = valueType(function.type);
    const auto result = type == Type::Void ? Value{} : reserve(type);
    const int finish = label();
    scopes_.append(QHash<QString, Symbol>{});
    for (qsizetype index = 0; index < function.parameters.size(); ++index) {
        const auto &parameter = function.parameters[index];
        const auto destination = reserve(valueType(parameter.type));
        write(arguments[index], destination);
        scopes_.last().insert(parameter.name, {destination, false});
    }
    returns_.append({finish, result});
    statements(function.body, false);
    returns_.removeLast();
    scopes_.removeLast();
    place(finish);
    return result;
}

Value Emitter::call(const QString &inputName, const QList<Expression> &operands) {
    const auto name = unqualifiedGlobal(inputName);
    // A variable can hide a function name in C++. Preserve ordinary name lookup.
    const auto scopeCount = inputName.startsWith(QStringLiteral("::")) ? 1 : scopes_.size();
    for (qsizetype index = 0; index < scopeCount; ++index)
        if (scopes_[index].contains(name))
            unsupported(vmText("вызов %1").arg(name));
    if (fixedNames_.contains(name))
        unsupported(vmText("вызов %1").arg(name));

    QList<Value> args;
    args.reserve(operands.size());
    for (const auto &operand : operands)
        args.append(expression(operand));

    const auto function = functions_->constFind(name);
    if (function != functions_->constEnd()) {
        argc(name, args, int(function->parameters.size()), int(function->parameters.size()));
        return subroutine(*function, args);
    }
    if (language_ == Language::Basic && name.startsWith(QStringLiteral("Basic")))
        return basicCommand(name, args);
    static const QSet<QString> motorCommands{
        QStringLiteral("SetMotorPower"), QStringLiteral("SetMotorSpeed"), QStringLiteral("SetMotorDegrees"),
        QStringLiteral("SetMotorTime"), QStringLiteral("Motor"), QStringLiteral("MotorSpeed"),
        QStringLiteral("MotorDegrees"), QStringLiteral("MotorTime"), QStringLiteral("StopMotor"),
        QStringLiteral("StopAllMotors"), QStringLiteral("ResetMotorEncoder"), QStringLiteral("ResetEncoder"),
        QStringLiteral("GetMotorEncoder"), QStringLiteral("Encoder"), QStringLiteral("IsMotorBusy"),
        QStringLiteral("SetMotorSpeedPair"),
        QStringLiteral("MotorBusy"), QStringLiteral("WaitUntilMotorStop")
    };
    if (motorCommands.contains(name))
        return motorCommand(name, args);
    if (name == QStringLiteral("Wait")) {
        argc(name, args, 1, 1);
        wait(args[0]);
        return {};
    }
    if (name == QStringLiteral("Time")) {
        argc(name, args, 0, 0);
        const auto output = reserve(Type::Int);
        op(TimerRead, {output.operand});
        return output;
    }
    if (name == QStringLiteral("GetBatteryVoltage") || name == QStringLiteral("GetBatteryCurrent")) {
        argc(name, args, 0, 0);
        const auto output = reserve(Type::Float);
        const int command = name == QStringLiteral("GetBatteryVoltage") ? 1 : 2;
        op(UiRead, {constant(command), output.operand});
        return output;
    }
    if (name == QStringLiteral("GetPowerDownTimer")) {
        argc(name, args, 0, 0);
        const auto output = reserve(Type::Byte);
        op(Info, {constant(6), output.operand}); // GET_MINUTES
        return convert(output, Type::Int);
    }
    if (name == QStringLiteral("SetPowerDownTimer")) {
        argc(name, args, 1, 1);
        const auto minutes = clamp(args[0], 0, 120);
        const auto value = convert(minutes, Type::Byte);
        op(Info, {constant(7), value.operand}); // SET_MINUTES
        return {};
    }
    if (name == QStringLiteral("SetLED")) {
        argc(name, args, 1, 1);
        if (args[0].type != Type::Led)
            unsupported(vmText("цвет индикатора EV3"));
        op(UiWrite, {constant(27), args[0].operand}); // LED
        return {};
    }
    if (name == QStringLiteral("ButtonPressed")) {
        argc(name, args, 1, 1);
        if (args[0].type != Type::Button)
            unsupported(vmText("кнопка EV3"));
        const int mask = fixedNumber(args[0], name, 1, 63);
        const auto result = reserve(Type::Bool);
        write(integer(0, Type::Bool), result);
        for (int button = 0; button < 6; ++button) {
            if (!(mask & (1 << button)))
                continue;
            const auto pressed = reserve(Type::Bool);
            op(UiButton, {constant(9), constant(button + 1), pressed.operand}); // PRESSED
            op(BitOr, {result.operand, pressed.operand, result.operand});
        }
        return result;
    }
    if (name == QStringLiteral("ClearScreen")) {
        argc(name, args, 0, 0);
        op(UiDraw, {constant(19), constant(0), constant(0), constant(0)}); // FILLWINDOW
        op(UiDraw, {constant(0)}); // UPDATE
        return {};
    }
    if (name == QStringLiteral("ScreenText")) {
        argc(name, args, 3, 3);
        auto x = convert(args[0], Type::Short), y = convert(args[1], Type::Short);
        auto utf8 = args[2].string ? args[2].string->toUtf8() : QByteArray{};
        if (!args[2].string || utf8.size() > 512 ||
            std::any_of(utf8.cbegin(), utf8.cend(), [](unsigned char ch) { return ch < 32 || ch > 126; }))
            unsupported(vmText("текст дисплея содержит символы вне стандартного шрифта EV3"));
        utf8.prepend(char(0x84));
        utf8.append(char(0));
        op(UiDraw, {constant(5), constant(1), x.operand, y.operand, utf8}); // TEXT
        op(UiDraw, {constant(0)});
        return {};
    }
    if (name == QStringLiteral("StopSound") || name == QStringLiteral("ClearSounds")) {
        argc(name, args, 0, 0);
        op(Sound, {constant(0)}); // BREAK
        return {};
    }
    if (name == QStringLiteral("PlayTone") || name == QStringLiteral("PlayImmediateTone")) {
        argc(name, args, 2, 3);
        const int hz = fixedNumber(convert(args[0], Type::Int), name, 0, 10000);
        const int duration = fixedNumber(convert(args[1], Type::Int), name, 0, 60000);
        const int volume = args.size() == 2 ? -1
            : fixedNumber(convert(args[2], Type::Int), name, -1, 100);
        if (hz != 0 && hz < 250)
            unsupported(vmText("частота звука EV3"));
        op(Sound, {constant(0)});
        if (hz && duration && volume != 0)
            op(Sound, {constant(1), constant(volume < 0 ? 50 : volume), constant(hz), constant(qint16(duration))});
        return {};
    }

    if (name == QStringLiteral("RoboMost::Integer") || name == QStringLiteral("RoboMost::Milliseconds") ||
        name == QStringLiteral("RoboMost::MotorPortValue") || name == QStringLiteral("RoboMost::SensorPortValue")) {
        argc(name, args, 1, 1);
        if (name == QStringLiteral("RoboMost::MotorPortValue"))
            return integer(fixedNumber(args[0], name, 0, 3), Type::MotorPort);
        if (name == QStringLiteral("RoboMost::SensorPortValue"))
            return integer(fixedNumber(args[0], name, 1, 4), Type::SensorPort);
        auto value = args[0];
        if (name == QStringLiteral("RoboMost::Milliseconds")) {
            if (value.integer || value.real) {
                const double seconds = value.integer ? double(*value.integer) : double(*value.real);
                if (seconds < 0 || seconds * 1000 > std::numeric_limits<qint32>::max())
                    unsupported(vmText("длительность в секундах"));
                return integer(qint32(std::round(seconds * 1000)));
            }
            value = convert(value, Type::Float);
            branch(JumpNan, end_, {value.operand});
            branch(JumpLessFloat, end_, {value.operand, real(0).operand});
            value = math(5, binary(QStringLiteral("*"), value, real(1000)));
        }
        if (value.real && (double(*value.real) <= std::numeric_limits<qint32>::min() ||
                           double(*value.real) > std::numeric_limits<qint32>::max()))
            unsupported(vmText("число вне диапазона целого EV3"));
        if (value.type == Type::Float && !value.real) {
            branch(JumpNan, end_, {value.operand});
            branch(JumpGreaterEqualFloat, end_, {value.operand, real(2147483648.f).operand});
            branch(JumpLessFloat, end_, {value.operand, real(-2147483648.f).operand});
        }
        return convert(value, Type::Int);
    }
    if (name == QStringLiteral("std::min") || name == QStringLiteral("std::max")) {
        argc(name, args, 2, 2);
        if (args[0].type != args[1].type || !numeric(args[0].type))
            unsupported(vmText("тип аргументов %1").arg(name));
        const auto output = reserve(args[0].type);
        write(args[0], output);
        const auto select = compare(name.endsWith(QStringLiteral("min")) ? Less : Greater, args[1], args[0]);
        const int done = label();
        branch(JumpFalse, done, {select.operand});
        write(args[1], output);
        place(done);
        return output;
    }
    if (name == QStringLiteral("RoboMost::Modulo") || name == QStringLiteral("std::pow") ||
        name == QStringLiteral("std::fmod")) {
        argc(name, args, 2, 2);
        const auto left = convert(args[0], Type::Float), right = convert(args[1], Type::Float);
        const auto output = reserve(Type::Float);
        op(Math, {constant(name == QStringLiteral("std::pow") ? 20 : 2), left.operand,
                  right.operand, output.operand});
        if (name == QStringLiteral("RoboMost::Modulo")) {
            // The block language takes the sign of the divisor, unlike fmod.
            const int sameSign = label();
            branch(JumpEqualFloat, sameSign, {output.operand, real(0).operand});
            const auto divisorNegative = compare(Less, right, real(0));
            const auto remainderNegative = compare(Less, output, real(0));
            const auto differ = compare(NotEqual, divisorNegative, remainderNegative);
            branch(JumpFalse, sameSign, {differ.operand});
            op(Add + vmType(Type::Float), {output.operand, right.operand, output.operand});
            place(sameSign);
        }
        return output;
    }
    if (name == QStringLiteral("RoboMost::Round")) {
        argc(name, args, 1, 1);
        return math(3, binary(QStringLiteral("+"), args[0], real(.5f)));
    }
    if (name == QStringLiteral("DegreesToRadians") || name == QStringLiteral("RadiansToDegrees")) {
        argc(name, args, 1, 1);
        return binary(QStringLiteral("*"), args[0],
                      real(name == QStringLiteral("DegreesToRadians") ? .0174532925199433f : 57.29577951308232f));
    }
    static const QHash<QString, int> inverseTrigonometry{
        {QStringLiteral("std::asin"), 14}, {QStringLiteral("std::acos"), 15}, {QStringLiteral("std::atan"), 16}
    };
    if (inverseTrigonometry.contains(name)) {
        argc(name, args, 1, 1);
        return binary(QStringLiteral("*"), math(inverseTrigonometry.value(name), args[0]), real(.0174532925199433f));
    }
    static const QHash<QString, int> mathCommands{
        {QStringLiteral("std::floor"), 3}, {QStringLiteral("std::ceil"), 4}, {QStringLiteral("std::round"), 5},
        {QStringLiteral("std::fabs"), 6}, {QStringLiteral("std::sqrt"), 8},
        {QStringLiteral("std::log10"), 9}, {QStringLiteral("std::log"), 10}, {QStringLiteral("std::exp"), 1},
        {QStringLiteral("std::sin"), 11}, {QStringLiteral("std::cos"), 12}, {QStringLiteral("std::tan"), 13},
        {QStringLiteral("SinDegrees"), 11}, {QStringLiteral("CosDegrees"), 12}
    };
    if (mathCommands.contains(name)) {
        argc(name, args, 1, 1);
        const auto operation = mathCommands.value(name);
        auto value = args[0];
        if (operation >= 11 && name.startsWith(QStringLiteral("std::")))
            value = binary(QStringLiteral("*"), value, real(57.29577951308232f));
        return math(operation, value);
    }
    if (name == QStringLiteral("std::trunc")) {
        argc(name, args, 1, 1);
        const auto value = convert(args[0], Type::Float);
        const auto output = reserve(Type::Float);
        const int positive = label(), done = label();
        branch(JumpGreaterEqualFloat, positive, {value.operand, real(0).operand});
        write(math(4, value), output);
        jump(done);
        place(positive);
        write(math(3, value), output);
        place(done);
        return output;
    }
    if (name == QStringLiteral("Sign")) {
        argc(name, args, 1, 1);
        const auto positive = compare(Greater, args[0], integer(0));
        const auto negative = compare(Less, args[0], integer(0));
        return binary(QStringLiteral("-"), positive, negative);
    }
    if (!args.isEmpty() && args.first().type == Type::SensorPort)
        return sensorCommand(name, args);
    unsupported(vmText("команда %1").arg(name));
}

void Emitter::addNames(const QJsonObject &configuration) {
    const auto add = [&](const QString &name, const Value &value) {
        if (name.isEmpty())
            return;
        if (fixedNames_.contains(name))
            unsupported(vmText("повторное имя порта %1").arg(name));
        fixedNames_.insert(name, value);
    };
    const QStringList ledNames{
        QStringLiteral("Off"), QStringLiteral("Green"), QStringLiteral("Red"), QStringLiteral("Orange"),
        QStringLiteral("GreenFlash"), QStringLiteral("RedFlash"), QStringLiteral("OrangeFlash"),
        QStringLiteral("GreenPulse"), QStringLiteral("RedPulse"), QStringLiteral("OrangePulse")
    };
    const QStringList buttonNames{
        QStringLiteral("Up"), QStringLiteral("Enter"), QStringLiteral("Down"),
        QStringLiteral("Right"), QStringLiteral("Left"), QStringLiteral("Back")
    };
    const QStringList colorNames{
        QStringLiteral("NoColor"), QStringLiteral("Black"), QStringLiteral("Blue"), QStringLiteral("GreenColor"),
        QStringLiteral("Yellow"), QStringLiteral("RedColor"), QStringLiteral("White"), QStringLiteral("Brown")
    };
    const QStringList modeNames{
        QStringLiteral("Reflected"), QStringLiteral("Ambient"), QStringLiteral("Color"),
        QStringLiteral("ReflectedRaw"), QStringLiteral("RGBRaw")
    };
    for (int index = 0; index < ledNames.size(); ++index) {
        add(ledNames[index], integer(index, Type::Led));
        add(QStringLiteral("LEDColor::") + ledNames[index], integer(index, Type::Led));
    }
    for (int index = 0; index < buttonNames.size(); ++index) {
        add(buttonNames[index], integer(1 << index, Type::Button));
        add(QStringLiteral("BrickButton::") + buttonNames[index], integer(1 << index, Type::Button));
    }
    for (int index = 0; index < colorNames.size(); ++index) {
        add(colorNames[index], integer(index));
        add(QStringLiteral("ColorID::") + colorNames[index], integer(index));
    }
    for (int index = 0; index < modeNames.size(); ++index)
        add(QStringLiteral("ColorSensorMode::") + modeNames[index], integer(index, Type::ColorMode));

    const auto motorNames = configuration.value(QStringLiteral("motorNames")).toObject();
    const auto sensorNames = configuration.value(QStringLiteral("sensorNames")).toObject();
    for (int port = 0; port < 4; ++port) {
        const auto motor = QString(QChar('A' + port));
        const auto index = QString::number(port + 1);
        add(motor, integer(port, Type::MotorPort));
        add(QStringLiteral("MotorPort::") + motor, integer(port, Type::MotorPort));
        add(QStringLiteral("S") + index, integer(port + 1, Type::SensorPort));
        add(QStringLiteral("IN") + index, integer(port + 1, Type::SensorPort));
        add(QStringLiteral("SensorPort::S") + index, integer(port + 1, Type::SensorPort));
        add(QStringLiteral("SensorPort::IN") + index, integer(port + 1, Type::SensorPort));
    }
    for (int port = 0; port < 4; ++port) {
        const auto motor = QString(QChar('A' + port));
        const auto index = QString::number(port + 1);
        add(motorNames.value(motor).toString().trimmed(), integer(port, Type::MotorPort));
        auto alias = sensorNames.value(index);
        if (alias.isUndefined()) {
            for (const auto &entry : configuration.value(QStringLiteral("sensors")).toArray())
                if (entry.toObject().value(QStringLiteral("port")).toInt() == port + 1)
                    alias = entry.toObject().value(QStringLiteral("name"));
        }
        add(alias.toString().trimmed(), integer(port + 1, Type::SensorPort));
    }
}

Emitter::Emitter(const QJsonObject &configuration, Language language) : language_(language) {
    addNames(configuration);
    const auto motorTypes = configuration.value(QStringLiteral("motorTypes")).toObject();
    const auto motorReverse = configuration.value(QStringLiteral("motorReverse")).toObject();
    for (int port = 0; port < 4; ++port) {
        const auto motor = QString(QChar('A' + port));
        auto reversed = motorReverse.value(motor).toBool();
        if (configuration.value(QStringLiteral("leftPort")).toString() == motor)
            reversed = configuration.value(QStringLiteral("reverseLeft")).toBool(reversed);
        if (configuration.value(QStringLiteral("rightPort")).toString() == motor)
            reversed = configuration.value(QStringLiteral("reverseRight")).toBool(reversed);
        reversedMotors_[port] = reversed;
        motorTypes_[port] = motorTypes.value(motor).toString(QStringLiteral("large"));
        configuredMotors_[port] = !configuration.contains(QStringLiteral("motorDevices"));
        for (const auto &entry : configuration.value(QStringLiteral("motorDevices")).toArray())
            if (entry.toObject().value(QStringLiteral("port")).toString() == motor)
                configuredMotors_[port] = true;
    }
    for (const auto &entry : configuration.value(QStringLiteral("sensors")).toArray()) {
        const auto object = entry.toObject();
        const int port = object.value(QStringLiteral("port")).toInt() - 1;
        if (port < 0 || port >= 4)
            continue;
        auto &sensor = sensors_[port];
        sensor.type = object.value(QStringLiteral("type")).toString();
        if (language_ == Language::Basic) {
            if (sensor.type == "gyroscope") sensor.type = QStringLiteral("gyro");
            else if (sensor.type == "sonar") sensor.type = QStringLiteral("ultrasonic");
            else if (sensor.type == "infrared") sensor.type = QStringLiteral("ir");
        }
        sensor.mode = object.value(QStringLiteral("mode")).toString();
        if (sensor.mode.isEmpty())
            sensor.mode = defaultMode(sensor.type);
        sensor.settings = object.value(QStringLiteral("settings")).toObject();
    }
}

QByteArray Emitter::generate(const EV3VmSyntax::Program &program) {
    functions_ = &program.functions;
    end_ = label();
    if (language_ == Language::Basic) {
        lcdAutoUpdate_ = reserve(Type::Bool);
        write(integer(1, Type::Bool), lcdAutoUpdate_);
    }
    for (int port = 0; port < 4; ++port) {
        auto &sensor = sensors_[port];
        if (language_ == Language::Basic) {
            // BASIC keeps its own logical mode and discovers the sensor on the
            // brick. Loading a project must not reconfigure a different sensor.
            sensor.currentMode = reserve(Type::Int);
            sensor.detectedType = reserve(Type::Byte);
            write(integer(0), sensor.currentMode);
            write(integer(0, Type::Byte), sensor.detectedType);
        }
        const auto *description = sensorType(sensor.type);
        if (!description)
            continue;
        const auto *mode = sensorMode(*description, sensor.mode);
        if (!mode && language_ != Language::Basic)
            unsupported(vmText("начальный режим датчика S%1").arg(port + 1));
        if (sensor.type == QStringLiteral("gyro")) {
            const auto zero = sensor.settings.value(QStringLiteral("zeroAtStart"));
            const auto offset = sensor.settings.value(QStringLiteral("offset")).toDouble(0);
            // The native runtime captures the gyro origin at its first angle
            // read. Keep that path when requested explicitly.
            const bool zeroAtStart = zero.toBool() || zero.toInt() != 0;
            if (!std::isfinite(offset) || (zeroAtStart && language_ != Language::Basic))
                continue;
            if (zeroAtStart) {
                sensor.gyroOrigin = reserve(Type::Float);
                sensor.gyroInitialized = reserve(Type::Bool);
                write(integer(0, Type::Bool), sensor.gyroInitialized);
            } else if (offset) {
                sensor.gyroOrigin = real(float(-offset));
            }
        }
        if (language_ == Language::Basic) continue;
        if (sensor.type == QStringLiteral("ultrasonic") &&
            sensor.settings.value(QStringLiteral("maxDistance")).toDouble(255) <= 0)
            continue;
        sensor.currentMode = reserve(Type::Int);
        setMode(port, *mode);
    }
    for (const auto &declaration : program.globals)
        statement(declaration, true);
    statements(program.main);
    place(end_);
    if (drivenMotors_)
        stopMotors(drivenMotors_, integer(1, Type::Bool));
    op(ObjectEnd);
    for (const auto &fixup : std::as_const(fixups_)) {
        const int target = labels_[fixup.label];
        if (target < 0)
            unsupported(vmText("неизвестная метка перехода"));
        qToLittleEndian(qint32(target - (fixup.at + 4)), code_.data() + fixup.at);
    }
    QByteArray rbf("LEGO", 4);
    littleEndian(rbf, quint32(28 + code_.size()));
    littleEndian(rbf, quint16(104));
    littleEndian(rbf, quint16(1)); // A single VM thread.
    littleEndian(rbf, quint32(0)); // No VM globals. The C++ globals are local to MAIN.
    littleEndian(rbf, quint32(28));
    littleEndian(rbf, quint16(0));
    littleEndian(rbf, quint16(0));
    littleEndian(rbf, quint32((memory_ + 3) & ~3));
    rbf.append(code_);
    return rbf;
}

} // namespace

Result compile(const QString &source, const QJsonObject &robotConfiguration) {
    EV3VmSyntax::Program program;
    QString reason;
    if (!EV3VmSyntax::parse(source, &program, &reason))
        return {{}, reason};
    try {
        return {Emitter(robotConfiguration).generate(program), {}};
    } catch (const Unsupported &error) {
        return {{}, error.reason};
    }
}

Result compilePythonSyntax(const EV3VmSyntax::Program &program, const QJsonObject &robotConfiguration) {
    try {
        return {Emitter(robotConfiguration, Emitter::Language::Python).generate(program), {}};
    } catch (const Unsupported &error) {
        return {{}, error.reason, error.line};
    }
}

Result compileBasicSyntax(const EV3VmSyntax::Program &program, const QJsonObject &robotConfiguration) {
    try {
        return {Emitter(robotConfiguration, Emitter::Language::Basic).generate(program), {}};
    } catch (const Unsupported &error) {
        return {{}, error.reason, error.line};
    }
}

} // namespace EV3VmCompiler
