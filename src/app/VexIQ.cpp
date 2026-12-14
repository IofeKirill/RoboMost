#include "VexIQ.h"

#include <QMap>
#include <QHash>
#include <QPainter>
#include <QPixmap>
#include <QSet>
#include <QStringList>
#include <algorithm>

namespace studio::VexIQ {
namespace {

struct Device {
    QString kind;
    QString name;
    QString type;
    QString arguments;
    int port = 0;
};

QString declaration(const Device &device, bool python, bool qualified = true) {
    if (python) return device.name + " = " + (qualified ? "vex." : "") + device.type + '(' + device.arguments + ')';
    const auto type = (qualified ? "vex::" : "") + device.type + ' ' + device.name;
    return device.arguments.isEmpty() ? type + ';' : type + '(' + device.arguments + ");";
}

QString argument(const QJsonObject &arg, const QJsonObject &enums, bool python) {
    const auto value = arg.value("default");
    const auto type = arg.value("type").toString();
    if (type == "Port" || type == "Callback" || type == "Symbol") return value.toString();
    for (const auto &entry : enums.value(type).toArray()) {
        const auto choice = entry.toArray();
        const auto id = choice.at(0).toString();
        if (id == value.toString())
            return python ? choice.at(2).toString() : type == "Color" ? "colorType::" + id : id;
    }
    if (value.isBool() && python) return value.toBool() ? "True" : "False";
    const auto json = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
    return QString::fromUtf8(json.mid(1, json.size() - 2));
}

Device portDevice(const QJsonObject &types, const QString &kind, int port, const QString &alias,
                  bool reversed, bool python) {
    const auto type = types.value(kind).toArray().at(python ? 1 : 0).toString();
    const auto number = QString::number(port);
    QString arguments = (python ? "vex.Ports.PORT" : "vex::PORT") + number;
    if (kind == "motor") arguments += python ? (reversed ? ", True" : ", False") : (reversed ? ", true" : ", false");
    return {kind, alias.isEmpty() ? kind + '_' + number : alias, type, arguments, port};
}

QList<Device> devicesFor(const QJsonObject &types, const QJsonObject &robot, bool python) {
    QList<Device> devices;
    QMap<int, QJsonObject> sensors;
    for (const auto &value : robot.value("sensors").toArray()) {
        const auto sensor = value.toObject();
        sensors.insert(sensor.value("port").toInt(), sensor);
    }
    const auto motorTypes = robot.value("motorTypes").toObject();
    const auto motorNames = robot.value("motorNames").toObject();
    const auto reverse = robot.value("vexMotorReverse").toObject();
    const auto left = drivePorts(robot, true), right = drivePorts(robot, false);
    QMap<int, QString> motors;
    for (int port = 1; port <= 12; ++port) {
        const QString label(QChar('A' + port - 1));
        if (motorTypes.value(label) == "large") {
            const auto motor = portDevice(types, "motor", port, motorNames.value(label).toString(),
                reverse.value(QString::number(port)).toBool(right.contains(port)), python);
            devices.append(motor);
            motors.insert(port, motor.name);
        } else if (const auto sensor = sensors.value(port); !sensor.isEmpty()) {
            const auto kind = sensorDevice(sensor);
            if (!types.contains(kind)) continue;
            const auto alias = sensor.value("name").toString(robot.value("sensorNames").toObject().value(QString::number(port)).toString());
            devices.append(portDevice(types, kind, port, alias, false, python));
        }
    }
    devices.append({"controller", "controller_1", python ? "Controller" : "controller", {}});
    const bool iq2 = robot.value("controller") == "IQ2";
    if (iq2)
        devices.append({"inertial", "inertial_1", python ? "Inertial" : "inertial",
            !python && robot.value("vexInertialDirection") == "left" ? QStringLiteral("vex::turnType::left") : QString()});
    const auto motorArguments = [&](const QJsonArray &ports) {
        QStringList names;
        for (const auto &port : ports) {
            const auto name = motors.value(port.toInt());
            if (name.isEmpty() || names.contains(name)) return QStringList{};
            names.append(name);
        }
        return names;
    };
    const auto groupType = python ? QStringLiteral("MotorGroup") : QStringLiteral("motor_group");
    const auto groups = robot.value("vexMotorGroups").toObject();
    for (int group = 1; group <= 4; ++group) {
        const auto number = QString::number(group);
        const auto names = motorArguments(groups.value(number).toArray());
        if (names.size() >= 2)
            devices.append({"motorGroup", "motor_group_" + number, groupType, names.join(", "), group});
    }
    const auto leftNames = motorArguments(left), rightNames = motorArguments(right);
    QSet<QString> wheelNames;
    for (const auto &name : leftNames + rightNames) wheelNames.insert(name);
    if (!leftNames.isEmpty() && leftNames.size() == rightNames.size() && leftNames.size() <= 2 &&
        wheelNames.size() == leftNames.size() + rightNames.size()) {
        const auto side = [&](const QString &name, const QStringList &names) {
            if (names.size() == 1) return names.first();
            devices.append({"", name, groupType, names.join(", ")});
            return name;
        };
        const auto wheels = side("drive_left", leftNames) + ", " + side("drive_right", rightNames);
        const auto dimensions = python ? QStringLiteral(", 200, 145.3966, 101.6, vex.MM, 1")
                                       : QStringLiteral(", 200, 145.3966, 101.6, vex::mm, 1");
        devices.append({"drive", "drive", python ? "DriveTrain" : "drivetrain", wheels + dimensions});
        if (iq2)
            devices.append({"smartdrive", "smart_drive", python ? "SmartDrive" : "smartdrive",
                            wheels + ", inertial_1" + dimensions});
    }
    return devices;
}

bool validName(const QString &name) {
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z][A-Za-z_0-9]*$"));
    static const auto reserved = QStringLiteral(
        "and as assert auto await bool break Brain brain case catch char class const constexpr continue def default del delete "
        "do double elif else enum except explicit extern False false finally float for from global goto if import in inline int "
        "is lambda long main namespace new None nonlocal not nullptr operator or pass print private protected public raise "
        "register return short signed sizeof static struct super switch template this throw True true try typedef typename "
        "union unsigned using vex virtual void volatile while with yield").split(' ');
    return identifier.match(name).hasMatch() && !reserved.contains(name);
}

QString commandSection(const QString &category, const QString &device) {
    if (device == "motor" || device == "pneumatic") return category;
    if (device == "motorGroup") return category + " / " + QStringLiteral("Группы моторов");
    if (device == "distance" || device == "sonar") return category + " / " + QStringLiteral("Расстояние");
    if (device == "optical" || device == "color") return category + " / " + QStringLiteral("Линия и цвет");
    if (device == "bumper" || device == "touchled") return category + " / " + QStringLiteral("Касание");
    if (device == "gyro" || device == "inertial") return category + " / " + QStringLiteral("Курс и наклон");
    if (device == "vision" || device == "aivision") return category + " / " + (device == "vision" ? "Vision" : "AI Vision");
    return {};
}

QString commandFolder(const QString &category, const QString &device, const QString &id,
                      const QString &section) {
    if (device == "motor") {
        static const QSet<QString> movement{"spin", "stop", "spinFor", "spinTo", "stopping", "overTime",
            "done", "spinning", "timeout"};
        return category + " / " + (movement.contains(id.section('.', -1))
            ? QStringLiteral("Вращение и остановка") : QStringLiteral("Скорость и положение"));
    }
    if (device == "drive" || device == "smartdrive") return category + " / " +
        (id.contains("speed", Qt::CaseInsensitive) || id.endsWith(".stop")
             ? QStringLiteral("Скорость и остановка") : QStringLiteral("Прямая и поворот"));
    if (device == "pneumatic") return category + " / " + (id.contains("pump", Qt::CaseInsensitive)
        ? QStringLiteral("Насос") : QStringLiteral("Цилиндры"));
    if (device == "controller") return category + " / " + (id.contains(".axis") ? QStringLiteral("Стики") : QStringLiteral("Кнопки"));
    if (category == "Экран и звук") return category + " / " +
        (id.contains("sound", Qt::CaseInsensitive) || id.contains("tone", Qt::CaseInsensitive) ||
         id.contains("note", Qt::CaseInsensitive) ? QStringLiteral("Звук") : QStringLiteral("Экран"));
    return section.isEmpty() ? category : section;
}

bool basicCommand(const QJsonObject &command, bool configured, bool iq2) {
    const auto id = command.value("id").toString();
    const auto device = command.value("device").toString();
    if (!command.value("basic").toBool() || device == "motorGroup" || device == "smartdrive" ||
        id == "vex.motor.spinTo" || id == "vex.drive.turnNow" || id == "vex.inertial.setRotation" ||
        id == "vex.inertial.orientation" || id == "vex.inertial.acceleration" || id == "vex.inertial.gyroRate" ||
        id == "vex.optical.detected" || id == "vex.color.detected" || id == "vex.color.color" ||
        id == "vex.vision.snapshotConfigured" || id.endsWith("extend1") || id.endsWith("extend2") ||
        id.endsWith("retract1") || id.endsWith("retract2")) return false;
    return configured || (iq2 ? device != "color" && device != "sonar" && device != "gyro"
                              : device != "optical" && device != "distance");
}

QString browserTitle(const QString &id, const QString &fallback) {
    static const QHash<QString, QString> names{
        {"vex.distance.distance", QStringLiteral("Измерить расстояние")},
        {"vex.distance.detected", QStringLiteral("Объект обнаружен?")},
        {"vex.optical.brightness", QStringLiteral("Измерить яркость")},
        {"vex.optical.hue", QStringLiteral("Прочитать оттенок")},
        {"vex.optical.detected", QStringLiteral("Объект рядом с датчиком?")},
        {"vex.optical.matches", QStringLiteral("Датчик видит заданный цвет?")},
        {"vex.optical.led", QStringLiteral("Подсветка датчика")},
        {"vex.optical.power", QStringLiteral("Задать яркость подсветки датчика")},
        {"vex.optical.detectedEvent", QStringLiteral("При обнаружении объекта")},
        {"vex.bumper.pressing", QStringLiteral("Датчик нажат?")},
        {"vex.bumper.pressed", QStringLiteral("При нажатии датчика")},
        {"vex.bumper.released", QStringLiteral("При отпускании датчика")},
        {"vex.gyro.heading", QStringLiteral("Прочитать курс")},
        {"vex.gyro.rotation", QStringLiteral("Прочитать угол поворота")},
        {"vex.gyro.calibrating", QStringLiteral("Датчик калибруется?")},
        {"vex.gyro.calibrate", QStringLiteral("Калибровать датчик")},
        {"vex.gyro.resetHeading", QStringLiteral("Обнулить курс")},
        {"vex.gyro.setHeading", QStringLiteral("Задать курс")},
        {"vex.gyro.setRotation", QStringLiteral("Задать угол поворота")},
        {"vex.gyro.resetRotation", QStringLiteral("Обнулить угол поворота")},
        {"vex.gyro.changed", QStringLiteral("При изменении курса")},
    };
    return names.value(id, fallback);
}

} // namespace

