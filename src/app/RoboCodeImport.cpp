#include "RoboCodeImport.h"
#include "ProjectBundle.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtEndian>
#include <algorithm>
#include <array>

namespace studio::RoboCodeImport {
namespace {
constexpr int MaxProjectBytes = 2 * 1024 * 1024;
constexpr int MaxArchiveBytes = 64 * 1024 * 1024;
constexpr int MaxBlocks = 4000;
constexpr int MaxDepth = 256;

bool fail(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}

quint16 read16(const QByteArray &bytes, int offset) {
    return qFromLittleEndian<quint16>(bytes.constData() + offset);
}

quint32 read32(const QByteArray &bytes, int offset) {
    return qFromLittleEndian<quint32>(bytes.constData() + offset);
}

quint32 checksum(const QByteArray &bytes) {
    static const auto table = [] {
        std::array<quint32, 256> values{};
        for (unsigned i = 0; i < values.size(); ++i) {
            quint32 value = i;
            for (int bit = 0; bit < 8; ++bit)
                value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
            values[i] = value;
        }
        return values;
    }();
    quint32 value = 0xffffffffu;
    for (unsigned char byte : bytes)
        value = (value >> 8) ^ table[(value ^ byte) & 255];
    return value ^ 0xffffffffu;
}

// Read the requested root entry without extracting any files to disk.
QByteArray archiveEntry(const QByteArray &archive, const QByteArray &name) {
    constexpr quint32 EndSignature = 0x06054b50, CentralSignature = 0x02014b50, LocalSignature = 0x04034b50;
    constexpr int EndSize = 22, CentralSize = 46, LocalSize = 30;
    int end = int(archive.size()) - EndSize;
    const int minimumEnd = std::max(0, end - 65535);
    for (; end >= minimumEnd; --end)
        if (read32(archive, end) == EndSignature && end + EndSize + read16(archive, end + 20) == archive.size())
            break;
    if (end < minimumEnd || read16(archive, end + 4) || read16(archive, end + 6) ||
        read16(archive, end + 8) != read16(archive, end + 10))
        return {};
    const quint32 directorySize = read32(archive, end + 12), directory = read32(archive, end + 16);
    if (quint64(directory) + directorySize != quint64(end))
        return {};
    int entry = int(directory);
    QByteArray project;
    for (unsigned i = 0; i < read16(archive, end + 10); ++i) {
        if (entry > end - CentralSize || read32(archive, entry) != CentralSignature)
            return {};
        const int nameLength = read16(archive, entry + 28);
        const int next = entry + CentralSize + nameLength + read16(archive, entry + 30) + read16(archive, entry + 32);
        if (next > end || read16(archive, entry + 34))
            return {};
        if (archive.mid(entry + CentralSize, nameLength) == name) {
            const quint16 flags = read16(archive, entry + 8), method = read16(archive, entry + 10);
            const quint32 crc = read32(archive, entry + 16), compressed = read32(archive, entry + 20);
            const quint32 size = read32(archive, entry + 24), localOffset = read32(archive, entry + 42);
            if (!project.isEmpty() || (flags & ~0x080eu) || (method != 0 && method != 8) ||
                !size || size > MaxProjectBytes || !compressed || compressed > MaxProjectBytes ||
                quint64(localOffset) + LocalSize > directory)
                return {};
            const int local = int(localOffset);
            if (read32(archive, local) != LocalSignature || read16(archive, local + 6) != flags ||
                read16(archive, local + 8) != method || read16(archive, local + 26) != nameLength)
                return {};
            if (!(flags & 8) && (read32(archive, local + 14) != crc ||
                read32(archive, local + 18) != compressed || read32(archive, local + 22) != size))
                return {};
            const int stream = local + LocalSize + nameLength + read16(archive, local + 28);
            if (quint64(stream) + compressed > directory ||
                archive.mid(local + LocalSize, nameLength) != name)
                return {};
            const auto payload = archive.mid(stream, int(compressed));
            project = method == 0 ? payload : ProjectBundle::inflateRawProject(payload, int(size));
            if (project.size() != int(size) || checksum(project) != crc)
                return {};
        }
        entry = next;
    }
    return entry == end ? project : QByteArray{};
}

QString valueText(const QJsonValue &value) {
    if (value.isDouble())
        return QString::number(value.toDouble(), 'g', 16);
    if (value.isBool())
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return value.toString();
}

QString fieldValue(const QJsonObject &block, const QString &name) {
    return valueText(block.value("fields").toObject().value(name).toArray().at(0));
}

QString normalizedController(QString controller) {
    static const QRegularExpression separators("[\\s_-]");
    controller = controller.toUpper();
    controller.remove(separators);
    if (controller.endsWith("RCU")) controller.chop(3);
    return controller;
}

QString controllerFor(const QJsonObject &target) {
    return normalizedController(target.value("robotType").toString());
}

const QSet<QString> directTypes{
    "control_wait", "control_repeat", "control_forever", "control_if", "control_if_else",
    "control_repeat_until", "control_while", "control_wait_until",
    "operator_add", "operator_subtract", "operator_multiply", "operator_divide", "operator_gt",
    "operator_lt", "operator_equals", "operator_and", "operator_or", "operator_not", "operator_random",
    "operator_join", "operator_length", "operator_contains", "operator_letter_of", "operator_round",
    "operator_mathop", "operator_mod", "data_variable", "data_listcontents", "data_setvariableto",
    "data_changevariableby", "data_itemoflist", "data_lengthoflist", "data_listcontainsitem",
    "data_itemnumoflist", "data_addtolist", "data_deleteoflist", "data_deletealloflist",
    "data_insertatlist", "data_replaceitemoflist", "procedures_definition", "procedures_prototype",
    "procedures_call", "argument_reporter_string_number", "argument_reporter_boolean",
};

const QSet<QString> topReporterTypes{
    "data_variable", "data_listcontents", "data_itemoflist", "data_lengthoflist",
    "data_listcontainsitem", "data_itemnumoflist", "argument_reporter_string_number", "argument_reporter_boolean",
};

struct SensorCommand {
    QString type;
    QString portField;
    bool reporter;
    QString valueField;
    QString targetField;
};

// Source keys come from projects exported by the ZMROBO editor.
const QHash<QString, SensorCommand> sensorCommands{
    {"sensor_getTouch", {"rc_touch", "SENSORPORT", true, {}, {}}},
    {"sensor_setColorLamp", {"rc_lamp", "SENSORPORT", false, "COLOR", "C"}},
    {"sensor_setLightSensor", {"rc_light_led", "SENSORPORT", false, "STATE", "ON"}},
    {"sensor_getLightSensorDigital", {"rc_light_digital", "SENSORPORT", true, {}, {}}},
    {"sensor_getLightSensor", {"rc_light_value", "SENSORPORT", true, {}, {}}},
    {"sensor_getUltrasonic", {"rc_sonar", "ULTRASONICPORT", true, {}, {}}},
    {"sensor_getUltrasonicCompare", {"rc_sonar_compare", "PORT", true, "MODE", "OP"}},
    {"sensor_colorDetectionCompare", {"rc_color_is", "PORT", true, "MODE", "C"}},
    {"sensor_colorDetectionMode", {"rc_color_channel", "PORT", true, "MODE", "MODE"}},
    {"sensor_colorDetection", {"rc_color_value", "COLORPORT", true, {}, {}}},
};

class Converter {
  public:
    Converter(const QJsonObject &projectStage, const QJsonObject &robot, QSet<QString> &warnings)
        : stage(projectStage), target(robot), blocks(robot.value("blocks").toObject()),
          warningSet(warnings), xml(&workspace) {}

