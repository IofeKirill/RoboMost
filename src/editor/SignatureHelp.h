#pragma once

#include <QHash>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <utility>

namespace studio::signature {

struct Call {
    QString name;
    int open;
    int argument = 0;
    int argumentStart = 0;
    QString keyword;
};

struct Target {
    QString name;
    bool bound = false;
};

using Variants = QList<QStringList>;

inline QString normalized(QString name) {
    static const QRegularExpression spaces(QStringLiteral(R"(\s+)"));
    name.remove(spaces);
    name.replace(QStringLiteral("::"), QStringLiteral("."));
    name.replace(QStringLiteral("->"), QStringLiteral("."));
    return name;
}

inline QString maskLiterals(const QString &source, bool python) {
    QString masked = source;
    const int size = source.size();
    int position = 0;
    while (position < size) {
        const int start = position;
        const QChar character = source.at(position);
        const auto next = position + 1 < size ? source.at(position + 1) : QChar();
        if (character == QLatin1Char('#') ||
            (!python && character == QLatin1Char('/') && next == QLatin1Char('/'))) {
            const int end = source.indexOf(QLatin1Char('\n'), position);
            position = end < 0 ? size : end;
        } else if (!python && character == QLatin1Char('/') && next == QLatin1Char('*')) {
            const int end = source.indexOf(QStringLiteral("*/"), position + 2);
            position = end < 0 ? size : end + 2;
        } else if (character == QLatin1Char('"') || character == QLatin1Char('\'')) {
            const auto quote = QString(python && source.mid(position, 3) == QString(3, character) ? 3 : 1,
                                       character);
            position += quote.size();
            while (position < size) {
                if (source.at(position) == QLatin1Char('\\')) {
                    position += 2;
                } else if (source.mid(position, quote.size()) == quote) {
                    position += quote.size();
                    break;
                } else if (quote.size() == 1 && source.at(position) == QLatin1Char('\n')) {
                    break;
                } else {
                    ++position;
                }
            }
        } else {
            ++position;
            continue;
        }
        for (int i = start; i < qMin(position, size); ++i) {
            if (masked.at(i) != QLatin1Char('\n') && masked.at(i) != QLatin1Char('\r'))
                masked[i] = QLatin1Char(' ');
        }
    }
    return masked;
}

inline QChar closingFor(QChar character) {
    const QString opens = QStringLiteral("([{");
    const QString closes = QStringLiteral(")]}");
    const int index = opens.indexOf(character);
    return index < 0 ? QChar() : closes.at(index);
}

inline int closingAt(const QString &code, int open) {
    const auto close = closingFor(code.at(open));
    int depth = 1;
    for (int i = open + 1; i < code.size(); ++i) {
        if (code.at(i) == code.at(open)) ++depth;
        if (code.at(i) == close && --depth == 0) return i;
    }
    return -1;
}

inline int templateEnd(const QString &code, int open, int limit) {
    if (open == 0 || !code.at(open - 1).isLetterOrNumber()) return -1;
    int depth = 1;
    for (int i = open + 1; i < limit; ++i) {
        const QChar character = code.at(i);
        if (character == QLatin1Char('<')) ++depth;
        if (character == QLatin1Char('>') && --depth == 0) return i;
        if (QStringLiteral("(){};=\n").contains(character)) return -1;
    }
    return -1;
}

inline QStringList parameters(const QString &source, const QString &code, int start, int end, bool python) {
    QStringList result;
    QString nesting;
    for (int i = start; i < end; ++i) {
        const QChar character = code.at(i);
        if (character == QLatin1Char('<') && !python) {
            const int close = templateEnd(code, i, end);
            if (close >= 0) {
                i = close;
                continue;
            }
        }
        const QChar close = closingFor(character);
        if (!close.isNull()) nesting.append(close);
        else if (!nesting.isEmpty() && nesting.back() == character) nesting.chop(1);
        else if (nesting.isEmpty() && character == QLatin1Char(',')) {
            result.append(source.mid(start, i - start).trimmed());
            start = i + 1;
        }
    }
    const auto last = source.mid(start, end - start).trimmed();
    if (!last.isEmpty() && (python || last != QStringLiteral("void"))) result.append(last);
    return result;
}

inline void addVariant(Variants &variants, const QString &signature, bool python) {
    const QString code = maskLiterals(signature, python);
    const int open = code.indexOf(QLatin1Char('('));
    if (open < 0) return;
    const int end = closingAt(code, open);
    if (end < 0) return;
    const auto args = parameters(signature, code, open + 1, end, python);
    if (!variants.contains(args)) variants.append(args);
}

class Index {
  public:
    Index(QString source, bool python)
        : source_(std::move(source)), code_(maskLiterals(source_, python)), python_(python) {}

