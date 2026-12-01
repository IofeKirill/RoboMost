#include "TaskSyntax.h"

#include <QSet>
#include <QVector>
#include <algorithm>
#include <functional>

namespace studio {
namespace {
struct Token {
    QString text;
    int at = 0, length = 0, line = 1;
    bool word = false;
};
struct Edit { int at, length; QString text; };
struct Scan { QVector<Token> tokens; QString error; int errorLine = 1; };
bool identStart(QChar c) { return c.isLetter() || c == '_'; }
bool identPart(QChar c) { return c.isLetterOrNumber() || c == '_'; }
QString diagnostic(const QString &filename, int line, const QString &message) {
    return QString("%1:%2:1: error: %3").arg(filename).arg(line).arg(message);
}
QString quote(QString value) {
    value.replace('\\', "\\\\");
    value.replace('"', "\\\"");
    value.replace('\n', "\\n");
    value.replace('\r', "\\r");
    return '"' + value + '"';
}
Scan scan(const QString &source) {
    Scan out;
    int line = 1;
    bool lineStart = true;
    const int size = source.size();
    auto advance = [&](int from, int to) {
        for (int n = from; n < to; ++n) {
            if (source[n] == '\n') { ++line; lineStart = true; }
            else if (!source[n].isSpace()) lineStart = false;
        }
    };
    for (int i = 0; i < size;) {
        const int start = i, firstLine = line;
        const QChar c = source[i];
        if (c.isSpace()) { advance(i, i + 1); ++i; continue; }
        // Never edit macro definitions or directive operands. Continuations are
        // part of a directive, even when their following line resembles C++.
        if (c == '#' && lineStart) {
            do {
                int end = source.indexOf('\n', i);
                if (end < 0) end = size;
                int last = end - 1;
                if (last >= i && source[last] == '\r') --last;
                const bool more = last >= i && source[last] == '\\';
                advance(i, end < size ? end + 1 : end);
                i = end < size ? end + 1 : end;
                if (!more) break;
            } while (i < size);
            continue;
        }
        if (source.mid(i, 2) == "//") {
            int end = source.indexOf('\n', i);
            if (end < 0) end = size;
            // A backslash also splices lines before a // comment is tokenized.
            while (end < size) {
                int last = end - 1;
                if (last >= i && source[last] == '\r') --last;
                if (last < i || source[last] != '\\') break;
                const int next = source.indexOf('\n', end + 1);
                end = next < 0 ? size : next;
            }
            advance(i, end); i = end; continue;
        }
        if (source.mid(i, 2) == "/*") {
            const int end = source.indexOf("*/", i + 2);
            if (end < 0) { out.error = "Не закрыт комментарий."; out.errorLine = firstLine; return out; }
            const bool wasStart = lineStart;
            advance(i, end + 2);
            // Comments are whitespace, including before a preprocessor #.
            if (wasStart || source.mid(i, end + 2 - i).contains('\n')) lineStart = true;
            i = end + 2; continue;
        }
        // C++ digit separators are part of a number, not character literals.
        // Keep pp-numbers together, including hexadecimal floating exponents.
        if (c.isDigit() || (c == '.' && i + 1 < size && source[i + 1].isDigit())) {
            ++i;
            while (i < size) {
                const QChar value = source[i];
                if (value.isLetterOrNumber() || value == '_' || value == '.' || value == '\'') {
                    ++i;
                } else if ((value == '+' || value == '-') && i > start &&
                           QString("eEpP").contains(source[i - 1])) {
                    ++i;
                } else break;
            }
            out.tokens.append({source.mid(start, i - start), start, i - start, firstLine, false});
            lineStart = false;
            continue;
        }
        int literal = i;
        if (source.mid(i, 2) == "u8") literal += 2;
        else if (c == 'u' || c == 'U' || c == 'L') ++literal;
        const bool raw = literal + 1 < size && source[literal] == 'R' && source[literal + 1] == '"';
        if (raw) {
            const int open = source.indexOf('(', literal + 2);
            if (open < 0 || open - literal - 2 > 16) {
                out.error = "Некорректный разделитель сырой строки C++."; out.errorLine = firstLine; return out;
            }
            const QString delimiter = source.mid(literal + 2, open - literal - 2);
            for (QChar d : delimiter) if (d.isSpace() || d == '\\' || d == ')' || d == '(') {
                out.error = "Некорректный разделитель сырой строки C++."; out.errorLine = firstLine; return out;
            }
            const QString ending = ')' + delimiter + '"';
            const int close = source.indexOf(ending, open + 1);
            if (close < 0) { out.error = "Не закрыта сырая строка C++."; out.errorLine = firstLine; return out; }
            i = close + ending.size();
            advance(start, i);
            out.tokens.append({QString(), start, i - start, firstLine, false});
            continue;
        }
        if (literal < size && (source[literal] == '"' || source[literal] == '\'')) {
            const QChar ending = source[literal];
            i = literal + 1;
            bool closed = false;
            while (i < size) {
                if (source[i] == '\\') { i = std::min(i + 2, size); continue; }
                if (source[i++] == ending) { closed = true; break; }
            }
            if (!closed) { out.error = "Не закрыта строка или символьная константа C++."; out.errorLine = firstLine; return out; }
            advance(start, i);
            out.tokens.append({QString(), start, i - start, firstLine, false});
            continue;
        }
        if (c.isDigit() || (c == '.' && i + 1 < size && source[i + 1].isDigit())) {
            // In particular, a digit separator is not the beginning of a
            // character literal. Keep preprocessing numbers as opaque tokens.
            ++i;
            while (i < size) {
                const QChar previous = source[i - 1], next = source[i];
                if (identPart(next) || next == '.' || next == '\'' ||
                    ((next == '+' || next == '-') && (previous == 'e' || previous == 'E' || previous == 'p' || previous == 'P'))) ++i;
                else break;
            }
            out.tokens.append({QString(), start, i - start, line, false});
        } else if (identStart(c)) {
            while (i < size && identPart(source[i])) ++i;
            out.tokens.append({source.mid(start, i - start), start, i - start, line, true});
        } else {
            // Keep C++ qualification/member operators intact for recognition.
            const QString pair = source.mid(i, 2);
            if (pair == "::" || pair == "->" || pair == "[[" || pair == "]]") i += 2;
            else ++i;
            out.tokens.append({source.mid(start, i - start), start, i - start, line, false});
        }
        lineStart = false;
        if (out.tokens.size() > 300000) { out.error = "Программа слишком большая для обработки задач."; out.errorLine = line; return out; }
    }
    return out;
}

class Statements {
  public:
    explicit Statements(const QVector<Token> &tokens) : t(tokens), match(tokens.size(), -1) {
        QVector<int> stack;
        for (int i = 0; i < t.size(); ++i) {
            const QString text = t[i].text;
            if (text == "(" || text == "{" || text == "[" || text == "[[") stack.append(i);
            else if (text == ")" || text == "}" || text == "]" || text == "]]") {
                if (stack.isEmpty()) continue;
                const int open = stack.last();
                const QString expected = t[open].text == "(" ? ")" : t[open].text == "{" ? "}" : t[open].text == "[[" ? "]]" : "]";
                if (text != expected) continue;
                stack.removeLast(); match[open] = i; match[i] = open;
            }
        }
    }
    int afterGroup(int i) const {
        return i >= 0 && i < match.size() && match[i] > i ? match[i] + 1 : -1;
    }
    int end(int i, int depth = 0) const {
        if (i < 0 || i >= t.size() || depth > 512) return -1;
        while (i < t.size() && t[i].text == "[[") { i = afterGroup(i); if (i < 0) return -1; }
        if (i >= t.size()) return -1;
        if (t[i].text == "{") return afterGroup(i);
        if (t[i].text == "if") {
            ++i;
            if (i < t.size() && t[i].text == "constexpr") ++i;
            if (i >= t.size() || t[i].text != "(") return -1;
            i = afterGroup(i);
            i = end(i, depth + 1);
            if (i >= 0 && i < t.size() && t[i].text == "else") i = end(i + 1, depth + 1);
            return i;
        }
        if (t[i].text == "for" || t[i].text == "while" || t[i].text == "switch") {
            if (i + 1 >= t.size() || t[i + 1].text != "(") return -1;
            return end(afterGroup(i + 1), depth + 1);
        }
        if (t[i].text == "do") {
            i = end(i + 1, depth + 1);
            if (i < 0 || i + 1 >= t.size() || t[i].text != "while" || t[i + 1].text != "(") return -1;
            i = afterGroup(i + 1);
            return i >= 0 && i < t.size() && t[i].text == ";" ? i + 1 : -1;
        }
        if (t[i].text == "try") {
            i = end(i + 1, depth + 1);
            while (i >= 0 && i + 1 < t.size() && t[i].text == "catch" && t[i + 1].text == "(")
                i = end(afterGroup(i + 1), depth + 1);
            return i;
        }
        if (i + 1 < t.size() && t[i].word && t[i + 1].text == ":") return end(i + 2, depth + 1);
        for (; i < t.size(); ++i) {
            if (t[i].text == ";") return i + 1;
            if (t[i].text == "}") return -1;
            if (t[i].text == "(" || t[i].text == "{" || t[i].text == "[" || t[i].text == "[[") {
                const int next = afterGroup(i);
                if (next < 0) return -1;
                i = next - 1;
            }
        }
        return -1;
    }
    const QVector<Token> &t;
    QVector<int> match;
};
} // namespace

QString TaskSyntax::prepareText(const QString &source, const QString &filename, QString *error) {
    if (error) error->clear();
    auto fail = [&](int line, const QString &message) -> QString {
        if (error) *error = diagnostic(filename, line, message);
        return {};
    };
    const Scan lexical = scan(source);
    if (!lexical.error.isEmpty()) return fail(lexical.errorLine, lexical.error);
    const auto &tokens = lexical.tokens;
    Statements statements(tokens);
    QVector<Edit> edits;
    QVector<QString> declarations;
    bool enabled = false;
    int braces = 0;
    auto member = [&](int i) {
        return i > 0 && (tokens[i - 1].text == "." || tokens[i - 1].text == "->" || tokens[i - 1].text == "::");
    };
    for (int i = 0; i < tokens.size(); ++i) {
        const auto &t = tokens[i];
        if (t.text == "{") ++braces;
        else if (t.text == "}") --braces;
        if ((t.text == "startTask" || t.text == "stopTask" || t.text == "waitTask" || t.text == "taskRunning") &&
            !member(i) && i + 3 < tokens.size() && tokens[i + 1].text == "(" &&
            tokens[i + 2].word && tokens[i + 3].text == ")") {
            // A declaration such as `int startTask(int)` is unrelated C++.
            // Student named calls take a task identifier, rather than a type,
            // and appear in an expression instead of after a return type.
            const QString previous = i > 0 ? tokens[i - 1].text : QString();
            if (i == 0 || !tokens[i - 1].word || previous == "return" || previous == "co_return")
                enabled = true;
        }
        if (t.text != "task" || member(i) || i + 2 >= tokens.size() || !tokens[i + 1].word || tokens[i + 2].text != "(") continue;
        enabled = true;
        if (braces != 0) return fail(t.line, "Объявляй task имя() на уровне файла, вне функций, классов и пространств имён.");
        const int close = statements.match[i + 2];
        if (close < 0) return fail(t.line, "Не закрыты скобки объявления task имя().");
        if (close != i + 3) return fail(t.line, "Задачи объявляются без параметров: task имя().");
        if (close + 1 >= tokens.size() || tokens[close + 1].text != "{")
            return fail(t.line, "После task имя() нужно тело { ... }; прототипы и модификаторы задач не поддерживаются.");
        const int bodyEnd = statements.match[close + 1];
        if (bodyEnd < 0) return fail(t.line, "Не закрыто тело задачи.");
        const QString name = tokens[i + 1].text;
        edits.append({t.at, t.length, name == "main" ? "int" : "void"});
        declarations.append((name == "main" ? QString("int ") : QString("void ")) + name + "();");
        if (name == "main") edits.append({tokens[bodyEnd].at, 0, " return 0; "});
    }
    // Ordinary legacy C++ does not need instrumentation and must not acquire
    // restrictions from the intentionally small task-extension statement parser.
    if (!enabled) return source.isNull() ? QString("") : source;

    QSet<int> doConditions;
    for (int i = 0; i < tokens.size(); ++i) {
        if (tokens[i].text != "do") continue;
        const int end = statements.end(i + 1);
        if (end >= 0 && end < tokens.size() && tokens[end].text == "while") doConditions.insert(end);
    }
    const QString check = "::ev3studio::detail::CheckCancelled();";
    for (int i = 0; i < tokens.size(); ++i) {
        const QString word = tokens[i].text;
        if ((word != "while" && word != "for" && word != "do") || member(i) || doConditions.contains(i)) continue;
        int body = i + 1;
        if (word != "do") {
            if (body >= tokens.size() || tokens[body].text != "(") continue;
            body = statements.afterGroup(body);
        }
        if (body < 0 || body >= tokens.size()) return fail(tokens[i].line, "Не удалось разобрать тело цикла для безопасной остановки задачи.");
        if (tokens[body].text == "{") {
            edits.append({tokens[body].at + 1, 0, check});
        } else {
            const int end = statements.end(body);
            if (end <= body) return fail(tokens[i].line, "Не удалось разобрать цикл для остановки задачи. Используй обычный цикл C++ с телом { ... }.");
            edits.append({tokens[body].at, 0, "{" + check});
            edits.append({tokens[end - 1].at + tokens[end - 1].length, 0, "}"});
        }
    }
    QString result = source;
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) { return a.at > b.at; });
    for (const auto &edit : edits) result.replace(edit.at, edit.length, edit.text);
    if (!declarations.isEmpty()) {
        declarations.erase(std::unique(declarations.begin(), declarations.end()), declarations.end());
        QString prefix;
        for (const QString &declaration : declarations) prefix += declaration + ' ';
        result = prefix + "\n#line 1 " + quote(filename) + "\n" + result;
    }
    return result.isNull() ? QString("") : result;
}
} // namespace studio