    bool convert(QJsonObject *result) {
        if (!target.value("blocks").isObject() || blocks.size() > MaxBlocks)
            return false;
        xml.writeStartElement("xml");
        xml.writeDefaultNamespace("http://www.w3.org/1999/xhtml");
        addVariables();
        QStringList roots;
        for (auto it = blocks.constBegin(); it != blocks.constEnd(); ++it) {
            const auto block = it.value().toObject();
            if (block.isEmpty()) return false;
            if (block.value("topLevel").toBool() && !block.value("shadow").toBool()) {
                if (block.value("parent").isString()) return false;
                roots.append(it.key());
            }
        }
        std::stable_sort(roots.begin(), roots.end(), [this](const QString &a, const QString &b) {
            const auto first = blocks.value(a).toObject(), second = blocks.value(b).toObject();
            return first.value("y").toDouble() == second.value("y").toDouble()
                   ? first.value("x").toDouble() < second.value("x").toDouble()
                   : first.value("y").toDouble() < second.value("y").toDouble();
        });
        for (const auto &id : roots) {
            const auto opcode = blocks.value(id).toObject().value("opcode").toString();
            const bool reporter = topReporterTypes.contains(opcode) || opcode.startsWith("operator_") ||
                                  sensorCommands.value(opcode).reporter;
            const bool detached = !reporter && opcode != "jmd_start" && opcode != "procedures_definition";
            if (detached) warningSet.insert("Отдельные блоки без запуска сохранены отключёнными.");
            writeChain(id, 0, true, detached, reporter);
        }
        for (auto it = blocks.constBegin(); it != blocks.constEnd(); ++it) {
            const auto block = it.value().toObject();
            if (!visited.contains(it.key()) && !block.value("shadow").toBool())
                warningSet.insert("Неперенесённый блок: " + block.value("opcode").toString().left(160));
        }
        xml.writeEndElement();
        if (!valid || xml.hasError()) return false;
        *result = {{"format", "robomost-blocks"}, {"version", 1}, {"platform", "zmrobo"},
                   {"language", "python"}, {"controller", controllerFor(target)},
                   {"name", target.value("name").toString().left(200)},
                   {"workspace", QJsonObject{{"xml", workspace}}}};
        return QJsonDocument(*result).toJson(QJsonDocument::Compact).size() <= MaxProjectBytes;
    }