DeclarationUpdate synchronizeDeclarations(const QString &source, const QJsonObject &robot, bool python) {
    if (!matches(robot)) return {source, {}};
    const QDir root(ApplicationPaths::dataDirectory());
    const auto types = catalogueData(root.filePath("resources/blocks/vex-catalog.js")).value("devices").toObject();
    if (types.isEmpty()) return {source, QStringLiteral("Не удалось прочитать список устройств VEX IQ.")};
    const auto marker = declarationMarker(python);
    const auto begin = marker + "begin", end = marker + "end";
    const auto block = generatedDeclarations(source, python);
    if (source.count(begin) != source.count(end) || source.count(begin) > 1 || (source.contains(begin) && !block.hasMatch()))
        return {source, QStringLiteral("Проверь границы раздела устройств VEX IQ в коде.")};
    QString manual = source;
    if (block.hasMatch()) manual.remove(block.capturedStart(), block.capturedLength());
    QSet<QString> names;
    QStringList lines;
    for (const auto &device : devicesFor(types, robot, python)) {
        if (!validName(device.name) || names.contains(device.name))
            return {source, QStringLiteral("Укажи уникальное имя для устройства «%1».").arg(device.name)};
        names.insert(device.name);
        const auto name = QRegularExpression::escape(device.name);
        QString pattern = python ? QStringLiteral(R"((?m)^%1[ \t]*=)")
            : QStringLiteral(R"((?m)^(?:(?:static|inline)[ \t]+)*(?:vex::)?%1[ \t]+%2\s*[({=;])");
        pattern = python ? pattern.arg(name) : pattern.arg(QRegularExpression::escape(device.type), name);
        const auto existing = QRegularExpression(pattern).match(manual);
        if (existing.hasMatch()) {
            // Old projects can already have a compatible hand-written declaration.
            if (device.port && device.kind != "motorGroup") {
                const auto port = QRegularExpression(QStringLiteral(R"(\bPORT(\d+)\b)")).match(
                    manual.mid(existing.capturedEnd(), manual.indexOf('\n', existing.capturedEnd()) - existing.capturedEnd()));
                if (port.hasMatch() && port.captured(1).toInt() != device.port)
                    return {source, QStringLiteral("Имя «%1» уже объявлено для другого порта.").arg(device.name)};
            }
            continue;
        }
        lines << declaration(device, python);
    }
    const auto newline = source.contains("\r\n") ? QStringLiteral("\r\n") : QStringLiteral("\n");
    if (python && !lines.isEmpty()) lines.prepend("import vex");
    if (!python) {
        static const QRegularExpression brain(R"((?m)^[ \t]*(?:(?:static|inline|extern)[ \t]+)*(?:vex::)?brain[ \t]+Brain[ \t]*[;{=(])");
        static const QRegularExpression usingVex(R"((?m)^[ \t]*using[ \t]+namespace[ \t]+vex[ \t]*;)");
        if (!brain.match(manual).hasMatch()) lines.prepend("vex::brain Brain;");
        if (!usingVex.match(manual).hasMatch()) lines.prepend("using namespace vex;");
    }
    if (!lines.isEmpty()) {
        lines.prepend(begin);
        lines.append(end);
    }
    const auto replacement = lines.isEmpty() ? QString() : lines.join(newline) + newline;
    if (block.hasMatch()) {
        auto updated = source;
        updated.replace(block.capturedStart(), block.capturedLength(), replacement);
        return {updated, {}};
    }
    if (replacement.isEmpty()) return {source, {}};
    const auto preamble = QRegularExpression(python
        ? QStringLiteral(R"((?m)^(?:brain[ \t]*=[ \t]*(?:vex\.)?Brain\([^\r\n]*\)|(?:from[ \t]+vex[ \t]+import\b|import[ \t]+vex\b)[^\r\n]*)[ \t]*(?:\r?\n|$))")
        : QStringLiteral(R"vex((?m)^(?:(?:vex::)?brain[ \t]+Brain[ \t]*;|#[ \t]*include[ \t]*[<"]vex\.h[>"][^\r\n]*)[ \t]*(?:\r?\n|$))vex"));
    auto headers = preamble.globalMatch(source);
    qsizetype insertion = 0;
    while (headers.hasNext()) insertion = headers.next().capturedEnd();
    auto updated = source;
    QString prefix;
    if (!insertion && !python) prefix = "#include \"vex.h\"" + newline;
    if (!insertion && python && !source.trimmed().isEmpty()) {
        // Insert below a module docstring, encoding cookie and future imports.
        static const QRegularExpression leading(QStringLiteral(R"re(\A(?:(?:[ \t]*(?:\#.*)?\r?\n)|(?:[rRuU]?(?:"""[\s\S]*?"""|'''[\s\S]*?''')[ \t]*\r?\n)|(?:from[ \t]+__future__[ \t]+import[^\r\n]*(?:\r?\n|$)))*)re"));
        insertion = leading.match(source).capturedEnd();
    }
    if (insertion && source.at(insertion - 1) != '\n') prefix += newline;
    updated.insert(insertion, prefix + replacement + newline);
    return {updated, {}};
}

QJsonArray catalogue(const QString &path, const QJsonObject &robot, bool python) {
    const auto root = catalogueData(path);
    const auto enums = root.value("enums").toObject();
    const auto types = root.value("devices").toObject();
    const auto devices = devicesFor(types, robot, python);
    QJsonObject categories;
    for (const auto &value : root.value("categories").toArray()) {
        const auto category = value.toObject();
        categories[category.value("id").toString()] = category.value("name");
    }
    const bool iq2 = robot.value("controller") != "IQ1";
    const int generation = iq2 ? 2 : 1;
    QJsonArray rows;
    for (const auto &value : root.value("commands").toArray()) {
        const auto command = value.toObject();
        const auto id = command.value("id").toString();
        const auto pattern = command.value(python ? "python" : "cpp").toString();
        if (pattern.isEmpty() || command.value("generation").toInt(generation) != generation) continue;
        const auto kind = command.value("device").toString();
        const auto description = command.value("title").toString();
        const auto category = categories.value(command.value("category").toString()).toString();
        const auto args = command.value("args").toArray();
        QList<Device> targets;
        for (const auto &device : devices)
            if (!kind.isEmpty() && device.kind == kind) targets.append(device);
        const bool available = kind.isEmpty() || !targets.isEmpty();
        if (targets.isEmpty()) {
            const auto entry = types.value(kind).toArray();
            if (!entry.isEmpty()) targets.append(portDevice(types, kind, entry.at(4).toString().toInt(), {}, false, python));
            else if (kind == "motorGroup") targets.append({kind, "motor_group_1", {}, {}, 1});
            else if (kind == "drive") targets.append({kind, "drive", {}, {}});
            else if (kind == "smartdrive") targets.append({kind, "smart_drive", {}, {}});
            else targets.append(Device{});
        }
        for (int i = 0; i < targets.size(); ++i) {
            const auto &device = targets.at(i);
            auto snippet = pattern;
            snippet.replace('@', device.name);
            auto displayCode = snippet;
            const auto call = snippet.section('(', 0, 0);
            QString signature = call.startsWith(device.name + '.') || call.startsWith("Brain.") ||
                call.startsWith("brain.") || call == "wait" ? call : description;
            QStringList parameters;
            for (int index = args.size() - 1; index >= 0; --index) {
                const auto parameter = args.at(index).toObject();
                snippet.replace("$" + QString::number(index), argument(parameter, enums, python));
                displayCode.replace("$" + QString::number(index), parameter.value("name").toString());
                if (parameter.value("type") != "Port" && parameter.value("type") != "MotorGroup")
                    parameters.prepend(parameter.value("name").toString());
            }
            if (signature != description && snippet.contains('(')) signature += '(' + parameters.join(", ") + ')';
            const auto code = python ? snippet : snippet + ';';
            const auto suffix = targets.size() > 1 ? QStringLiteral(".port%1").arg(device.port) : QString();
            const auto section = commandSection(category, kind);
            const auto folder = commandFolder(category, kind, id, section);
            rows.append(QJsonObject{{"id", i == 0 ? id : id + suffix}, {"category", folder},
                {"displayCode", displayCode}, {"title", description}, {"name", signature.section('(', 0, 0)}, {"signature", signature}, {"snippet", code},
                {"description", description}, {"device", kind}, {"operation", id.section('.', -1)},
                {"vexSection", section}, {"vexTarget", kind + ':' + QString::number(device.port)},
                {"vexTargetName", device.name}, {"vexPort", kind == "motorGroup" ? 0 : device.port},
                {"requiresVexConfiguration", !available},
                {"example", device.type.isEmpty() ? code : declaration(device, python) + "\n" + code},
                {"basic", basicCommand(command, available, iq2)}});
        }
    }
    return rows;
}

QString browserActionId(QString id) {
    static const QRegularExpression portSuffix(QStringLiteral(R"(\.port\d+$)"));
    id.remove(portSuffix);
    static const QHash<QString, QString> equivalents{
        {"vex.sonar.distance", "vex.distance.distance"},
        {"vex.sonar.detected", "vex.distance.detected"},
        {"vex.sonar.distanceUnits", "vex.distance.distanceUnits"},
        {"vex.sonar.installed", "vex.distance.installed"},
        {"vex.color.brightness", "vex.optical.brightness"},
        {"vex.color.hue", "vex.optical.hue"},
        {"vex.color.detected", "vex.optical.detected"},
        {"vex.color.matches", "vex.optical.matches"},
        {"vex.color.led", "vex.optical.led"},
        {"vex.color.power", "vex.optical.power"},
        {"vex.color.objectDetected", "vex.optical.detectedEvent"},
        {"vex.color.installed", "vex.optical.installed"},
        {"vex.touchled.pressing", "vex.bumper.pressing"},
        {"vex.touchled.pressed", "vex.bumper.pressed"},
        {"vex.touchled.released", "vex.bumper.released"},
        {"vex.touchled.installed", "vex.bumper.installed"},
        {"vex.inertial.heading", "vex.gyro.heading"},
        {"vex.inertial.rotation", "vex.gyro.rotation"},
        {"vex.inertial.calibrating", "vex.gyro.calibrating"},
        {"vex.inertial.calibrate", "vex.gyro.calibrate"},
        {"vex.inertial.reset", "vex.gyro.resetHeading"},
        {"vex.inertial.setHeading", "vex.gyro.setHeading"},
        {"vex.inertial.setRotation", "vex.gyro.setRotation"},
        {"vex.inertial.resetRotation", "vex.gyro.resetRotation"},
        {"vex.inertial.changed", "vex.gyro.changed"},
        {"vex.inertial.installed", "vex.gyro.installed"},
    };
    return equivalents.value(id, id);
}

BrowserCatalogue browserCatalogue(const QJsonArray &catalogue, bool showAll,
                                  const QMap<QString, QString> &requested) {
    BrowserCatalogue result;
    for (const auto &value : catalogue) {
        const auto command = value.toObject();
        const auto section = command.value("vexSection").toString();
        if (section.isEmpty() || command.value("requiresVexConfiguration").toBool()) continue;
        auto &options = result.selectors[section].options;
        const auto target = command.value("vexTarget").toString();
        if (std::none_of(options.cbegin(), options.cend(), [&](const CommandTarget &entry) { return entry.id == target; }))
            options.append({target, command.value("vexTargetName").toString(), command.value("vexPort").toInt()});
    }
    for (auto it = result.selectors.begin(); it != result.selectors.end(); ++it) {
        auto &selector = it.value();
        std::stable_sort(selector.options.begin(), selector.options.end(),
                         [](const CommandTarget &a, const CommandTarget &b) { return a.port < b.port; });
        const auto choice = requested.value(it.key());
        const auto selected = std::find_if(selector.options.cbegin(), selector.options.cend(),
                                           [&](const CommandTarget &entry) { return entry.id == choice; });
        selector.selected = selected == selector.options.cend() ? selector.options.first().id : selected->id;
    }
    QHash<QString, qsizetype> rowById;
    for (const auto &value : catalogue) {
        auto command = value.toObject();
        const auto section = command.value("vexSection").toString();
        const auto selector = result.selectors.constFind(section);
        if (selector != result.selectors.cend() &&
            (command.value("requiresVexConfiguration").toBool() ||
             command.value("vexTarget").toString() != selector->selected)) continue;
        const auto id = browserActionId(command.value("id").toString());
        command["id"] = id;
        command["title"] = browserTitle(id, command.value("title").toString());
        if (!showAll && command.value("device") == "motor") command["category"] = section;
        const auto row = rowById.constFind(id);
        if (row == rowById.cend()) {
            rowById.insert(id, result.commands.size());
            result.commands.append(command);
        } else if (command.value("basic").toBool() && !result.commands.at(*row).toObject().value("basic").toBool()) {
            result.commands.replace(*row, command);
        }
    }
    return result;
}

QIcon commandIcon(const QJsonObject &command, const QColor &color) {
    const auto operation = command.value("operation").toString();
    const auto device = command.value("device").toString();
    constexpr int size = 36;
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 18.0, size / 18.0);
    painter.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const auto arrow = [&](bool right) {
        const int tip = right ? 15 : 3, tail = right ? 11 : 7;
        painter.drawLine(3, 9, 15, 9);
        painter.drawLine(tip, 9, tail, 5);
        painter.drawLine(tip, 9, tail, 13);
    };
    if (operation == "spin" || operation == "drive") {
        painter.setBrush(color);
        painter.drawPolygon(QPolygonF{{5, 3}, {14, 9}, {5, 15}});
    } else if (operation == "stop") {
        painter.setBrush(color);
        painter.drawRoundedRect(QRectF(4, 4, 10, 10), 1.2, 1.2);
    } else if (operation.startsWith("extend") || operation.startsWith("retract")) {
        arrow(operation.startsWith("extend"));
    } else if (operation.startsWith("pump")) {
        painter.drawEllipse(QRectF(3, 3, 12, 12));
        painter.drawLine(6, 9, 12, 9);
        if (operation == "pumpOn") painter.drawLine(9, 6, 9, 12);
    } else if (operation == "hue" || operation == "matches" || operation == "color" || operation == "rgb") {
        painter.drawEllipse(QPointF(9, 5.5), 2.8, 2.8);
        painter.drawEllipse(QPointF(5.5, 11.5), 2.8, 2.8);
        painter.drawEllipse(QPointF(12.5, 11.5), 2.8, 2.8);
    } else if (operation == "brightness" || device == "color" || device == "optical") {
        painter.drawEllipse(QPointF(9, 9), 3, 3);
        for (const auto &stroke : {QLine(9, 2, 9, 4), QLine(9, 14, 9, 16), QLine(2, 9, 4, 9), QLine(14, 9, 16, 9)})
            painter.drawLine(stroke);
    } else if (device == "sonar" || device == "distance" || operation == "distance") {
        painter.drawLine(3, 4, 3, 14);
        painter.drawLine(15, 4, 15, 14);
        painter.drawLine(6, 9, 12, 9);
    } else if (operation == "pressing" || device == "bumper" || device == "touchled") {
        painter.drawRoundedRect(QRectF(3, 10, 12, 5), 1.4, 1.4);
        painter.drawLine(9, 3, 9, 9);
        painter.drawLine(6.5, 6.5, 9, 9);
        painter.drawLine(11.5, 6.5, 9, 9);
    } else if (operation.contains("turn", Qt::CaseInsensitive) || operation.startsWith("spin") ||
               device == "gyro" || device == "inertial" || operation == "position") {
        painter.drawArc(QRectF(3, 3, 11, 11), 35 * 16, 280 * 16);
        painter.drawLine(13, 3, 13, 7);
        painter.drawLine(13, 7, 9, 7);
    } else if (operation.contains("speed", Qt::CaseInsensitive)) {
        painter.drawArc(QRectF(3, 4, 12, 12), 0, 180 * 16);
        painter.drawLine(9, 10, 13, 6);
    } else return {};
    return QIcon(pixmap);
}

} // namespace studio::VexIQ