    QList<Call> callsAt(int position) const {
        struct Frame {
            QChar close;
            Call call;
        };
        QList<Frame> stack;
        const int limit = qMin(position, static_cast<int>(code_.size()));
        for (int i = 0; i < limit; ++i) {
            const QChar character = code_.at(i);
            if (character == QLatin1Char('<') && !python_) {
                const int end = templateEnd(code_, i, limit);
                if (end >= 0) {
                    i = end;
                    continue;
                }
            }
            const QChar close = closingFor(character);
            if (!close.isNull()) {
                const auto name = character == QLatin1Char('(') ? calleeAt(i) : QString();
                stack.append({close, {name, i, 0, i + 1, {}}});
            } else if (!stack.isEmpty()) {
                auto &frame = stack.last();
                if (character == frame.close) stack.removeLast();
                else if (character == QLatin1Char(',') && frame.close == QLatin1Char(')')) {
                    ++frame.call.argument;
                    frame.call.argumentStart = i + 1;
                }
            }
        }
        QList<Call> calls;
        for (auto frame = stack.crbegin(); frame != stack.crend(); ++frame) {
            if (frame->call.name.isEmpty()) continue;
            Call call = frame->call;
            if (python_) {
                static const QRegularExpression keyword(QStringLiteral(R"(^\s*([\p{L}_][\p{L}\p{N}_]*)\s*=(?!=))"));
                call.keyword = keyword.match(code_.mid(call.argumentStart, limit - call.argumentStart)).captured(1);
            }
            calls.append(call);
        }
        return calls;
    }

    QList<Target> targets(const Call &call) {
        buildSymbols();
        const QString name = normalized(call.name);
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        const auto owner = ownerAt(call.open, python_);
        if (dot < 0) {
            if (!python_) {
                QList<Target> targets;
                const auto type = typeAt(name, call.open);
                if (!type.isEmpty()) targets.append({type, true});
                for (auto scope = owner; !scope.isEmpty(); scope = scope.section(QLatin1Char('.'), 0, -2))
                    targets.append({scope + QLatin1Char('.') + name, true});
                targets.append({name, false});
                return targets;
            }
            return {{expanded(name), false}};
        }
        const auto receiver = name.left(dot);
        auto type = typeAt(receiver, call.open);
        if (type.isEmpty() && (receiver == QStringLiteral("self") || receiver == QStringLiteral("cls") ||
                               receiver == QStringLiteral("this")))
            type = owner;
        if (!type.isEmpty()) return {{expanded(type) + name.mid(dot), true}, {expanded(name), false}};
        return {{expanded(name), false}};
    }

    Variants find(const Target &target) {
        buildSymbols();
        Variants result;
        for (const auto &entry : symbols_.value(target.name)) {
            auto args = entry.arguments;
            if (target.bound && entry.instanceMethod && !args.isEmpty()) args.removeFirst();
            if (!result.contains(args)) result.append(std::move(args));
        }
        if (result.isEmpty() && classes_.contains(target.name)) result.append(QStringList{});
        return result;
    }

  private:
    struct Definition {
        QStringList arguments;
        bool instanceMethod;
    };
    struct Scope {
        int start, end;
        QString name;
        bool classScope;
    };
    struct Binding {
        int position;
        QString type;
    };

