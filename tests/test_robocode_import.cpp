#include "app/RoboCodeImport.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>
#include <QXmlStreamReader>
#include <iostream>

namespace {
bool writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QString blockXml(const QList<QJsonObject> &projects) {
    return projects.value(0).value("workspace").toObject().value("xml").toString();
}

quint32 entryCrc(const QByteArray &contents) {
    quint32 crc = 0xffffffffu;
    for (unsigned char byte : contents) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}

QByteArray storedZip(const QList<QPair<QByteArray, QByteArray>> &members) {
    QByteArray archive, directory;
    QDataStream entries(&archive, QIODevice::WriteOnly), central(&directory, QIODevice::WriteOnly);
    entries.setByteOrder(QDataStream::LittleEndian);
    central.setByteOrder(QDataStream::LittleEndian);
    for (const auto &[name, contents] : members) {
        const auto offset = quint32(archive.size());
        const auto crc = entryCrc(contents);
        const auto size = quint32(contents.size());
        const auto nameLength = quint16(name.size());
        // No compression, timestamps, extra fields or archive comments are needed.
        entries << quint32(0x04034b50) << quint16(20) << quint16(0) << quint16(0) << quint32(0)
                << crc << size << size << nameLength << quint16(0);
        entries.writeRawData(name.constData(), nameLength);
        entries.writeRawData(contents.constData(), size);
        central << quint32(0x02014b50) << quint16(20) << quint16(20) << quint16(0) << quint16(0)
                << quint32(0) << crc << size << size << nameLength << quint16(0) << quint16(0)
                << quint16(0) << quint16(0) << quint32(0) << offset;
        central.writeRawData(name.constData(), nameLength);
    }
    const auto offset = quint32(archive.size());
    const auto count = quint16(members.size());
    entries.writeRawData(directory.constData(), directory.size());
    entries << quint32(0x06054b50) << quint16(0) << quint16(0) << count << count
            << quint32(directory.size()) << offset << quint16(0);
    return archive;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 3) return 1;
    int failures = 0;
    const auto check = [&](bool ok, const char *description) {
        if (!ok) {
            std::cerr << "FAIL " << description << '\n';
            ++failures;
        }
    };
    using namespace studio::RoboCodeImport;
    QList<QJsonObject> projects;
    QStringList warnings;
    QString error;
    check(supportedExtension("PROGRAM.SB3") && supportedExtension("PROGRAM.RC4") &&
          !supportedExtension("field.json"), "Recognise RoboCode project file suffixes");
    // Motor and control/sensor files are exports from the vendor ZMROBO web
    // editor, with only sprite, costume and sound data removed.
    check(load(args[1], &projects, &warnings, &error), "Open the saved E6 project ZIP");
    check(projects.size() == 1 && projects.value(0).value("controller").toString() == "E6", "Recognise the robot");
    const auto simple = blockXml(projects);
    check(simple.contains("type=\"rc_start\"") && simple.contains("type=\"rc_motor_run\"") &&
          simple.contains("<field name=\"M\">1</field>") && simple.contains("<field name=\"NUM\">50</field>"),
          "Preserve the editable task, motor port and speed");
    check(warnings.isEmpty(), "A supported motor-only project has no warning");
    QXmlStreamReader xml(simple);
    while (!xml.atEnd()) xml.readNext();
    check(!xml.hasError(), "Produce valid Blockly XML");

    check(load(args[2], &projects, &warnings, &error), "Open the saved control and sensor project");
    const auto more = blockXml(projects);
    check(more.contains("type=\"control_wait\"") && more.contains("type=\"control_if\"") &&
          more.contains("type=\"rc_touch\"") && more.contains("type=\"rc_lamp\"") &&
          more.contains("<field name=\"C\">4</field>"), "Preserve control and sensor/lamp blocks");
    check(more.contains("<value name=\"CONDITION\"><block type=\"rc_touch\""), "Preserve a connected sensor condition");
    const QStringList sensorTypes{"rc_light_led", "rc_light_digital", "rc_light_value", "rc_sonar",
                                  "rc_sonar_compare", "rc_color_is", "rc_color_channel", "rc_color_value"};
    for (const auto &type : sensorTypes)
        check(more.contains("type=\"" + type + "\""), qPrintable("Import sensor " + type));
    check(more.contains("disabled=\"true\"") && warnings.size() == 1, "Preserve detached statements without running them");

