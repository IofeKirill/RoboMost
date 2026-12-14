#include "PythonPortDeclarations.h"
#include "ControllerProfile.h"
#include "../sim/ZMRobotData.h"
#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QRegularExpression>
#include <QSet>

namespace studio {
namespace {
const QString beginMarker = QStringLiteral("# ---------- Настройки моторов и датчиков ----------");
const QString endMarker = QStringLiteral("# --------------------------------------------------");
const QString programMarker = QStringLiteral("# RoboMost: program ports");
const QString identifier = QStringLiteral("[\\p{L}_][\\p{L}\\p{N}\\p{M}_]*");
struct Alias { QString name, kind; int port; };
struct Span { int start, end; bool opening; };
struct Scan { QString code; QList<Span> markers; };
struct Preamble { int body, afterImports; };
void blank(QString &text, int start, int end) {
    for (int i = start; i < end; ++i) if (text[i] != '\n' && text[i] != '\r') text[i] = ' ';
}
Scan scan(const QString &source) {
    Scan result{source, {}};
    if (result.code.startsWith(QChar::ByteOrderMark)) result.code[0] = ' ';
    for (int i = 0; i < source.size();) {
        const int start = i;
        if (source[i] == '#') {
            int end = source.indexOf('\n', i); if (end < 0) end = source.size();
            const auto comment = source.mid(i, end - i).trimmed();
            int line = source.lastIndexOf('\n', i) + 1;
            if (line == 0 && source.startsWith(QChar::ByteOrderMark)) line = 1;
            if (source.mid(line, i - line).trimmed().isEmpty() && (comment == beginMarker || comment == endMarker))
                result.markers.append({line, end > i && source[end - 1] == '\r' ? end - 1 : end, comment == beginMarker});
            blank(result.code, i, end); i = end; continue;
        }
        if (source[i] == '\'' || source[i] == '"') {
            int literalStart = start;
            while (literalStart > 0 && source[literalStart - 1].isLetter()) --literalStart;
            const auto prefix = source.mid(literalStart, start - literalStart).toLower();
            if (!QStringList{"r", "u", "b", "f", "br", "rb", "fr", "rf"}.contains(prefix)) literalStart = start;
            const QChar quote = source[i];
            const bool triple = source.mid(i, 3) == QString(3, quote);
            i += triple ? 3 : 1;
            while (i < source.size()) {
                if (source[i] == '\\') { i = qMin(i + 2, int(source.size())); continue; }
                if (triple ? source.mid(i, 3) == QString(3, quote) : source[i] == quote) { i += triple ? 3 : 1; break; }
                if (!triple && source[i] == '\n') break;
                ++i;
            }
            blank(result.code, literalStart, i); continue;
        }
        ++i;
    }
    return result;
}

QList<Alias> aliases(const QJsonObject &robot, QString *error) {
    QList<Alias> result;
    if (robot["controller"].toString() == "H") {
        *error = "Контроллер H-RCU больше не поддерживается в RoboMost.";
        return result;
    }
    const QSet<QString> reserved = [] {
        const QString words = QStringLiteral("False None True and as assert async await break class continue def del elif else except finally for from global if import in is lambda nonlocal not or pass raise return try while with yield rcu motor sensor move servo trace ai aicam display actuator rf iot gyro_lib os time utime sys __name__ __file__");
        const auto values = words.split(' ', Qt::SkipEmptyParts);
        return QSet<QString>(values.begin(), values.end());
    }();
    QSet<QString> seen;
    auto add = [&](const QString &names, const QString &kind, int port) {
        if (names.trimmed().isEmpty() || !error->isEmpty()) return;
        const auto values = names.split(',', Qt::KeepEmptyParts);
        for (const auto &value : values) {
            const auto name = value.trimmed();
            const auto normalized = name.normalized(QString::NormalizationForm_KC);
            const bool spikeReserved = robot["controller"] == "SPIKE" &&
                (QStringList{"hub", "port", "motor_pair", "runloop", "color", "color_sensor", "distance_sensor", "force_sensor", "button", "light", "light_matrix", "motion_sensor", "sound", "device"}.contains(normalized) ||
                 (ControllerProfile::pybricks(robot) && normalized == "Port"));
            if (!QRegularExpression("^" + identifier + "$", QRegularExpression::UseUnicodePropertiesOption).match(name).hasMatch() || reserved.contains(normalized) || spikeReserved) {
                *error = "Недопустимое имя порта Python: «" + name + "». Используй имя переменной, не занятое языком или библиотекой."; return;
            }
            if (seen.contains(normalized)) { *error = "Имя «" + name + "» используется для нескольких портов."; return; }
            seen.insert(normalized); result.append({name, kind, port});
        }
    };
    const auto motors = robot["motorNames"].toObject();
    for (int i = 0; i < (robot["controller"] == "SPIKE" ? 6 : ZMRobotData::motorCount(robot)); ++i) {
        const auto key = ZMRobotData::portName(i);
        add(motors.value(key).toString(motors.value(QString::number(i + 1)).toString()), "Motor", i + 1);
    }
    const auto sensorNames = robot["sensorNames"].toObject();
    for (int i = 1; i <= (robot["controller"] == "SPIKE" ? 6 : ZMRobotData::sensorCount(robot)); ++i) {
        QString name = sensorNames.value(QString::number(i)).toString();
        if (!sensorNames.contains(QString::number(i)))
            for (const auto &value : robot["sensors"].toArray())
                if (value.toObject()["port"].toInt() == i) { name = value.toObject()["name"].toString(); break; }
        add(name, "Sensor", i);
    }
    return result;
}

const QRegularExpression &portAssignment() {
    static const QRegularExpression expression(
        "^(" + identifier + ")\\s*=\\s*(\\d+|[pP]ort\\.[A-F])\\s*(?:#\\s*устройство подключено на порт\\s+(Motor|Sensor)\\s+\\d+|#.*)?$",
        QRegularExpression::UseUnicodePropertiesOption);
    return expression;
}

bool assignment(const QString &line, const QString &code, bool programBlock = false) {
    const auto match = portAssignment().match(line);
    if (!match.hasMatch()) return false;
    const int port = match.captured(2).toInt();
    if (!match.captured(3).isEmpty() || match.captured(2).contains('.') ||
        (programBlock && port >= 1 && port <= 8)) return true;
    const auto value = match.captured(1), escaped = QRegularExpression::escape(value);
    const bool typical = QRegularExpression("^(?:m\\d+|s\\d+|motor(?:\\d|_|$)|sensor(?:\\d|_|$)|мотор|датчик)", QRegularExpression::CaseInsensitiveOption).match(value).hasMatch();
    const bool used = QRegularExpression("\\b(?:motor|servo|sensor|trace|ai|aicam|display|actuator|rf|iot)\\.\\w+\\s*\\(\\s*" + escaped + "\\s*[,)]", QRegularExpression::UseUnicodePropertiesOption).match(code).hasMatch();
    return typical || used;
}

Preamble preamble(const QString &source, const QString &code) {
    static const QRegularExpression importStatement("^(?:import|from)\\s");
    int offset = source.startsWith(QChar::ByteOrderMark) ? 1 : 0;
    int depth = 0, lastImportEnd = -1;
    bool importing = false, continued = false;
    while (offset < source.size()) {
        int end = source.indexOf('\n', offset); if (end < 0) end = source.size(); else ++end;
        const auto line = code.mid(offset, end - offset).trimmed();
        if (!depth && !continued) {
            importing = importStatement.match(line).hasMatch();
            if (!line.isEmpty() && !importing) break;
        }
        if (importing) {
            for (auto c : line) { if (c == '(' || c == '[' || c == '{') ++depth; else if (c == ')' || c == ']' || c == '}') --depth; }
            continued = line.endsWith('\\');
            if (!depth && !continued) lastImportEnd = end;
        }
        offset = end;
    }
    return {offset, lastImportEnd < 0 ? offset : lastImportEnd};
}

QString conflict(const QString &code, const QList<Alias> &values) {
    for (const auto &alias : values) {
        const auto name = QRegularExpression::escape(alias.name);
        const auto pattern = "(?:^|[;\\n])\\s*" + name + "(?:\\s*:[^=;\\n]+)?\\s*(?:=(?!=)|:=|[+*/%&|^\\-]=)|\\b(?:def|class|as|for|import)\\s+" + name + "(?![\\p{L}\\p{N}\\p{M}_])";
        const auto match = QRegularExpression(pattern, QRegularExpression::UseUnicodePropertiesOption).match(code);
        if (match.hasMatch()) return QString("Имя %1 уже объявлено вручную вне блока портов (строка %2). Измени имя или объявление.").arg(alias.name).arg(code.left(match.capturedStart()).count('\n') + 1);
    }
    return {};
}

const QString importLineTail = QStringLiteral(R"((?:\\\r?\n|[^;\r\n])+)");
const QString fromImportTail = QStringLiteral(R"((?:\([^)]*\)|)") + importLineTail + ')';

QSet<QString> importedBindings(const QString &code) {
    static const QRegularExpression continuation(R"(\\\r?\n)");
    QSet<QString> result;
    auto plain = QRegularExpression("(?:^ ?|\\n)import\\s+(" + importLineTail + ')').globalMatch(code);
    while (plain.hasNext()) {
        const auto entries = plain.next().captured(1).replace(continuation, " ");
        for (const auto &entry : entries.split(',')) {
            const auto parts = entry.trimmed().split(QRegularExpression("\\s+as\\s+"));
            result.insert(parts.size() > 1 ? parts.last().trimmed() : parts.first().section('.', 0, 0).trimmed());
        }
    }
    auto from = QRegularExpression("(?:^ ?|\\n)from\\s+[\\w.]+\\s+import\\s+(" + fromImportTail + ')').globalMatch(code);
    while (from.hasNext()) {
        auto entries = from.next().captured(1).replace(continuation, " "); entries.remove('('); entries.remove(')');
        for (const auto &entry : entries.split(',')) {
            const auto parts = entry.trimmed().split(QRegularExpression("\\s+as\\s+"));
            result.insert(parts.last().trimmed());
        }
    }
    return result;
}

QString withoutImports(QString code) {
    const auto pattern = QRegularExpression("(?:^ ?|\\n)(?:from\\s+[\\w.]+\\s+import\\s+" + fromImportTail + "|import\\s+" + importLineTail + ')');
    auto matches = pattern.globalMatch(code);
    while (matches.hasNext()) { const auto match = matches.next(); blank(code, match.capturedStart(), match.capturedEnd()); }
    return code;
}

QStringList commandModules(bool spike) {
    return spike
        ? QStringList{"motor", "motor_pair", "runloop", "color_sensor", "distance_sensor", "force_sensor", "color", "device", "hub", "os", "time"}
        : QStringList{"rcu", "motor", "move", "servo", "sensor", "ai", "aicam", "trace", "display", "actuator", "rf", "iot", "gyro_lib", "os"};
}

const QStringList hubModules{"port", "button", "motion_sensor", "light_matrix", "sound", "light"};

QString importText(const QString &source, int offset, const QStringList &imports) {
    if (imports.isEmpty()) return {};
    const auto eol = source.contains("\r\n") ? QString("\r\n") : QString("\n");
    const auto prefix = offset > 0 && source[offset - 1] != '\n' && source[offset - 1] != QChar::ByteOrderMark ? eol : QString();
    const auto nextLineEnd = source.indexOf('\n', offset);
    const bool bodyOnNextLine = !source.mid(offset, nextLineEnd < 0 ? -1 : nextLineEnd - offset).trimmed().isEmpty();
    return prefix + imports.join(eol) + eol + (bodyOnNextLine ? eol : QString());
}

QString ensureImports(const QString &source, const QJsonObject &robot, bool needsPort) {
    const bool spike = robot["controller"] == "SPIKE";
    const auto code = scan(source).code;
    const auto manual = withoutImports(code);
    const auto bound = importedBindings(code);
    QStringList imports;
    auto needed = [&](const QString &name) {
        return QRegularExpression("(?<![\\p{L}\\p{N}\\p{M}_.])" + QRegularExpression::escape(name) + "\\s*\\.", QRegularExpression::UseUnicodePropertiesOption).match(code).hasMatch();
    };
    auto manuallyBound = [&](const QString &name) { return !conflict(manual, QList<Alias>{{name, {}, 0}}).isEmpty(); };
    if (ControllerProfile::pybricks(robot)) {
        if ((needsPort || needed("Port")) && !bound.contains("Port") && !manuallyBound("Port"))
            imports << "from pybricks.parameters import Port";
        const int offset = preamble(source, code).afterImports;
        auto result = source;
        result.insert(offset, importText(source, offset, imports));
        return result;
    }
    for (const auto &name : commandModules(spike))
        if (needed(name) && !bound.contains(name) && !manuallyBound(name)) imports << "import " + name;
    if (spike) {
        for (const auto &name : hubModules)
            if ((needed(name) || (name == "port" && needsPort)) && !bound.contains(name) && !manuallyBound(name)) imports << "from hub import " + name;
    }
    const int offset = preamble(source, code).afterImports;
    auto result = source;
    result.insert(offset, importText(source, offset, imports));
    return result;
}
}

QString PythonPortDeclarations::validatePortNames(const QJsonObject &robot) {
    QString error; aliases(robot, &error); return error;
}

QString PythonPortDeclarations::importCommandModule(const QString &source, const QJsonObject &robot, const QString &snippet) {
    const auto plan = commandInsertion(source, robot, snippet);
    auto result = source;
    result.insert(plan.importOffset, plan.imports);
    return result;
}

PythonCommandInsertion PythonPortDeclarations::commandInsertion(const QString &source, const QJsonObject &robot,
                                                                   const QString &snippet, const QStringList &requiredImports) {
    const auto code = scan(source).code;
    const auto header = preamble(source, code);
    const auto spike = robot["controller"] == "SPIKE";
    const auto modules = commandModules(spike);
    const auto bound = importedBindings(code.left(header.afterImports));
    const auto manual = withoutImports(code);
    if (ControllerProfile::pybricks(robot)) {
        QStringList imports;
        for (const auto &statement : requiredImports) {
            const auto name = statement.section(' ', -1);
            if (!name.isEmpty() && !bound.contains(name) &&
                conflict(manual, QList<Alias>{{name, {}, 0}}).isEmpty()) imports.append(statement);
        }
        imports.removeDuplicates();
        return {snippet, header.afterImports, importText(source, header.afterImports, imports)};
    }
    static const QRegularExpression continuation(R"(\\\r?\n)");
    static const QRegularExpression imported("(?:^ ?|\\n)import\\s+(" + importLineTail + ')');
    static const QRegularExpression from("(?:^ ?|\\n)from\\s+([A-Za-z_][A-Za-z_0-9]*)\\s+import\\s+(" + fromImportTail + ')');
    static const QRegularExpression entry(R"(^\s*([A-Za-z_][A-Za-z_0-9]*)(?:\s+as\s+([A-Za-z_][A-Za-z_0-9]*))?\s*$)");
    static const QRegularExpression member(R"((?<![\w.])([A-Za-z_]\w*)\s*\.\s*([A-Za-z_]\w*))");
    QHash<QString, QString> aliases;
    QHash<QString, QHash<QString, QString>> direct;
    auto moduleMatches = imported.globalMatch(code.left(header.afterImports));
    while (moduleMatches.hasNext()) {
        const auto names = moduleMatches.next().captured(1).replace(continuation, " ").split(',');
        for (const auto &name : names) {
            const auto match = entry.match(name);
            if (match.hasMatch()) aliases[match.captured(1)] = match.captured(2).isEmpty() ? match.captured(1) : match.captured(2);
        }
    }
    auto fromMatches = from.globalMatch(code.left(header.afterImports));
    while (fromMatches.hasNext()) {
        const auto match = fromMatches.next();
        auto names = match.captured(2).replace(continuation, " ");
        names.remove('('); names.remove(')');
        for (const auto &name : names.split(',')) {
            if (name.trimmed() == "*") direct[match.captured(1)]["*"] = "*";
            const auto binding = entry.match(name);
            if (binding.hasMatch()) direct[match.captured(1)][binding.captured(1)] =
                binding.captured(2).isEmpty() ? binding.captured(1) : binding.captured(2);
        }
    }
    struct Edit { int start, length; QString text; };
    QList<Edit> edits;
    QStringList imports;
    auto calls = member.globalMatch(scan(snippet).code);
    while (calls.hasNext()) {
        const auto match = calls.next();
        const auto module = match.captured(1), name = match.captured(2);
        const bool hubChild = spike && hubModules.contains(module);
        if (!modules.contains(module) && !hubChild) continue;
        const auto alias = hubChild ? direct.value("hub").value(module) : aliases.value(module);
        const auto functions = direct.value(module);
        const auto binding = functions.value(name, functions.contains("*") ? name : QString());
        if (!alias.isEmpty()) {
            if (alias != module) edits.prepend({int(match.capturedStart(1)), int(match.capturedLength(1)), alias});
        } else if (!binding.isEmpty()) {
            edits.prepend({int(match.capturedStart()), int(match.capturedLength()), binding});
        } else if (!bound.contains(module) && conflict(manual, QList<Alias>{{module, {}, 0}}).isEmpty()) {
            const auto statement = (hubChild ? "from hub import " : "import ") + module;
            if (!imports.contains(statement)) imports.append(statement);
        }
    }
    auto result = snippet;
    for (const auto &edit : edits) result.replace(edit.start, edit.length, edit.text);
    return {result, header.afterImports, importText(source, header.afterImports, imports)};
}

QJsonObject PythonPortDeclarations::readNames(const QString &source, const QJsonObject &robot) {
    const auto scanResult = scan(source);
    const bool marked = scanResult.markers.size() == 2 && scanResult.markers[0].opening && !scanResult.markers[1].opening;
    const int start = marked ? scanResult.markers[0].start : preamble(source, scanResult.code).body;
    const int end = marked ? scanResult.markers[1].end : source.size();
    const auto lines = source.mid(start, end - start).split(QRegularExpression("\\r?\\n"));
    const auto codeLines = scanResult.code.mid(start, end - start).split('\n');
    const bool programBlock = marked && lines.contains(programMarker);
    QJsonObject motors, sensors;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const auto &line = lines[i];
        const auto text = line.trimmed();
        const bool declaration = !line.startsWith(' ') && !line.startsWith('\t') &&
                                 !codeLines[i].trimmed().isEmpty() && assignment(text, scanResult.code, programBlock);
        if (!marked && !declaration) break;
        if (!declaration) continue;
        const auto match = portAssignment().match(text);
        const auto name = match.captured(1), value = match.captured(2);
        const int port = value.contains('.') ? value.back().unicode() - 'A' + 1 : value.toInt();
        if (port < 1 || port > 8) continue;
        auto kind = match.captured(3);
        if (kind.isEmpty()) {
            const auto escaped = QRegularExpression::escape(name);
            const auto motor = QRegularExpression("\\b(?:motor|servo)\\.\\w+\\s*\\(\\s*" + escaped + "\\s*[,)]").match(scanResult.code).hasMatch();
            const auto namedMotor = QRegularExpression("^(?:m\\d|motor|мотор)|(?:^|_)motor(?:_|$)", QRegularExpression::CaseInsensitiveOption).match(name).hasMatch();
            kind = motor || namedMotor ? "Motor" : "Sensor";
        }
        auto &names = kind == "Motor" ? motors : sensors;
        const auto key = kind == "Motor" ? ZMRobotData::portName(port - 1) : QString::number(port);
        const auto existing = names.value(key).toString();
        if (robot["controller"] == "SPIKE" && !existing.isEmpty() && existing.split(", ").contains(name)) continue;
        names[key] = existing.isEmpty() ? name : existing + ", " + name;
    }
    if (!marked && motors.isEmpty() && sensors.isEmpty()) return {};
    return {{"motorNames", motors}, {"sensorNames", sensors}};
}