  private:
    void field(const QString &name, const QString &value, const QString &id = {}) {
        xml.writeStartElement("field");
        xml.writeAttribute("name", name);
        if (!id.isEmpty()) xml.writeAttribute("id", id);
        xml.writeCharacters(value);
        xml.writeEndElement();
    }

    void addVariables() {
        xml.writeStartElement("variables");
        QSet<QString> emitted;
        for (const QString &key : QStringList{"variables", "lists"}) {
            auto values = stage.value(key).toObject();
            const auto local = target.value(key).toObject();
            for (auto it = local.constBegin(); it != local.constEnd(); ++it)
                values.insert(it.key(), it.value());
            for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
                const auto declaration = it.value().toArray();
                if (declaration.isEmpty() || !declaration.at(0).isString() || emitted.contains(it.key())) {
                    valid = false;
                    continue;
                }
                emitted.insert(it.key());
                const bool list = key == "lists";
                const auto initial = declaration.at(1);
                if (list ? !initial.toArray().isEmpty() : (!initial.isUndefined() && initial != QJsonValue(0)))
                    warningSet.insert("Проверьте начальное значение: " + declaration.at(0).toString().left(100));
                xml.writeStartElement("variable");
                xml.writeAttribute("id", it.key());
                if (list) xml.writeAttribute("type", "list");
                xml.writeCharacters(declaration.at(0).toString());
                xml.writeEndElement();
            }
        }
        xml.writeEndElement();
    }

    void literal(const QString &type, const QString &name, const QString &text) {
        xml.writeStartElement("shadow");
        xml.writeAttribute("type", type);
        field(name, text);
        xml.writeEndElement();
    }

