#include "EV3VmSyntax.h"

#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <limits>
#include <utility>

namespace EV3VmSyntax {
namespace {

constexpr qsizetype maxSourceSize = 256 * 1024;
constexpr qsizetype maxTokens = 24000;
constexpr int maxDepth = 96;
constexpr int maxExpressionNodes = 256;

using ExpressionKind = Expression::Kind;
using StatementKind = Statement::Kind;

struct SyntaxError {
    QString reason;
};

[[noreturn]] void fail(int line, const QString &message) {
    throw SyntaxError{QStringLiteral("Строка %1. %2").arg(line).arg(message)};
}

struct Token {
    enum Kind { End, Symbol, Identifier, Number, String };
    Kind kind;
    QString text;
    int line;
};

bool isDigit(QChar ch) {
    return ch >= '0' && ch <= '9';
}

bool identifierStart(QChar ch) {
    return ch.isLetter() || ch == '_';
}

bool identifierPart(QChar ch) {
    return identifierStart(ch) || ch.isDigit();
}

class Lexer {
public:
    explicit Lexer(const QString &source, bool visual = false) : m_source(source), m_visual(visual) {}

    QList<Token> tokens() {
        if (peek() == QChar::ByteOrderMark)
            ++m_position;
        while (m_position < m_source.size()) {
            skipWhitespace();
            if (m_position == m_source.size())
                break;
            if (peek() == '#' && m_atLineStart) {
                readDirective();
                continue;
            }
            if (m_tokens.size() >= maxTokens)
                fail(m_line, QStringLiteral("Программа слишком велика для быстрой сборки EV3."));
            m_atLineStart = false;
            m_tokens.append(readToken());
        }
        m_tokens.append({Token::End, {}, m_line});
        return m_tokens;
    }

private:
    QChar peek(qsizetype offset = 0) const {
        const auto index = m_position + offset;
        return index < m_source.size() ? m_source.at(index) : QChar();
    }

    void nextLine() {
        ++m_position;
        ++m_line;
        m_atLineStart = true;
    }

    void skipWhitespace() {
        while (m_position < m_source.size()) {
            if (peek() == '\n') {
                nextLine();
            } else if (peek() == ' ' || peek() == '\r' || peek() == '\t' || peek() == '\f' || peek() == '\v') {
                ++m_position;
            } else if (peek() == '/' && peek(1) == '/') {
                const auto end = m_source.indexOf('\n', m_position + 2);
                m_position = end < 0 ? m_source.size() : end;
            } else if (peek() == '/' && peek(1) == '*') {
                const int openLine = m_line;
                m_position += 2;
                while (m_position < m_source.size() && !(peek() == '*' && peek(1) == '/')) {
                    if (peek() == '\n')
                        nextLine();
                    else
                        ++m_position;
                }
                if (m_position == m_source.size())
                    fail(openLine, QStringLiteral("Незакрытый комментарий."));
                m_position += 2;
            } else {
                break;
            }
        }
    }

    QString directiveLine() {
        const auto start = m_position;
        const auto end = m_source.indexOf('\n', start);
        m_position = end < 0 ? m_source.size() : end;
        const auto line = m_source.mid(start, m_position - start);
        if (end >= 0)
            nextLine();
        return line.trimmed();
    }

    void skipGeneratedPorts(int openingLine) {
        static const QRegularExpression define(
            QStringLiteral(R"(^#\s*define\s+EV3_STUDIO_PORT_DECLARATIONS\s*(?://.*)?$)"));
        static const QRegularExpression declaration(QStringLiteral(
            R"(^inline\s+constexpr\s+(?:MotorPort\s+\w+\s*=\s*[A-D]|SensorPort\s+\w+\s*=\s*S[1-4])\s*;\s*(?://.*)?$)"));
        static const QRegularExpression close(QStringLiteral(R"(^#\s*endif\s*(?://.*)?$)"));
        if (!m_tokens.isEmpty() || m_seenPortGuard || !define.match(directiveLine()).hasMatch())
            fail(openingLine, QStringLiteral("Нестандартный блок объявлений портов."));
        m_seenPortGuard = true;
        while (m_position < m_source.size()) {
            const int lineNumber = m_line;
            const auto line = directiveLine();
            if (close.match(line).hasMatch())
                return;
            if (!line.isEmpty() && !line.startsWith(QStringLiteral("//")) && !declaration.match(line).hasMatch())
                fail(lineNumber, QStringLiteral("Нестандартное объявление порта."));
        }
        fail(openingLine, QStringLiteral("Незакрытый блок объявлений портов."));
    }