PortDeclarationUpdate PythonPortDeclarations::synchronize(const QString &input, const QJsonObject &robot, bool programOwned) {
    PortDeclarationUpdate result{input, {}, false};
    const auto inputScan = scan(input);
    if (!programOwned && inputScan.markers.size() == 2 && inputScan.markers[0].opening && !inputScan.markers[1].opening &&
        input.mid(inputScan.markers[0].start, inputScan.markers[1].end - inputScan.markers[0].start).contains(programMarker)) return result;
    // Older E6 files predate the ownership marker. Model binding must not
    // overwrite program aliases. The Connections dialog uses programOwned=true
    // for explicit changes, including clearing the last port.
    if (!programOwned && robot["controller"] == "E6" && inputScan.markers.size() == 2 &&
        inputScan.markers[0].opening && !inputScan.markers[1].opening) {
        const auto saved = readNames(input, robot);
        if (!saved["motorNames"].toObject().isEmpty() || !saved["sensorNames"].toObject().isEmpty())
            return result;
    }
    const auto values = aliases(robot, &result.error);
    if (!result.error.isEmpty()) return result;
    const bool spike = robot["controller"] == "SPIKE";
    const auto portName = ControllerProfile::pybricks(robot) ? QStringLiteral("Port") : QStringLiteral("port");
    if (spike && !values.isEmpty() && !importedBindings(inputScan.code).contains(portName) &&
            !conflict(withoutImports(inputScan.code), QList<Alias>{{portName, {}, 0}}).isEmpty()) {
        result.error = QStringLiteral("Имя %1 уже объявлено вручную. Освободи это имя для настройки портов SPIKE.").arg(portName);
        return result;
    }
    const auto source = ensureImports(input, robot, !values.isEmpty());
    result.text = source;
    const auto scanned = scan(source);
    int start = -1, end = -1;
    if (!scanned.markers.isEmpty()) {
        if (scanned.markers.size() != 2 || !scanned.markers[0].opening || scanned.markers[1].opening) {
            result.error = "В файле повреждён или повторён блок настроек портов Python. Восстанови пару разделителей."; result.text = input; return result;
        }
        start = scanned.markers[0].start; end = scanned.markers[1].end;
    } else {
        // Adopt the extension's contiguous, manually written device block.
        for (int offset = 0; offset < source.size();) {
            int stop = source.indexOf('\n', offset); if (stop < 0) stop = source.size();
            const auto line = source.mid(offset, stop - offset).trimmed();
            if (!scanned.code.mid(offset, stop - offset).trimmed().isEmpty() && source[offset] != ' ' && source[offset] != '\t' && assignment(line, scanned.code)) {
                if (start < 0) start = offset;
                end = stop > offset && source[stop - 1] == '\r' ? stop - 1 : stop;
            } else if (start >= 0) break;
            offset = stop + 1;
        }
    }
    if (start < 0 && values.isEmpty() && !programOwned) { result.changed = result.text != input; return result; }
    QStringList preserved;
    if (start >= 0) {
        const auto lines = source.mid(start, end - start).split(QRegularExpression("\\r?\\n"));
        const bool programBlock = lines.contains(programMarker);
        for (const auto &line : lines)
            if (!line.trimmed().isEmpty() && line.trimmed() != beginMarker && line.trimmed() != endMarker && line.trimmed() != programMarker && !assignment(line.trimmed(), scanned.code, programBlock)) preserved.append(line);
    }
    auto code = scanned.code;
    if (start >= 0) blank(code, start, end);
    const auto bindings = importedBindings(code);
    for (const auto &alias : values) if (bindings.contains(alias.name)) {
        result.error = "Имя «" + alias.name + "» уже импортировано вне блока портов."; result.text = input; return result;
    }
    // Preserved non-device settings remain user declarations even inside the markers.
    result.error = conflict(code + '\n' + scan(preserved.join('\n')).code, values);
    if (!result.error.isEmpty()) { result.text = input; return result; }
    const QString eol = source.contains("\r\n") ? "\r\n" : "\n";
    QStringList lines{beginMarker};
    if (programOwned) lines << programMarker;
    for (const auto &alias : values) lines << (spike
        ? QString("%1 = %2.%3  # устройство подключено на порт %4 %5")
            .arg(alias.name, portName, QString(QChar('A' + alias.port - 1)), alias.kind).arg(alias.port)
        : QString("%1 = %2  # устройство подключено на порт %3 %2").arg(alias.name).arg(alias.port).arg(alias.kind));
    lines << preserved << endMarker;
    const auto block = lines.join(eol);
    if (start >= 0) result.text.replace(start, end - start, block);
    else {
        const int offset = preamble(source, scanned.code).body;
        const auto prefix = offset > 0 && source[offset - 1] != '\n' && source[offset - 1] != QChar::ByteOrderMark ? eol : QString();
        result.text.insert(offset, prefix + block + eol + eol);
    }
    result.changed = result.text != input;
    return result;
}
} // namespace studio