    void unsupported(const QString &opcode, const QJsonObject &block) {
        warningSet.insert("Неподдерживаемый блок: " + opcode.left(160));
        field("LABEL", opcode.left(160));
        QJsonObject data{{"type", "Блок RoboCode " + opcode.left(160)}, {"source", block}};
        xml.writeTextElement("data", QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
    }

    void writePrimitive(const QJsonArray &primitive) {
        const int kind = primitive.at(0).toInt();
        const auto text = valueText(primitive.at(1));
        if (kind >= 4 && kind <= 8) {
            literal("math_number", "NUM", text);
        } else if (kind == 9) {
            literal("colour_picker", "COLOUR", text);
        } else if (kind == 10) {
            literal("text", "TEXT", text);
        } else if (kind == 12 || kind == 13) {
            xml.writeStartElement("block");
            xml.writeAttribute("type", kind == 12 ? "data_variable" : "data_listcontents");
            field(kind == 12 ? "VARIABLE" : "LIST", text, primitive.at(2).toString());
            xml.writeEndElement();
        } else {
            xml.writeStartElement("block");
            xml.writeAttribute("type", "rc_saved_expression");
            unsupported(QString("тип значения %1").arg(kind), QJsonObject{{"value", primitive}});
            xml.writeEndElement();
        }
    }

    void input(const QJsonArray &value, const QString &name, bool statement, int depth) {
        auto source = value.at(1);
        if (source.isNull() || source.isUndefined()) source = value.at(2);
        if (source.isUndefined() || source.isNull()) return;
        xml.writeStartElement(statement ? "statement" : "value");
        xml.writeAttribute("name", name);
        if (source.isString()) writeChain(source.toString(), depth + 1, false, false, !statement);
        else if (!statement && source.isArray()) writePrimitive(source.toArray());
        else valid = false;
        xml.writeEndElement();
    }

    void writeFieldsAndInputs(const QJsonObject &block, int depth) {
        const auto fields = block.value("fields").toObject();
        for (auto it = fields.begin(); it != fields.end(); ++it) {
            const auto values = it.value().toArray();
            field(it.key(), valueText(values.at(0)), values.at(1).toString());
        }
        if (const auto mutation = block.value("mutation").toObject(); !mutation.isEmpty()) {
            xml.writeStartElement("mutation");
            for (const auto key : {"proccode", "argumentids", "argumentnames", "argumentdefaults", "warp"})
                if (mutation.value(key).isString() || mutation.value(key).isBool())
                    xml.writeAttribute(key, valueText(mutation.value(key)));
            xml.writeEndElement();
        }
        const auto inputs = block.value("inputs").toObject();
        for (auto it = inputs.begin(); it != inputs.end(); ++it) {
            const bool statement = it.key() == "SUBSTACK" || it.key() == "SUBSTACK2" || it.key() == "custom_block";
            input(it.value().toArray(), it.key(), statement, depth);
        }
    }

    bool writeBody(const QString &opcode, const QJsonObject &block, int depth) {
        if (opcode == "jmd_start") {
            static const QRegularExpression taskName("^task([1-8])$");
            const auto tag = fieldValue(block, "TASK");
            const auto match = taskName.match(tag);
            if (!match.hasMatch()) return false;
            if (match.captured(1) != "1") warningSet.insert("Проверьте задачу RoboCode: " + tag);
            field("TASK", match.captured(1));
        } else if (opcode == "motor_setMotor") {
            const auto motor = fieldValue(block, "MOTORPORT");
            const auto speed = block.value("inputs").toObject().value("VALUE").toArray();
            if (motor.isEmpty() || speed.size() < 2) return false;
            field("M", motor);
            input(speed, "S", false, depth);
        } else if (opcode == "motor_speed_menu") {
            field("NUM", fieldValue(block, "VALUE"));
        } else if (const auto sensor = sensorCommands.value(opcode); !sensor.type.isEmpty()) {
            const auto port = fieldValue(block, sensor.portField);
            if (port.isEmpty()) return false;
            field("P", port);
            if (!sensor.targetField.isEmpty()) {
                auto value = fieldValue(block, sensor.valueField);
                if (sensor.targetField == "OP" && value == "=") value = "==";
                field(sensor.targetField, value);
            }
            if (opcode == "sensor_getUltrasonicCompare")
                input(block.value("inputs").toObject().value("DATA").toArray(), "V", false, depth);
        } else if (directTypes.contains(opcode)) {
            writeFieldsAndInputs(block, depth);
        } else {
            unsupported(opcode, block);
        }
        return true;
    }

    QString blockType(const QString &opcode, bool reporter) const {
        if (opcode == "jmd_start") return "rc_start";
        if (opcode == "motor_setMotor") return "rc_motor_run";
        if (opcode == "motor_speed_menu") return "math_number";
        if (const auto type = sensorCommands.value(opcode).type; !type.isEmpty()) return type;
        if (directTypes.contains(opcode)) return opcode;
        return reporter ? "rc_saved_expression" : "rc_saved_statement";
    }

    void writeChain(QString id, int depth, bool top, bool disabled, bool reporter) {
        if (depth > MaxDepth) {
            valid = false;
            return;
        }
        int open = 0;
        while (valid && !id.isEmpty()) {
            const auto block = blocks.value(id).toObject();
            const auto opcode = block.value("opcode").toString();
            if (opcode.isEmpty() || visited.contains(id)) {
                valid = false;
                break;
            }
            visited.insert(id);
            const auto type = blockType(opcode, reporter);
            const bool shadow = block.value("shadow").toBool() && type != "rc_saved_expression";
            xml.writeStartElement(shadow ? "shadow" : "block");
            ++open;
            xml.writeAttribute("type", type);
            xml.writeAttribute("id", id);
            if (disabled) xml.writeAttribute("disabled", "true");
            if (top) {
                for (const auto axis : {"x", "y"}) {
                    const double position = block.value(axis).toDouble();
                    xml.writeAttribute(axis, QString::number(qRound(qBound(-100000., position, 100000.))));
                }
            }
            if (!writeBody(opcode, block, depth))
                valid = false;
            top = false;
            id = block.value("next").toString();
            if (!id.isEmpty()) {
                if (reporter || shadow || open >= 2 * MaxDepth) {
                    valid = false;
                    break;
                }
                xml.writeStartElement("next");
                ++open;
            }
        }
        while (open-- > 0) xml.writeEndElement();
    }

    QJsonObject stage, target, blocks;
    QSet<QString> visited;
    QSet<QString> &warningSet;
    QString workspace;
    QXmlStreamWriter xml;
    bool valid = true;
};

struct XmlElement {
    QString tag;
    QMap<QString, QString> attributes;
    QString text;
    QList<XmlElement> children;