    void readDirective() {
        static const QRegularExpression include(
            QStringLiteral(R"rx(^#\s*include\s+"(?:ev3|blocks_runtime)\.h"\s*(?://.*)?$)rx"));
        static const QRegularExpression portGuard(
            QStringLiteral(R"(^#\s*ifndef\s+EV3_STUDIO_PORT_DECLARATIONS\s*(?://.*)?$)"));
        static const QRegularExpression lineInfo(
            QStringLiteral(R"rx(^#\s*line\s+([1-9][0-9]{0,8})(?:\s+"(?:[^"\\]|\\.)*")?\s*(?://.*)?$)rx"));
        static const QRegularExpression pragma(
            QStringLiteral(R"(^#\s*pragma\s+RoboMost\s*(?://.*)?$)"));
        const int originalLine = m_line;
        const auto line = directiveLine();
        if (m_tokens.isEmpty() && include.match(line).hasMatch())
            return;
        if (portGuard.match(line).hasMatch()) {
            skipGeneratedPorts(originalLine);
            return;
        }
        const auto mapping = lineInfo.match(line);
        if (mapping.hasMatch()) {
            m_line = mapping.captured(1).toInt();
            return;
        }
        if (pragma.match(line).hasMatch())
            return;
        fail(originalLine, QStringLiteral("Директива препроцессора требует ARM C++."));
    }

    Token readNumber() {
        static const QRegularExpression literal(QStringLiteral(
            R"((?:0[xX][0-9a-fA-F]+|0[bB][01]+|(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?[fF]?))"));
        const auto match = literal.match(m_source, m_position);
        if (match.capturedStart() != m_position)
            fail(m_line, QStringLiteral("Не удалось прочитать число."));
        QString number = match.captured(0);
        m_position += number.size();
        if (identifierPart(peek()) || peek() == '.' || peek() == '\'' ||
            ((peek() == '+' || peek() == '-') && number.endsWith('e', Qt::CaseInsensitive)))
            fail(m_line, QStringLiteral("Формат числа требует ARM C++."));

        const bool hex = number.startsWith(QStringLiteral("0x"), Qt::CaseInsensitive);
        const bool binary = number.startsWith(QStringLiteral("0b"), Qt::CaseInsensitive);
        const bool real = !hex && !binary && (number.contains('.') || number.contains('e', Qt::CaseInsensitive));
        if (real) {
            const bool singlePrecision = number.endsWith('f', Qt::CaseInsensitive);
            const auto digits = singlePrecision ? number.chopped(1) : number;
            bool ok = false;
            const auto value = digits.toDouble(&ok);
            if (!ok || !std::isfinite(value))
                fail(m_line, QStringLiteral("Число выходит за пределы быстрой сборки EV3."));
        } else {
            const int base = hex ? 16 : binary ? 2 : number.startsWith('0') ? 8 : 10;
            bool ok = false;
            const auto value = (hex || binary ? number.mid(2) : number).toULongLong(&ok, base);
            if (!ok || value > std::numeric_limits<qint32>::max())
                fail(m_line, QStringLiteral("Формат целого числа требует ARM C++."));
            number = QString::number(value);
        }
        return {Token::Number, number, m_line};
    }

    Token readString() {
        ++m_position;
        QString value;
        while (m_position < m_source.size()) {
            auto ch = peek();
            ++m_position;
            if (ch == '"')
                return {Token::String, value, m_line};
            if (ch.isNull() || ch == '\r' || ch == '\n')
                fail(m_line, QStringLiteral("Незакрытая строка."));
            if (ch == '\\') {
                const auto escaped = peek();
                ++m_position;
                switch (escaped.unicode()) {
                case 'n': ch = '\n'; break;
                case 'r': ch = '\r'; break;
                case 't': ch = '\t'; break;
                case '\\': ch = '\\'; break;
                case '"': ch = '"'; break;
                default: fail(m_line, QStringLiteral("Экранирование строки требует ARM C++."));
                }
            }
            value += ch;
        }
        fail(m_line, QStringLiteral("Незакрытая строка."));
    }

    Token readToken() {
        if (identifierStart(peek())) {
            const auto start = m_position++;
            while (identifierPart(peek()))
                ++m_position;
            const auto name = m_source.mid(start, m_position - start);
            return {Token::Identifier, name, m_line};
        }
        if (isDigit(peek()) || (peek() == '.' && isDigit(peek(1))))
            return readNumber();
        if (peek() == '"')
            return readString();

        static const QSet<QString> symbols{QStringLiteral("::"), QStringLiteral("++"), QStringLiteral("--"),
                                           QStringLiteral("=="), QStringLiteral("!="), QStringLiteral("<="),
                                           QStringLiteral(">="), QStringLiteral("&&"), QStringLiteral("||"),
                                           QStringLiteral("<<"), QStringLiteral(">>"), QStringLiteral("+="),
                                           QStringLiteral("-="), QStringLiteral("*="), QStringLiteral("/="),
                                           QStringLiteral("%="), QStringLiteral("&="), QStringLiteral("|="),
                                           QStringLiteral("^="), QStringLiteral("<<="), QStringLiteral(">>=")};
        for (const int length : {3, 2}) {
            const auto symbol = m_source.mid(m_position, length);
            if (symbol.size() == length && symbols.contains(symbol)) {
                m_position += length;
                return {Token::Symbol, symbol, m_line};
            }
        }
        const auto ch = peek();
        if (!QStringLiteral("{}();,.=+-*/%<>&|^~!?:").contains(ch) && !(m_visual && (ch == '[' || ch == ']')))
            fail(m_line, QStringLiteral("Конструкция требует ARM C++."));
        ++m_position;
        return {Token::Symbol, QString(ch), m_line};
    }

    const QString &m_source;
    QList<Token> m_tokens;
    qsizetype m_position = 0;
    int m_line = 1;
    bool m_atLineStart = true;
    bool m_seenPortGuard = false;
    bool m_visual;
};

bool isType(const QString &word) {
    static const QSet<QString> types{QStringLiteral("bool"), QStringLiteral("int"), QStringLiteral("double"),
                                     QStringLiteral("float"), QStringLiteral("auto"), QStringLiteral("MotorPort"),
                                     QStringLiteral("SensorPort"), QStringLiteral("ColorID"),
                                     QStringLiteral("LEDColor"), QStringLiteral("BrickButton"),
                                     QStringLiteral("ColorSensorMode")};
    return types.contains(word);
}

bool reserved(const QString &word) {
    static const QSet<QString> keywords = [] {
        const auto words = QStringLiteral(
            "alignas alignof and and_eq asm auto bitand bitor bool break case catch char char16_t char32_t "
            "class compl const constexpr const_cast continue decltype default delete do double dynamic_cast "
            "else enum explicit export extern false float for friend goto if inline int long mutable namespace "
            "new noexcept not not_eq nullptr operator or or_eq private protected public register "
            "reinterpret_cast return short signed sizeof static static_assert static_cast struct switch template "
            "this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile "
            "wchar_t while xor xor_eq").split(' ');
        return QSet<QString>(words.cbegin(), words.cend());
    }();
    return keywords.contains(word);
}

int precedence(const QString &op) {
    if (op == "||" || op == "or") return 1;
    if (op == "&&" || op == "and") return 2;
    if (op == "|" || op == "bitor") return 3;
    if (op == "^" || op == "xor") return 4;
    if (op == "&" || op == "bitand") return 5;
    if (op == "==" || op == "!=" || op == "not_eq") return 6;
    if (op == "<" || op == "<=" || op == ">" || op == ">=") return 7;
    if (op == "<<" || op == ">>") return 8;
    if (op == "+" || op == "-") return 9;
    if (op == "*" || op == "/" || op == "%") return 10;
    return 0;
}

QString canonicalOperator(const QString &op) {
    if (op == "and") return QStringLiteral("&&");
    if (op == "or") return QStringLiteral("||");
    if (op == "not") return QStringLiteral("!");
    if (op == "compl") return QStringLiteral("~");
    if (op == "not_eq") return QStringLiteral("!=");
    if (op == "bitand") return QStringLiteral("&");
    if (op == "bitor") return QStringLiteral("|");
    if (op == "xor") return QStringLiteral("^");
    return op;
}

bool constantExpression(const Expression &expression) {
    switch (expression.kind) {
    case ExpressionKind::Number:
    case ExpressionKind::Boolean:
        return true;
    case ExpressionKind::Unary:
        return (expression.text == "+" || expression.text == "-") &&
                constantExpression(expression.operands.first());
    default:
        return false;
    }
}

class Parser {
public:
    explicit Parser(QList<Token> tokens, bool visual = false) : m_tokens(std::move(tokens)), m_visual(visual) {}

    Program program() {
        Program result;
        bool hasMain = false;
        while (current().kind != Token::End) {
            if (accept(";"))
                continue;
            if (m_visual && at("class") && at("rm_ForRange", 1)) {
                m_position += 2;
                expect("{");
                int braces = 1;
                while (braces && current().kind != Token::End) {
                    if (at("{")) ++braces;
                    if (at("}")) --braces;
                    ++m_position;
                }
                expect(";");
            } else if (at("int") && at("main", 1) && at("(", 2)) {
                if (hasMain)
                    reject(QStringLiteral("Повторное определение main()."));
                m_position += 3;
                accept("void");
                expect(")");
                result.main = block();
                hasMain = true;
            } else if (m_visual && typeAt() && at("(", typeWidth() + 1)) {
                const auto type = takeType();
                const auto name = identifier();
                expect("(");
                Function function;
                function.type = type;
                if (!at(")")) {
                    do {
                        Statement parameter;
                        parameter.type = takeType();
                        parameter.name = identifier();
                        function.parameters.append(parameter);
                    } while (accept(","));
                }
                expect(")");
                if (!accept(";")) result.functions.insert(name, Function{type, function.parameters, block()});
            } else {
                // Bindings compiled for main must match C++ visibility and initialization order.
                if (hasMain || !isDeclaration())
                    reject(QStringLiteral("Конструкция вне main() требует ARM C++."));
                result.globals.append(declarations());
                expect(";");
            }
        }
        if (!hasMain)
            reject(QStringLiteral("Не найдена функция int main()."));
        return result;
    }

private:
    class Recursion {
    public:
        explicit Recursion(Parser &parser) : m_parser(parser) {
            if (++m_parser.m_depth > maxDepth)
                m_parser.reject(QStringLiteral("Слишком большая вложенность программы."));
        }
        ~Recursion() { --m_parser.m_depth; }
    private:
        Parser &m_parser;
    };

    const Token &current(qsizetype offset = 0) const {
        return m_tokens.at(qMin<qsizetype>(m_position + offset, m_tokens.size() - 1));
    }

    bool at(const char *text, qsizetype offset = 0) const {
        const auto &token = current(offset);
        return (token.kind == Token::Symbol || token.kind == Token::Identifier) && token.text == QLatin1String(text);
    }

    bool accept(const char *text) {
        if (!at(text))
            return false;
        ++m_position;
        return true;
    }

    void expect(const char *text) {
        if (!accept(text))
            reject(QStringLiteral("Ожидалось «%1».").arg(QLatin1String(text)));
    }

    [[noreturn]] void reject(const QString &message) const {
        fail(current().line, message);
    }

    QString identifier() {
        if (current().kind != Token::Identifier || reserved(current().text))
            reject(QStringLiteral("Ожидалось имя переменной или команды."));
        return m_tokens.at(m_position++).text;
    }

    bool isDeclaration() const {
        return at("const") || at("constexpr") || at("inline") || typeAt();
    }

    bool typeAt(qsizetype offset = 0) const {
        if (current(offset).kind != Token::Identifier) return false;
        if (isType(current(offset).text)) return true;
        return m_visual && (at("void", offset) ||
            (at("std", offset) && at("::", offset + 1) && at("string", offset + 2)) ||
            (at("RoboMost", offset) && at("::", offset + 1) &&
                (at("Variable", offset + 2) || at("Value", offset + 2))));
    }

    int typeWidth() const {
        return m_visual && (at("std") || at("RoboMost")) ? 3 : 1;
    }

    QString takeType() {
        if (!typeAt()) reject(QStringLiteral("Тип переменной требует ARM C++."));
        auto type = current().text;
        const auto width = typeWidth();
        if (width == 3) type += "::" + current(2).text;
        m_position += width;
        return type;
    }

    QList<Statement> block() {
        Recursion guard(*this);
        expect("{");
        QList<Statement> result;
        while (!accept("}"))
            result.append(statement());
        return result;
    }

    QList<Statement> declarations() {
        const bool inlined = accept("inline");
        const bool constexprValue = accept("constexpr");
        const bool leadingConst = !constexprValue && accept("const");
        if (inlined && (!constexprValue || m_depth != 0))
            reject(QStringLiteral("Объявление inline требует ARM C++."));
        const auto type = takeType();
        const bool trailingConst = !leadingConst && !constexprValue && accept("const");

        QList<Statement> result;
        do {
            Statement statement;
            statement.kind = StatementKind::Declare;
            statement.name = identifier();
            statement.type = type;
            statement.constant = leadingConst || trailingConst || constexprValue;
            if (accept("=")) {
                statement.expression = expression();
            } else if (accept("{")) {
                if (m_visual && !at("}")) {
                    statement.expression = expression();
                    expect("}");
                    result.append(std::move(statement));
                    continue;
                }
                expect("}");
                // C++ value-initialization of these scalar types gives zero.
                if (type == "auto")
                    reject(QStringLiteral("Для auto нужно начальное значение."));
                // Keep enum value initialization on the full compiler.
                if (type != "int" && type != "double" && type != "float" && type != "bool")
                    reject(QStringLiteral("Инициализация перечисления требует ARM C++."));
                statement.expression = {ExpressionKind::Number, QStringLiteral("0"), {}};
            } else if (statement.constant || type == "auto") {
                reject(QStringLiteral("Для объявления нужно начальное значение."));
            } else if (at("(")) {
                reject(QStringLiteral("Объявление функции или прямая инициализация требует ARM C++."));
            }
            if (constexprValue && !constantExpression(statement.expression))
                reject(QStringLiteral("Константа constexpr требует ARM C++."));
            result.append(std::move(statement));
        } while (accept(","));
        return result;
    }

    QList<Statement> statement() {
        Recursion guard(*this);
        if (accept(";"))
            return {};
        Statement result;
        if (at("{")) {
            result.kind = StatementKind::Block;
            result.body = block();
        } else if (accept("if")) {
            result.kind = StatementKind::If;
            result.expression = condition();
            result.body = statement();
            if (accept("else"))
                result.otherwise = statement();
        } else if (accept("while")) {
            result.kind = StatementKind::While;
            result.expression = condition();
            result.body = statement();
        } else if (accept("do")) {
            result.kind = StatementKind::DoWhile;
            result.body = statement();
            expect("while");
            result.expression = condition();
            expect(";");
        } else if (accept("for")) {
            result = forLoop();
        } else if (m_visual && accept("switch")) {
            return visualSwitch();
        } else if (accept("return")) {
            result.kind = StatementKind::Return;
            if (!m_visual || !at(";")) result.expression = expression();
            expect(";");
        } else if (m_visual && accept("throw")) {
            const auto failure = expression();
            expect(";");
            if (failure.kind != ExpressionKind::Call || failure.text != "std::invalid_argument")
                reject(QStringLiteral("Обработка исключений требует C++."));
            result.kind = StatementKind::Return;
            result.expression = makeExpression(ExpressionKind::Number, "0");
        } else if (at("break") || at("continue")) {
            result.kind = accept("break") ? StatementKind::Break : StatementKind::Continue;
            if (result.kind == StatementKind::Continue)
                expect("continue");
            expect(";");
        } else if (isDeclaration() && !at("(", 1)) {
            auto result = declarations();
            expect(";");
            return result;
        } else {
            result = assignmentOrExpression();
            expect(";");
        }
        return {std::move(result)};
    }

    Statement forLoop() {
        Statement result;
        result.kind = StatementKind::For;
        expect("(");
        if (m_visual && accept("rm_ForRange")) {
            const auto range = identifier();
            expect("(");
            QList<Expression> bounds;
            do { bounds.append(expression()); } while (accept(","));
            expect(")");
            expect(";");
            const auto advance = expression();
            expect(";");
            expect(")");
            auto lines = block();
            if (bounds.size() != 3 || advance.text != "Visual::advance" || advance.operands.size() != 1 ||
                advance.operands[0].text != range || lines.isEmpty() || lines[0].kind != StatementKind::Declare ||
                lines[0].expression.text != "Visual::value" || lines[0].expression.operands.size() != 1 ||
                lines[0].expression.operands[0].text != range)
                reject(QStringLiteral("Границы цикла требуют C++."));
            result.type = QStringLiteral("Visual::range");
            result.name = lines.takeFirst().name;
            result.expression = makeExpression(ExpressionKind::Call, {}, bounds);
            result.body = std::move(lines);
            return result;
        }
        if (!at(";"))
            result.setup = isDeclaration() && !at("(", 1) ? declarations() : sequence();
        expect(";");
        if (!at(";"))
            result.expression = expression();
        expect(";");
        if (!at(")"))
            result.update = sequence();
        expect(")");
        result.body = statement();
        return result;
    }

    QList<Statement> visualSwitch() {
        const auto selector = condition();
        if (selector.kind != ExpressionKind::Name) reject(QStringLiteral("Выражение switch требует C++."));
        expect("{");
        QList<Statement> cases;
        while (accept("case")) {
            const auto key = expression();
            if (!constantExpression(key)) reject(QStringLiteral("Метка switch требует C++."));
            expect(":");
            auto lines = block();
            if (!lines.isEmpty() && lines.last().kind == StatementKind::Break) {
                lines.removeLast();
            } else if (lines.isEmpty() || lines.last().kind != StatementKind::Return) {
                reject(QStringLiteral("Переход между ветвями switch требует C++."));
            }
            Statement item;
            item.kind = StatementKind::If;
            item.expression = makeExpression(ExpressionKind::Binary, "==", {selector, key});
            item.body = std::move(lines);
            cases.append(std::move(item));
        }
        expect("default");
        expect(":");
        expect("throw");
        auto failure = expression();
        expect(";");
        expect("}");
        if (cases.isEmpty() || failure.text != "std::logic_error")
            reject(QStringLiteral("Ветка default требует C++."));
        Statement end;
        end.kind = StatementKind::Return;
        end.expression = makeExpression(ExpressionKind::Number, "0");
        cases.last().otherwise = {end};
        while (cases.size() > 1) {
            const auto item = cases.takeLast();
            cases.last().otherwise = {item};
        }
        return cases;
    }

    QList<Statement> sequence() {
        QList<Statement> result;
        do {
            result.append(assignmentOrExpression());
        } while (accept(","));
        return result;
    }

    Statement assignmentOrExpression() {
        static const QSet<QString> assignments{QStringLiteral("="), QStringLiteral("+="), QStringLiteral("-="),
                                               QStringLiteral("*="), QStringLiteral("/="), QStringLiteral("%="),
                                               QStringLiteral("&="), QStringLiteral("|="), QStringLiteral("^="),
                                               QStringLiteral("<<="), QStringLiteral(">>=")};
        Statement result;
        const bool prefix = at("++") || at("--");
        QString op;
        Expression operand;
        if (prefix) {
            op = m_tokens.at(m_position++).text;
            operand = expression();
        } else {
            operand = expression();
            if (at("++") || at("--") || (current().kind == Token::Symbol && assignments.contains(current().text)))
                op = m_tokens.at(m_position++).text;
        }
        if (op.isEmpty()) {
            result.kind = StatementKind::Expression;
            result.expression = std::move(operand);
            return result;
        }
        if (operand.kind != ExpressionKind::Name)
            reject(QStringLiteral("Ожидалась переменная слева от присваивания."));
        result.kind = StatementKind::Assign;
        result.name = operand.text;
        if (op == "++" || op == "--") {
            result.type = op == "++" ? QStringLiteral("+=") : QStringLiteral("-=");
            result.expression = {ExpressionKind::Number, QStringLiteral("1"), {}};
        } else {
            result.type = op;
            result.expression = expression();
        }
        return result;
    }

    Expression condition() {
        expect("(");
        auto value = expression();
        expect(")");
        return value;
    }

    Expression expression() {
        m_expressionNodes = 0;
        return conditional();
    }

    Expression makeExpression(ExpressionKind kind, const QString &text, QList<Expression> operands = {}) {
        if (++m_expressionNodes > maxExpressionNodes)
            reject(QStringLiteral("Слишком сложное выражение."));
        return {kind, text, std::move(operands)};
    }

    Expression conditional() {
        Recursion guard(*this);
        auto value = binary(1);
        if (!accept("?"))
            return value;
        auto yes = conditional();
        expect(":");
        auto no = conditional();
        return makeExpression(ExpressionKind::Conditional, {}, {std::move(value), std::move(yes), std::move(no)});
    }

    Expression binary(int minimum) {
        Recursion guard(*this);
        auto value = unary();
        while (current().kind == Token::Symbol || current().kind == Token::Identifier) {
            const int priority = precedence(current().text);
            if (priority < minimum)
                break;
            const auto op = canonicalOperator(m_tokens.at(m_position++).text);
            auto right = binary(priority + 1);
            value = makeExpression(ExpressionKind::Binary, op, {std::move(value), std::move(right)});
        }
        return value;
    }

    Expression unary() {
        Recursion guard(*this);
        if (at("+") || at("-") || at("!") || at("~") || at("not") || at("compl")) {
            const auto op = canonicalOperator(m_tokens.at(m_position++).text);
            return makeExpression(ExpressionKind::Unary, op, {unary()});
        }
        if (accept("static_cast")) {
            expect("<");
            const auto type = current().text;
            if (!typeAt() || type == "auto")
                reject(QStringLiteral("Тип преобразования требует ARM C++."));
            ++m_position;
            expect(">");
            expect("(");
            auto value = conditional();
            expect(")");
            return makeExpression(ExpressionKind::Cast, type, {std::move(value)});
        }
        if (at("(") && typeAt(1) && current(1).text != "auto" && at(")", 2)) {
            const auto type = current(1).text;
            m_position += 3;
            return makeExpression(ExpressionKind::Cast, type, {unary()});
        }
        return primary();
    }

    Expression primary() {
        if (accept("(")) {
            auto value = conditional();
            expect(")");
            return value;
        }
        if (at("true") || at("false"))
            return makeExpression(ExpressionKind::Boolean, m_tokens.at(m_position++).text);
        if (current().kind == Token::Number)
            return makeExpression(ExpressionKind::Number, m_tokens.at(m_position++).text);
        if (current().kind == Token::String) {
            QString value;
            do {
                value += m_tokens.at(m_position++).text;
            } while (current().kind == Token::String);
            return makeExpression(ExpressionKind::String, value);
        }
        if (typeAt() && current().text != "auto" && at("(", 1)) {
            const auto type = m_tokens.at(m_position++).text;
            expect("(");
            auto value = conditional();
            expect(")");
            return makeExpression(ExpressionKind::Cast, type, {std::move(value)});
        }

        const bool absolute = accept("::");
        auto name = identifier();
        while (accept("::"))
            name += QStringLiteral("::") + identifier();
        if (absolute)
            name.prepend(QStringLiteral("::"));
        QList<Expression> arguments;
        if (m_visual && accept(".")) {
            arguments.append(makeExpression(ExpressionKind::Name, name));
            const auto member = identifier();
            name = QStringLiteral("Visual::") + member;
            if (!at("(")) reject(QStringLiteral("Поле C++ требует C++."));
        }
        if (!accept("("))
            return makeExpression(ExpressionKind::Name, name);
        if (!at(")")) {
            do {
                arguments.append(conditional());
            } while (accept(","));
        }
        expect(")");
        return makeExpression(ExpressionKind::Call, name, std::move(arguments));
    }

    QList<Token> m_tokens;
    qsizetype m_position = 0;
    int m_depth = 0;
    int m_expressionNodes = 0;
    bool m_visual;
};

} // namespace

bool parse(const QString &source, Program *program, QString *reason) {
    try {
        if (source.size() > maxSourceSize)
            fail(1, QStringLiteral("Исходный текст слишком велик для быстрой сборки EV3."));
        static const QRegularExpression continuedLine(QStringLiteral(R"(\\[ \t\f\v]*\r?\n)"));
        if (continuedLine.match(source).hasMatch())
            fail(1, QStringLiteral("Продолжение строки обратной косой чертой требует ARM C++."));
        *program = Parser(Lexer(source).tokens()).program();
    } catch (const SyntaxError &error) {
        if (reason)
            *reason = error.reason;
        return false;
    }
    if (reason)
        reason->clear();
    return true;
}

bool parseVisualSource(const QString &source, Program *program, QString *reason) {
    try {
        if (source.size() > maxSourceSize)
            fail(1, QStringLiteral("Сгенерированная программа слишком велика."));
        *program = Parser(Lexer(source, true).tokens(), true).program();
        return true;
    } catch (const SyntaxError &error) {
        if (reason) *reason = error.reason;
        return false;
    }
}

} // namespace EV3VmSyntax
