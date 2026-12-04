#include "PortDeclarations.h"
#include "../device/SensorCatalog.h"

#include <QJsonArray>
#include <QList>
#include <QRegularExpression>
#include <QSet>

namespace studio {
namespace {
const QString guard = QStringLiteral("EV3_STUDIO_PORT_DECLARATIONS");
const QString beginMarker = QStringLiteral("// <EV3-STUDIO-PORTS>");
const QString endMarker = QStringLiteral("// </EV3-STUDIO-PORTS>");
const QString programMarker = QStringLiteral("// RoboMost: program ports");

struct Marker {
    int start;
    int end;
    bool opening;
};

struct Token {
    QString text;
    int position;
};

struct SourceScan {
    QString code;
    QList<Marker> markers;
};

bool identifierStart(QChar c) {
    return c.isLetter() || c == '_';
}

bool identifierPart(QChar c) {
    return identifierStart(c) || c.isDigit();
}

void blank(QString &code, int start, int end) {
    for (int i = start; i < end; ++i)
        if (code[i] != '\n' && code[i] != '\r')
            code[i] = ' ';
}

SourceScan scanSource(const QString &source) {
    SourceScan out{source, {}};
    for (int i = 0; i < source.size();) {
        const int start = i;
        if (source.mid(i, 2) == "//") {
            i += 2;
            while (i < source.size()) {
                if (source[i] == '\n') {
                    const int previous = i > 0 && source[i - 1] == '\r' ? i - 2 : i - 1;
                    if (previous < start || source[previous] != '\\')
                        break;
                }
                ++i;
            }
            const auto comment = source.mid(start, i - start).trimmed();
            if (comment == beginMarker || comment == endMarker) {
                int lineStart = start > 0 ? source.lastIndexOf('\n', start - 1) + 1 : 0;
                if (lineStart == 0 && source.startsWith(QChar::ByteOrderMark))
                    lineStart = 1;
                if (source.mid(lineStart, start - lineStart).trimmed().isEmpty())
                    out.markers.append({lineStart, i, comment == beginMarker});
            }
            blank(out.code, start, i);
            continue;
        }
        if (source.mid(i, 2) == "/*") {
            const int close = source.indexOf("*/", i + 2);
            i = close < 0 ? source.size() : close + 2;
            blank(out.code, start, i);
            continue;
        }
        int rawPrefix = 0;
        for (const auto &prefix :
             {QString("u8R\""), QString("uR\""), QString("UR\""), QString("LR\""), QString("R\"")})
            if (source.mid(i, prefix.size()) == prefix) {
                rawPrefix = prefix.size();
                break;
            }
        if (rawPrefix) {
            const int open = source.indexOf('(', i + rawPrefix);
            if (open >= 0 && open - (i + rawPrefix) <= 16) {
                const auto delimiter = source.mid(i + rawPrefix, open - i - rawPrefix);
                const auto ending = ")" + delimiter + "\"";
                const int close = source.indexOf(ending, open + 1);
                i = close < 0 ? source.size() : close + ending.size();
                blank(out.code, start, i);
                continue;
            }
        }
        if (source[i].isDigit()) {
            ++i;
            while (i < source.size() && (identifierPart(source[i]) || source[i] == '.' || source[i] == '\''))
                ++i;
            continue;
        }
        if (source[i] == '"' || source[i] == '\'') {
            const auto quote = source[i++];
            while (i < source.size()) {
                if (source[i] == '\\') {
                    i = qMin(source.size(), i + 2);
                    continue;
                }
                if (source[i++] == quote)
                    break;
            }
            blank(out.code, start, i);
            continue;
        }
        if (identifierStart(source[i])) {
            ++i;
            while (i < source.size() && identifierPart(source[i]))
                ++i;
        } else
            ++i;
    }
    return out;
}

QString validationError(const QJsonObject &robot) {
    const auto error = SensorCatalog::validatePortNames(robot);
    if (!error.isEmpty())
        return error;
    if (SensorCatalog::portAliases(robot).contains(guard))
        return "Имя " + guard + " зарезервировано для объявлений портов EV3 Studio.";
    return {};
}

QString manualConflict(QString code, const QSet<QString> &aliases) {
    if (code.startsWith(QChar::ByteOrderMark))
        code[0] = ' ';
    // Preprocessor names have translation-unit scope even inside a function.
    for (int start = 0; start < code.size();) {
        int end = code.indexOf('\n', start);
        if (end < 0)
            end = code.size();
        if (code.mid(start, end - start).trimmed().startsWith('#')) {
            int last = end;
            while (last < code.size()) {
                int previous = last - 1;
                if (previous >= start && code[previous] == '\r')
                    --previous;
                if (previous < start || code[previous] != '\\')
                    break;
                last = code.indexOf('\n', last + 1);
                if (last < 0)
                    last = code.size();
            }
            auto directive = code.mid(start, last - start);
            directive.replace("\\\r\n", "");
            directive.replace("\\\n", "");
            const auto match =
                QRegularExpression("^\\s*#\\s*(define|undef)\\s+([A-Za-z_][A-Za-z_0-9]*)").match(directive);
            if (match.hasMatch()) {
                const auto name = match.captured(2);
                if (name == guard || (match.captured(1) == "define" && aliases.contains(name)))
                    return "Имя " + name + " уже используется директивой #" + match.captured(1) +
                           " вне блока портов. Измени имя или директиву вручную.";
            }
            blank(code, start, last);
            end = last;
        }
        start = end + 1;
    }
    QList<Token> tokens;
    for (int i = 0; i < code.size();) {
        if (code[i].isSpace() || code[i] == QChar::ByteOrderMark) {
            ++i;
            continue;
        }
        const int start = i++;
        if (identifierPart(code[start]))
            while (i < code.size() && identifierPart(code[i]))
                ++i;
        else if (code.mid(start, 2) == "::")
            ++i;
        tokens.append({code.mid(start, i - start), start});
    }

    struct Scope {
        bool linkage;
        bool unscopedEnum;
    };

    QList<Scope> scopes;
    int parentheses = 0, angles = 0, statement = 0;
    bool initialized = false;
    auto global = [&] {
        for (const auto &scope : scopes)
            if (!scope.linkage)
                return false;
        return true;
    };
    const QSet<QString> expressionWords{"and",    "or",    "xor",    "not",    "bitand", "bitor",    "compl",
                                        "and_eq", "or_eq", "xor_eq", "return", "throw",  "co_return"};
    const QSet<QString> expressionCalls{"static_assert", "decltype", "sizeof",  "alignof",
                                        "noexcept",      "typeid",   "requires"};
    for (int i = 0; i < tokens.size(); ++i) {
        const auto &word = tokens[i].text;
        const auto previous = i > 0 ? tokens[i - 1].text : QString();
        const auto next = i + 1 < tokens.size() ? tokens[i + 1].text : QString();
        const bool top = global();
        if (aliases.contains(word)) {
            const bool enumerator =
                !scopes.isEmpty() && scopes.last().unscopedEnum && (previous == "{" || previous == ",");
            const bool followingType =
                !previous.isEmpty() && identifierStart(previous[0]) && !expressionWords.contains(previous);
            const bool pointer = previous == "*" || previous == "&" || previous == ">" || previous == "]";
            const bool nextDeclarator =
                next == "=" || next == ";" || next == "{" || next == "(" || next == "[" || next == ",";
            const bool usingImport = i > statement && tokens[statement].text == "using" &&
                                     (statement + 1 >= i || tokens[statement + 1].text != "namespace");
            bool parenthesizedDeclarator = false;
            if (top && !initialized && parentheses == 1 && angles == 0 && next == ")") {
                const int typeIndex = previous == "(" ? i - 2 : i - 3;
                const bool wrapped = previous == "(" || ((previous == "*" || previous == "&") && i > 1 &&
                                                         tokens[i - 2].text == "(");
                if (wrapped && typeIndex >= 0) {
                    const auto &type = tokens[typeIndex].text;
                    parenthesizedDeclarator =
                        !type.isEmpty() && identifierStart(type[0]) && !expressionCalls.contains(type);
                }
            }
            const bool commaDeclaration = top && parentheses == 0 && previous == "," && next == "=";
            if (parenthesizedDeclarator || commaDeclaration ||
                (parentheses == 0 && angles == 0 &&
                 (enumerator || (top && !initialized && nextDeclarator &&
                                 (followingType || pointer || previous == "," || usingImport))))) {
                const int line = code.left(tokens[i].position).count('\n') + 1;
                return QString("Имя %1 уже объявлено вручную вне блока портов (строка %2). "
                               "Измени имя в настройках портов или ручное объявление.")
                    .arg(word)
                    .arg(line);
            }
        }
        if (word == "(")
            ++parentheses;
        else if (word == ")")
            parentheses = qMax(0, parentheses - 1);
        else if (word == ";" && top && parentheses == 0) {
            statement = i + 1;
            initialized = false;
            angles = 0;
        } else if (word == "<" && parentheses == 0 &&
                   (angles > 0 || (!previous.isEmpty() && identifierStart(previous[0]))))
            ++angles;
        else if (word == ">" && angles > 0)
            --angles;
        else if (word == "{" && parentheses == 0) {
            bool linkage = false, unscopedEnum = false;
            if (top) {
                linkage = statement + 1 == i && tokens[statement].text == "extern";
                for (int n = statement; n < i; ++n)
                    if (tokens[n].text == "enum")
                        unscopedEnum =
                            n + 1 < i && tokens[n + 1].text != "class" && tokens[n + 1].text != "struct";
            }
            scopes.append({linkage, unscopedEnum});
            if (linkage) {
                statement = i + 1;
                initialized = false;
            }
        } else if (word == "}" && parentheses == 0) {
            if (!scopes.isEmpty())
                scopes.removeLast();
            if (global()) {
                statement = i + 1;
                initialized = false;
                angles = 0;
            }
        } else if (top && parentheses == 0 && angles == 0) {
            if (word == "=")
                initialized = true;
            else if (word == ",")
                initialized = false;
            else if (word == ";") {
                statement = i + 1;
                initialized = false;
            }
        }
    }
    return {};
}
} // namespace

QString PortDeclarations::guardedDeclarations(const QJsonObject &robot, QString *error) {
    const auto invalid = validationError(robot);
    if (error)
        *error = invalid;
    if (!invalid.isEmpty())
        return {};
    QString text = "#include \"ev3.h\"\n#ifndef " + guard + "\n#define " + guard + "\n";
    const auto aliases = SensorCatalog::portAliases(robot);
    for (auto alias = aliases.begin(); alias != aliases.end(); ++alias)
        text += "inline constexpr " + QString(alias.value().startsWith('S') ? "SensorPort " : "MotorPort ") +
                alias.key() + " = " + alias.value() + ";\n";
    return text + "#endif // " + guard + "\n";
}

QJsonObject PortDeclarations::readNames(const QString &source, bool programOnly) {
    const auto code = scanSource(source);
    if (code.markers.size() != 2 || !code.markers[0].opening || code.markers[1].opening) return {};
    const auto block = source.mid(code.markers[0].start, code.markers[1].end - code.markers[0].start);
    if (programOnly && !block.contains(programMarker)) return {};
    static const QRegularExpression declaration(R"(\bconstexpr\s+(?:MotorPort|SensorPort)\s+(\w+)\s*=\s*([A-D]|S[1-4])\s*;)");
    auto matches = declaration.globalMatch(code.code.mid(code.markers[0].start, block.size()));
    QJsonObject motors, sensors;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto port = match.captured(2);
        if (port.startsWith('S')) sensors[port.mid(1)] = match.captured(1);
        else motors[port] = match.captured(1);
    }
    return {{"motorNames", motors}, {"sensorNames", sensors}};
}