    XmlElement *child(const QString &tagName, const QString &name = {}) {
        for (auto &item : children)
            if (item.tag == tagName && (name.isEmpty() || item.attributes.value("name") == name))
                return &item;
        return nullptr;
    }

    QString field(const QString &name) {
        const auto *item = child("field", name);
        return item ? item->text : QString{};
    }
};

bool readElement(QXmlStreamReader &reader, XmlElement &element, QSet<QString> &ids, int &blocks, int depth) {
    static const QSet<QString> tags{"xml", "variables", "variable", "block", "shadow", "field", "value",
                                   "statement", "next", "mutation", "arg", "comment", "data"};
    element.tag = reader.name().toString();
    if (depth > 2 * MaxDepth || !tags.contains(element.tag) ||
        (!reader.namespaceUri().isEmpty() && reader.namespaceUri() != QStringLiteral("http://www.w3.org/1999/xhtml")))
        return false;
    for (const auto &attribute : reader.attributes())
        if (attribute.namespaceUri().isEmpty())
            element.attributes.insert(attribute.name().toString(), attribute.value().toString());
    if (element.tag == "block" || element.tag == "shadow") {
        const auto id = element.attributes.value("id");
        if (++blocks > MaxBlocks || element.attributes.value("type").isEmpty() ||
            (!id.isEmpty() && ids.contains(id)))
            return false;
        if (!id.isEmpty()) ids.insert(id);
    }
    if (element.tag == "mutation") {
        for (const auto key : {"argumentids", "argumentnames", "argumentdefaults"})
            if (element.attributes.contains(key) &&
                !QJsonDocument::fromJson(element.attributes.value(key).toUtf8()).isArray())
                return false;
    }
    while (!reader.atEnd()) {
        switch (reader.readNext()) {
        case QXmlStreamReader::StartElement: {
            XmlElement item;
            if (!readElement(reader, item, ids, blocks, depth + 1)) return false;
            element.children.append(std::move(item));
            break;
        }
        case QXmlStreamReader::EndElement: return true;
        case QXmlStreamReader::Characters:
            if (!reader.isWhitespace() || element.tag == "field" || element.tag == "variable" ||
                element.tag == "comment" || element.tag == "data")
                element.text += reader.text();
            break;
        case QXmlStreamReader::DTD:
        case QXmlStreamReader::EntityReference: return false;
        default: break;
        }
    }
    return false;
}

void writeElement(QXmlStreamWriter &writer, const XmlElement &element, bool root = false) {
    writer.writeStartElement(element.tag);
    if (root) writer.writeDefaultNamespace("http://www.w3.org/1999/xhtml");
    const auto type = element.attributes.constFind("type");
    if (type != element.attributes.cend()) writer.writeAttribute(type.key(), type.value());
    for (auto it = element.attributes.cbegin(); it != element.attributes.cend(); ++it)
        if (it != type) writer.writeAttribute(it.key(), it.value());
    if (!element.text.isEmpty()) writer.writeCharacters(element.text);
    for (const auto &child : element.children) writeElement(writer, child);
    writer.writeEndElement();
}

QString rc4Opcode(const QString &type, const QString &controller) {
    const auto prefix = controller + "RCU";
    for (const auto group : {"MOTOR_", "SENSOR_", "_"})
        if (const auto qualified = prefix + group; type.startsWith(qualified))
            return type.mid(qualified.size());
    return type;
}

QString rc4Type(const QString &opcode, bool reporter) {
    static const QHash<QString, QString> hardware{
        {"jmd_start", "rc_start"}, {"jmd_getData", "rc_memory_get"},
        {"motor_setMotor", "rc_motor_run"}, {"motor_setMotorCode", "rc_motor_reset"},
        {"motor_getMotorCode", "rc_motor_encoder"}, {"stop", "rc_motor_stop"},
        {"menu_motorMenus", "rc_motor_port"}, {"menu_sensorMenus", "rc_sensor_port"},
        {"sensor_getTouch", "rc_touch"}, {"sensor_getUltrasonic", "rc_sonar"},
    };
    static const QSet<QString> literals{"math_number", "math_integer", "math_positive_number", "math_whole_number",
                                        "math_angle", "text", "colour_picker"};
    if (directTypes.contains(opcode) || literals.contains(opcode)) return opcode;
    return hardware.value(opcode, reporter ? "rc_saved_expression" : "rc_saved_statement");
}

bool renameChild(XmlElement &block, const QString &tag, const QString &source, const QString &target) {
    auto *item = block.child(tag, source);
    if (!item) return false;
    item->attributes["name"] = target;
    return true;
}

bool convertPort(XmlElement &block, const QString &source, const QString &target, const QString &menuField,
                 int maximum) {
    auto *input = block.child("value", source);
    if (!input) return false;
    if (input->child("block")) {
        input->attributes["name"] = target;
        return true;
    }
    auto *menu = input->child("shadow");
    if (!menu) return false;
    bool ok = false;
    const int port = menu->field(menuField).toInt(&ok);
    if (!ok || port < 1 || port > maximum) return false;
    *input = {"field", {{"name", target}}, QString::number(port), {}};
    return true;
}

bool convertRc4Inputs(XmlElement &block, const QString &type, const QString &controller, QSet<QString> &warnings) {
    if (type == "rc_start") {
        const auto task = block.field("TASKS");
        static const QRegularExpression taskNumber("^[1-8]$");
        if (!taskNumber.match(task).hasMatch()) return false;
        if (task != "1") warnings.insert("Проверьте задачу RoboCode: " + task);
        return renameChild(block, "field", "TASKS", "TASK");
    }
    if (type == "rc_memory_get") return renameChild(block, "value", "DATA", "A");
    if (type == "rc_motor_port") return renameChild(block, "field", "motorMenus", "PORT");
    if (type == "rc_sensor_port") return renameChild(block, "field", "sensorMenus", "PORT");
    if (type.startsWith("rc_motor_")) {
        // Check the speed input first so an unsupported block retains its original ports and values.
        if (type == "rc_motor_run" && !block.child("value", "SPEED")) return false;
        if (!convertPort(block, "MOTOR", "M", "motorMenus", controller == "E7" ? 8 : 4)) return false;
        return type != "rc_motor_run" || renameChild(block, "value", "SPEED", "S");
    }
    if (type == "rc_touch" || type == "rc_sonar")
        return convertPort(block, "PORT", "P", "sensorMenus", 8);
    return true;
}

void keepRc4Block(XmlElement &block, const QString &type, QSet<QString> &warnings) {
    const auto opcode = block.attributes.value("type");
    warnings.insert("Неподдерживаемый блок: " + opcode.left(160));
    auto original = block;
    XmlElement continuation;
    for (qsizetype i = 0; i < original.children.size(); ++i)
        if (original.children.at(i).tag == "next") {
            continuation = original.children.takeAt(i);
            break;
        }
    QString source;
    QXmlStreamWriter writer(&source);
    writeElement(writer, original);
    const QJsonObject data{{"type", "Блок RoboCode " + opcode.left(160)}, {"sourceXml", source}};
    block.attributes["type"] = type;
    block.children = {{"field", {{"name", "LABEL"}}, opcode.left(160), {}},
                      {"data", {}, QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)), {}}};
    if (!continuation.tag.isEmpty()) block.children.append(std::move(continuation));
}