    QString source_, code_;
    bool python_, indexed_ = false;
    QHash<QString, QList<Definition>> symbols_;
    QSet<QString> classes_;
    QList<Scope> scopes_;
    QMultiHash<QString, Binding> bindings_;
    QHash<QString, QString> imports_;

    QString calleeAt(int position) const {
        int end = position;
        while (end > 0 && code_.at(end - 1).isSpace()) {
            if (python_ && code_.at(end - 1) == QLatin1Char('\n')) return {};
            --end;
        }
        if (end == 0) return {};
        const int boundary = qMax(0, code_.lastIndexOf(QLatin1Char('\n'), end - 1) + 1);
        static const QRegularExpression qualified(QStringLiteral(
            R"(([\p{L}_][\p{L}\p{N}_]*(?:(?:\s*\.\s*|\s*::\s*|\s*->\s*)[\p{L}_][\p{L}\p{N}_]*)*)$)"));
        static const QRegularExpression pythonDefinition(QStringLiteral(R"(^\s*(?:async\s+)?(?:def|class)\s+$)"));
        static const QSet<QString> controls{QStringLiteral("if"), QStringLiteral("elif"), QStringLiteral("for"),
            QStringLiteral("while"), QStringLiteral("switch"), QStringLiteral("return"), QStringLiteral("catch"),
            QStringLiteral("sizeof"), QStringLiteral("decltype"), QStringLiteral("assert"), QStringLiteral("match"),
            QStringLiteral("with"), QStringLiteral("except"), QStringLiteral("lambda"), QStringLiteral("in"),
            QStringLiteral("and"), QStringLiteral("or"), QStringLiteral("not")};
        const auto prefix = code_.mid(boundary, end - boundary);
        const auto capture = qualified.match(prefix);
        if (!capture.hasMatch() || controls.contains(capture.captured(1))) return {};
        if (python_ && pythonDefinition.match(prefix.left(capture.capturedStart(1))).hasMatch()) return {};
        return capture.captured(1);
    }

    QString ownerAt(int position, bool classesOnly = true) const {
        const Scope *owner = nullptr;
        for (const auto &scope : scopes_) {
            if (scope.start <= position && position < scope.end && (!classesOnly || scope.classScope) &&
                (!owner || scope.start > owner->start))
                owner = &scope;
        }
        return owner ? owner->name : QString();
    }

    QString typeAt(const QString &name, int position) const {
        const auto range = bindings_.equal_range(name);
        const Binding *last = nullptr;
        for (auto entry = range.first; entry != range.second; ++entry) {
            if (entry->position <= position && (!last || entry->position > last->position))
                last = &entry.value();
        }
        return last ? last->type : QString();
    }

    QString expanded(const QString &name) const {
        const auto first = name.section(QLatin1Char('.'), 0, 0);
        return imports_.contains(first) ? imports_.value(first) + name.mid(first.size()) : name;
    }

    void buildSymbols() {
        if (indexed_) return;
        indexed_ = true;
        if (python_) indexPython();
        else indexCpp();
    }