QJsonObject PortDeclarations::programConfiguration(const QString &source, const QJsonObject &robot) {
    const auto names = readNames(source, true);
    if (names.isEmpty()) return robot;
    auto result = robot;
    result["motorNames"] = names.value("motorNames");
    auto sensors = names.value("sensorNames").toObject();
    for (int port = 1; port <= 4; ++port) {
        const auto key = QString::number(port);
        if (!sensors.contains(key)) sensors[key] = QString();
    }
    result["sensorNames"] = sensors;
    return result;
}

PortDeclarationUpdate PortDeclarations::synchronize(const QString &source, const QJsonObject &robot, bool programOwned) {
    PortDeclarationUpdate result{source, {}, false};
    const auto scan = scanSource(source);
    int start = -1, end = -1;
    if (!scan.markers.isEmpty()) {
        if (scan.markers.size() != 2 || !scan.markers[0].opening || scan.markers[1].opening) {
            result.error = "Блок именованных портов повреждён или повторяется. "
                           "Проверь парные комментарии <EV3-STUDIO-PORTS> и </EV3-STUDIO-PORTS>.";
            return result;
        }
        start = scan.markers[0].start;
        end = scan.markers[1].end;
        if (!programOwned && source.mid(start, end - start).contains(programMarker)) return result;
        if (end < source.size() && source[end] == '\n')
            ++end;
        // The generated block owns one following empty separator line.
        if (source.mid(end, 2) == "\r\n")
            end += 2;
        else if (end < source.size() && source[end] == '\n')
            ++end;
    }
    const auto declarations = guardedDeclarations(robot, &result.error);
    if (!result.error.isEmpty()) return result;
    auto manualCode = scan.code;
    if (start >= 0)
        blank(manualCode, start, end);
    const auto aliases = SensorCatalog::portAliases(robot);
    QSet<QString> names;
    for (auto alias = aliases.begin(); alias != aliases.end(); ++alias)
        names.insert(alias.key());
    result.error = manualConflict(manualCode, names);
    if (!result.error.isEmpty())
        return result;
    if (aliases.isEmpty() && !programOwned) {
        if (start >= 0)
            result.text.remove(start, end - start);
    } else {
        const QString newline = source.contains("\r\n") ? "\r\n" : "\n";
        auto block = beginMarker + '\n' + (programOwned ? programMarker : QStringLiteral("// Имена из окна «Устройства и порты».")) + '\n' + declarations + endMarker + "\n\n";
        if (newline != "\n")
            block.replace("\n", newline);
        if (start >= 0)
            result.text.replace(start, end - start, block);
        else
            result.text.insert(source.startsWith(QChar::ByteOrderMark) ? 1 : 0, block);
    }
    result.changed = result.text != source;
    return result;
}

} // namespace studio