    QTemporaryDir temp;
    const auto rc4 = temp.filePath("fixture.RC4");
    const QByteArray config = R"({"mode":"device","device":"E6","deviceId":"E6RCU","deviceName":"E6-RCU"})";
    const QByteArray rc4Project = R"(
<xml xmlns="http://www.w3.org/1999/xhtml">
  <variables><variable type="" id="speed-id">speed</variable></variables>
  <block type="E6RCU_jmd_start" id="start" x="75" y="130">
    <field name="TASKS">1</field>
    <next><block type="E6RCUMOTOR_motor_setMotor" id="drive">
      <value name="MOTOR"><shadow type="E6RCUMOTOR_menu_motorMenus">
        <field name="motorMenus">3</field>
      </shadow></value>
      <value name="SPEED">
        <shadow type="math_number"><field name="NUM">50</field></shadow>
        <block type="data_variable" id="speed-ref"><field name="VARIABLE" id="speed-id">speed</field></block>
      </value>
      <next><block type="control_if" id="if">
        <value name="CONDITION"><block type="E6RCUSENSOR_sensor_getTouch" id="touch">
          <value name="PORT"><shadow type="E6RCUSENSOR_menu_sensorMenus">
            <field name="sensorMenus">4</field>
          </shadow></value>
        </block></value>
        <statement name="SUBSTACK"><block type="E6RCUMOTOR_stop" id="stop">
          <value name="MOTOR"><shadow type="E6RCUMOTOR_menu_motorMenus">
            <field name="motorMenus">3</field>
          </shadow></value>
        </block></statement>
      </block></next>
    </block></next>
  </block>
</xml>)";
    check(writeFile(rc4, storedZip({{"config.json", config}, {"project.xml", rc4Project}})),
          "Create a RoboCode 4 archive");
    projects.clear();
    warnings.clear();
    check(load(rc4, &projects, &warnings, &error), "Open the RoboCode 4 archive");
    const auto rc4Xml = blockXml(projects);
    check(projects.size() == 1 && projects.value(0).value("controller").toString() == "E6",
          "Use the controller selected in the RoboCode 4 configuration");
    check(rc4Xml.contains("type=\"rc_start\"") && rc4Xml.contains("<field name=\"TASK\">1</field>") &&
          rc4Xml.contains("type=\"rc_motor_run\"") && rc4Xml.contains("<field name=\"M\">3</field>"),
          "Convert the RoboCode 4 task and motor port");
    check(rc4Xml.contains("id=\"speed-id\"") && rc4Xml.contains(">speed</variable>"),
          "Keep the declared variable and its ID");
    const auto speedInput = rc4Xml.indexOf("<value name=\"S\">");
    const auto speedInputEnd = rc4Xml.indexOf("</value>", speedInput);
    check(speedInput >= 0 && speedInputEnd > speedInput &&
          rc4Xml.mid(speedInput, speedInputEnd - speedInput).contains("type=\"data_variable\""),
          "Keep the connected motor speed expression ahead of the default speed");
    check(rc4Xml.contains("type=\"control_if\"") &&
          rc4Xml.contains("<value name=\"CONDITION\"><block type=\"rc_touch\"") &&
          rc4Xml.contains("<field name=\"P\">4</field>") &&
          rc4Xml.contains("<statement name=\"SUBSTACK\"><block type=\"rc_motor_stop\""),
          "Convert the connected condition and its nested motor command");
    check(warnings.isEmpty(), "A supported RoboCode 4 program needs no warnings");
    QXmlStreamReader rc4Reader(rc4Xml);
    while (!rc4Reader.atEnd()) rc4Reader.readNext();
    check(!rc4Reader.hasError(), "Produce valid Blockly XML from the RoboCode 4 archive");

    check(writeFile(rc4, storedZip({{"project.xml", rc4Project}})), "Create a RoboCode 4 archive with no config");
    check(!load(rc4, &projects, &warnings, &error) && !error.isEmpty(), "Reject a missing RoboCode 4 config");
    check(writeFile(rc4, storedZip({{"config.json", config}, {"project.xml", "<xml><block>"}})),
          "Create a RoboCode 4 archive with malformed XML");
    check(!load(rc4, &projects, &warnings, &error) && !error.isEmpty(), "Reject malformed RoboCode 4 XML");

    const auto path = temp.filePath("fixture.json");
    check(writeFile(path, R"({"targets":[{"isRobot":true,"robotType":"E6","blocks":{
        "start":{"opcode":"jmd_start","topLevel":true,"next":"unknown","fields":{"TASK":["task1",null]}},
        "unknown":{"opcode":"unknown_command","parent":"start","next":null}
    }}]})"), "Create a raw test project");
    check(load(path, &projects, &warnings, &error) && blockXml(projects).contains("type=\"rc_saved_statement\"") &&
          warnings.join(" ").contains("unknown_command"), "Keep and report an unsupported command");

    check(writeFile(path, R"({"targets":[{"isRobot":true,"robotType":"E6","blocks":{
        "start":{"opcode":"jmd_start","topLevel":true,"next":"start","fields":{"TASK":["task1",null]}}
    }}]})"), "Create a cyclic project");
    check(!load(path, &projects, &warnings, &error) && !error.isEmpty(), "Reject a cyclic block graph");

    QFile source(args[1]);
    check(source.open(QIODevice::ReadOnly), "Read the archive for the corruption test");
    auto damaged = source.readAll();
    if (damaged.size() > 45) damaged[45] = char(damaged.at(45) ^ 1);
    check(writeFile(path, damaged), "Write an archive with a damaged project entry");
    check(!load(path, &projects, &warnings, &error) && !error.isEmpty(), "Reject a damaged archive");
    return failures == 0 ? 0 : 1;
}