    void indexPython() {
        struct Level {
            int indent, start;
            QString name;
            bool classScope;
        };
        QList<Level> levels;
        static const QRegularExpression classHeader(QStringLiteral(R"(^class\s+([\p{L}_][\p{L}\p{N}_]*))"));
        static const QRegularExpression definition(QStringLiteral(R"(^(?:async\s+)?def\s+([\p{L}_][\p{L}\p{N}_]*)\s*\()"));
        static const QRegularExpression binding(QStringLiteral(
            R"(^([\p{L}_][\p{L}\p{N}_.]*)(?:\s*:\s*([\p{L}_][\p{L}\p{N}_.]*))?(?:\s*=\s*([\p{L}_][\p{L}\p{N}_.]*)\s*\()?)"));
        static const QRegularExpression importStatement(QStringLiteral(R"(^(?:from\s+([\w.]+)\s+)?import\s+(.+)$)"));
        static const QRegularExpression importName(QStringLiteral(R"(^\s*([\w.]+)(?:\s+as\s+(\w+))?\s*$)"));
        QString decorators;
        for (int offset = 0; offset < code_.size();) {
            const int start = offset;
            const int newline = code_.indexOf(QLatin1Char('\n'), offset);
            const int end = newline < 0 ? code_.size() : newline;
            offset = end + 1;
            const auto raw = code_.mid(start, end - start);
            const auto line = raw.trimmed();
            if (line.isEmpty()) continue;
            int indent = 0, leading = 0;
            while (leading < raw.size() && raw.at(leading).isSpace()) {
                indent += raw.at(leading++) == QLatin1Char('\t') ? 8 - indent % 8 : 1;
            }
            while (!levels.isEmpty() && indent <= levels.last().indent) {
                const auto level = levels.takeLast();
                if (level.classScope) scopes_.append({level.start, start, level.name, true});
            }
            if (line.startsWith(QLatin1Char('@'))) {
                decorators += QLatin1Char(' ') + line;
                continue;
            }
            const auto classMatch = classHeader.match(line);
            const auto method = definition.match(line);
            const auto owner = !levels.isEmpty() && levels.last().classScope ? levels.last().name : QString();
            if (classMatch.hasMatch()) {
                const auto name = classMatch.captured(1);
                const auto qualified = owner.isEmpty() ? name : owner + QLatin1Char('.') + name;
                classes_.insert(qualified);
                levels.append({indent, start, qualified, true});
            } else if (method.hasMatch()) {
                const auto name = method.captured(1);
                const int open = start + leading + method.capturedEnd() - 1;
                const int close = closingAt(code_, open);
                if (close >= 0) {
                    auto args = parameters(source_, code_, open + 1, close, true);
                    const bool classMethod = decorators.contains(QStringLiteral("@classmethod"));
                    const bool staticMethod = decorators.contains(QStringLiteral("@staticmethod"));
                    const bool instance = !owner.isEmpty() && !classMethod && !staticMethod;
                    if (classMethod && !args.isEmpty()) args.removeFirst();
                    const auto qualified = owner.isEmpty() ? name : owner + QLatin1Char('.') + name;
                    symbols_[qualified].append({args, instance});
                    if (!owner.isEmpty() && name == QStringLiteral("__init__")) {
                        if (instance && !args.isEmpty()) args.removeFirst();
                        symbols_[owner].append({args, false});
                    }
                    const int endOfHeader = code_.indexOf(QLatin1Char('\n'), close);
                    offset = endOfHeader < 0 ? code_.size() : endOfHeader + 1;
                }
                levels.append({indent, start, {}, false});
            } else {
                const auto variable = binding.match(line);
                const auto type = variable.captured(2).isEmpty() ? variable.captured(3) : variable.captured(2);
                if (!type.isEmpty()) bindings_.insert(variable.captured(1), {start, type});
                const auto imported = importStatement.match(line);
                for (const auto &item : imported.captured(2).split(QLatin1Char(','))) {
                    const auto name = importName.match(item);
                    if (!name.hasMatch()) continue;
                    const auto module = imported.captured(1);
                    const auto target = module.isEmpty() ? name.captured(1) : module + QLatin1Char('.') + name.captured(1);
                    if (module.isEmpty() && name.captured(2).isEmpty()) continue;
                    imports_.insert(name.captured(2).isEmpty() ? name.captured(1) : name.captured(2), target);
                }
            }
            decorators.clear();
        }
        for (const auto &level : levels)
            if (level.classScope) scopes_.append({level.start, static_cast<int>(code_.size()) + 1, level.name, true});
    }