void convertRc4Tree(XmlElement &element, const QString &parent, const QString &controller, QSet<QString> &warnings) {
    if (element.tag == "block" || element.tag == "shadow") {
        const auto opcode = rc4Opcode(element.attributes.value("type"), controller);
        const bool reporter = parent == "value" || topReporterTypes.contains(opcode) || opcode.startsWith("operator_") ||
                              opcode == "jmd_getData" || opcode == "motor_getMotorCode" || opcode.startsWith("sensor_get");
        const auto type = rc4Type(opcode, reporter);
        if (type.startsWith("rc_saved_") || !convertRc4Inputs(element, type, controller, warnings))
            keepRc4Block(element, reporter ? "rc_saved_expression" : "rc_saved_statement", warnings);
        else
            element.attributes["type"] = type;
        if (parent == "xml" && !reporter && type != "rc_start" && type != "procedures_definition") {
            element.attributes["disabled"] = "true";
            warnings.insert("Отдельные блоки без запуска сохранены отключёнными.");
        }
    }
    for (auto &child : element.children) convertRc4Tree(child, element.tag, controller, warnings);
}

bool loadRc4(const QByteArray &archive, const QString &path, QList<QJsonObject> *projects,
             QStringList *warnings, QString *error) {
    const auto config = QJsonDocument::fromJson(archiveEntry(archive, "config.json")).object();
    const auto xmlBytes = archiveEntry(archive, "project.xml");
    if (config.isEmpty() || xmlBytes.isEmpty())
        return fail(error, "Не удалось прочитать config.json и project.xml из архива RoboCode 4.");
    auto controller = normalizedController(config.value("deviceId").toString());
    if (controller.isEmpty()) controller = normalizedController(config.value("device").toString());
    if (controller != "E6" && controller != "M6" && controller != "E7")
        return fail(error, "В проекте RoboCode 4 не выбран контроллер E6, M6 или E7.");

    QXmlStreamReader reader(xmlBytes);
    XmlElement root;
    QSet<QString> ids, messages;
    int blocks = 0;
    bool readRoot = false;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::DTD || token == QXmlStreamReader::EntityReference) break;
        if (token == QXmlStreamReader::StartElement) {
            readRoot = !readRoot && reader.name() == QStringLiteral("xml") &&
                       readElement(reader, root, ids, blocks, 0);
            if (!readRoot) break;
        }
    }
    if (!readRoot || reader.hasError() || !reader.atEnd())
        return fail(error, "Не удалось прочитать блоки RoboCode 4: повреждён XML или превышен лимит проекта.");

    convertRc4Tree(root, {}, controller, messages);
    QString workspace;
    QXmlStreamWriter writer(&workspace);
    writeElement(writer, root, true);
    const QJsonObject project{{"format", "robomost-blocks"}, {"version", 1}, {"platform", "zmrobo"},
                              {"language", "python"}, {"controller", controller},
                              {"name", QFileInfo(path).completeBaseName().left(200)},
                              {"workspace", QJsonObject{{"xml", workspace}}}};
    if (writer.hasError() || QJsonDocument(project).toJson(QJsonDocument::Compact).size() > MaxProjectBytes)
        return fail(error, "Не удалось преобразовать блоки RoboCode 4: превышен лимит проекта.");
    if (projects) *projects = {project};
    if (warnings) {
        *warnings = messages.values();
        warnings->sort();
    }
    return true;
}

} // namespace

bool supportedExtension(const QString &path) {
    return path.endsWith(".sb3", Qt::CaseInsensitive) || path.endsWith(".rc4", Qt::CaseInsensitive);
}

bool load(const QString &path, QList<QJsonObject> *projects, QStringList *warnings, QString *error) {
    if (error) error->clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, file.errorString());
    if (file.size() <= 0 || file.size() > MaxArchiveBytes)
        return fail(error, "Файл RoboCode пуст или превышает 64 МБ.");
    const auto raw = file.read(MaxArchiveBytes + 1);
    if (raw.size() > MaxArchiveBytes)
        return fail(error, "Файл RoboCode превышает 64 МБ.");
    if (path.endsWith(".rc4", Qt::CaseInsensitive))
        return loadRc4(raw, path, projects, warnings, error);
    const auto bytes = raw.startsWith("PK\x03\x04") ? archiveEntry(raw, "project.json") : raw;
    if (bytes.isEmpty() || bytes.size() > MaxProjectBytes)
        return fail(error, "Не удалось прочитать project.json из проекта RoboCode или он превышает 2 МБ.");
    const auto doc = QJsonDocument::fromJson(bytes);
    const auto targets = doc.object().value("targets").toArray();
    if (targets.isEmpty() || targets.size() > 64)
        return fail(error, "В файле отсутствуют корректные данные проекта RoboCode.");
    QJsonObject stage;
    for (const auto &value : targets)
        if (value.toObject().value("isStage").toBool()) stage = value.toObject();
    QList<QJsonObject> result;
    QSet<QString> messages;
    for (const auto &value : targets) {
        const auto robot = value.toObject();
        if (!robot.value("isRobot").toBool()) continue;
        const auto controller = controllerFor(robot);
        if (controller != "E6" && controller != "M6" && controller != "E7") {
            messages.insert("Неподдерживаемый контроллер: " + robot.value("robotType").toString().left(120));
            continue;
        }
        QJsonObject project;
        if (!Converter(stage, robot, messages).convert(&project))
            return fail(error, "Не удалось преобразовать блоки RoboCode: повреждена структура или превышен лимит проекта.");
        result.append(project);
    }
    if (result.isEmpty())
        return fail(error, "В проекте RoboCode не найден робот с контроллером E6, M6 или E7.");
    if (projects) *projects = result;
    if (warnings) {
        *warnings = messages.values();
        warnings->sort();
    }
    return true;
}
} // namespace studio::RoboCodeImport