    void indexCpp() {
        static const QRegularExpression scopeHeader(QStringLiteral(
            R"(\b(class|struct|namespace)\s+([A-Za-z_]\w*(?:::\w+)*)(?:\s+final)?(?:\s*:[^;{}()]*)?\s*\{)"));
        auto scopes = scopeHeader.globalMatch(code_);
        while (scopes.hasNext()) {
            const auto scope = scopes.next();
            const int open = scope.capturedEnd() - 1;
            const int close = closingAt(code_, open);
            const auto owner = ownerAt(open, false);
            const auto name = (owner.isEmpty() ? QString() : owner + QLatin1Char('.')) + normalized(scope.captured(2));
            const bool classScope = scope.captured(1) != QStringLiteral("namespace");
            if (classScope) classes_.insert(name);
            scopes_.append({open, close < 0 ? static_cast<int>(code_.size()) + 1 : close, name, classScope});
        }
        static const QRegularExpression declaration(QStringLiteral(
            R"((?:^|(?<=[{};]))\s*(?:(?:public|protected|private)\s*:\s*)?([A-Za-z_][\w:<>,*& \t\r\n]*?)?\b([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)\s*\()"));
        static const QRegularExpression ending(QStringLiteral(
            R"(\G\s*(?:(?:const|volatile|noexcept|override|final)\b\s*|&&?\s*)*(?:->[^{};]+)?\s*(?:[;{:]|=\s*(?:0|default|delete)\s*;))"));
        static const QSet<QString> statements{QStringLiteral("return"), QStringLiteral("if"), QStringLiteral("for"),
            QStringLiteral("while"), QStringLiteral("switch"), QStringLiteral("else"), QStringLiteral("new"),
            QStringLiteral("delete"), QStringLiteral("throw"), QStringLiteral("case")};
        auto definitions = declaration.globalMatch(code_);
        while (definitions.hasNext()) {
            const auto def = definitions.next();
            const auto name = normalized(def.captured(2));
            const auto type = def.captured(1).trimmed();
            const int open = def.capturedEnd() - 1;
            const auto owner = ownerAt(open, false);
            const auto qualified = owner.isEmpty() || name.contains(QLatin1Char('.')) ? name : owner + QLatin1Char('.') + name;
            const bool constructor = classes_.contains(qualified) ||
                (classes_.contains(owner) && name == owner.section(QLatin1Char('.'), -1)) ||
                (name.contains(QLatin1Char('.')) && name.section(QLatin1Char('.'), -1) == name.section(QLatin1Char('.'), -2, -2));
            if (statements.contains(type.section(QLatin1Char(' '), 0, 0)) ||
                ((!constructor) && (type.isEmpty() || type == QStringLiteral("explicit"))))
                continue;
            const int close = closingAt(code_, open);
            if (close < 0 || !ending.match(code_, close + 1).hasMatch()) continue;
            const auto args = parameters(source_, code_, open + 1, close, false);
            if (!constructor && classes_.contains(type)) {
                // `Type object(value)` may be a variable rather than a declaration.
                if (!args.isEmpty() && !args.first().contains(QRegularExpression(QStringLiteral(R"(\b[A-Za-z_]\w*)"))))
                    continue;
            }
            const auto key = constructor && qualified.section(QLatin1Char('.'), -1) ==
                                            qualified.section(QLatin1Char('.'), -2, -2)
                ? qualified.section(QLatin1Char('.'), 0, -2) : qualified;
            symbols_[key].append({args, false});
        }
        static const QRegularExpression variable(QStringLiteral(
            R"(\b([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)(?:\s+|\s*[*&]+\s*)([A-Za-z_]\w*)\s*(?=[({;=,\[]))"));
        auto variables = variable.globalMatch(code_);
        while (variables.hasNext()) {
            const auto match = variables.next();
            auto type = normalized(match.captured(1));
            const auto owner = ownerAt(match.capturedStart(), false);
            if (!owner.isEmpty() && classes_.contains(owner + QLatin1Char('.') + type)) type = owner + QLatin1Char('.') + type;
            bindings_.insert(match.captured(2), {static_cast<int>(match.capturedEnd(2)), type});
        }
        static const QRegularExpression autoBinding(QStringLiteral(
            R"(\bauto\s+([A-Za-z_]\w*)\s*=\s*([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)\s*[(\{])"));
        variables = autoBinding.globalMatch(code_);
        while (variables.hasNext()) {
            const auto match = variables.next();
            bindings_.insert(match.captured(1), {static_cast<int>(match.capturedEnd(1)), normalized(match.captured(2))});
        }
    }
};

} // namespace studio::signature
