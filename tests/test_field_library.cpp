#include "sim/FieldLibrary.h"
#include "sim/TaskEngine.h"
#include "sim/TaskEditor.h"
#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <iostream>
#include <cmath>
using namespace studio;

namespace {
int checks = 0, failures = 0;

void check(bool yes, const char *message) {
    ++checks;
    if (!yes) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    }
}

QJsonObject zone(QString id, int x = 0, int y = 0, int w = 400, int h = 400) {
    return {{"type", "zone"}, {"id", id},           {"x", x}, {"y", y}, {"width", w},
            {"height", h},    {"kind", "rectangle"}};
}

QJsonObject stage(QString type, QString rid, double award = 10) {
    return {{"type", type},    {"id", rid},    {"name", rid},    {"robot", "robot1"},   {"region", rid},
            {"points", award}, {"seconds", 1}, {"group", "can"}, {"simultaneous", true}};
}

QJsonObject state(QJsonObject s, double x, double y, double milliseconds) {
    auto r = s["robots"].toArray();
    auto robot = r[0].toObject();
    robot["x"] = x;
    robot["y"] = y;
    robot["sensors"] = QJsonArray{};
    robot["motors"] = QJsonArray{0, 0, 0, 0};
    r[0] = robot;
    s["robots"] = r;
    s["time"] = milliseconds;
    return s;
}

QJsonObject compile(QJsonObject &s, QJsonObject b) {
    QStringList e;
    auto t = TaskEngine::compileBuilder(b, s, &e);
    if (!e.isEmpty())
        std::cerr << qPrintable(e.join('\n')) << '\n';
    check(e.isEmpty(), "Visual task compiles");
    s["task"] = t;
    check(TaskEngine::validate(t, s).isEmpty(), "Compiled task AST validates");
    return t;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QString error;
    const auto polygons = FieldLibrary::all("polygons"), tasks = FieldLibrary::all("tasks"),
               competitions = FieldLibrary::all("competitions");
    check(polygons.size() == 21, "Polygon catalog includes free fields, tennis and non-parking courses");
    check(tasks.size() == 23, "Task catalog includes all 22 source courses and tennis");
    check(competitions.size() == 19, "Competition catalog excludes task-only parking");
    for (const auto &p : tasks) {
        for (int v = 1; v <= p.variants.size(); ++v) {
            auto s = FieldLibrary::load(p.id, v, "tasks", &error);
            check(!s.isEmpty() && error.isEmpty(), "Every catalog variant loads");
            check(s["robots"].toArray().size() >= 1, "Every variant has robots");
            check(s["fieldProfile"].toObject()["mode"].toString() == "tasks", "Field mode is recorded");
            check(s["realistic"].toBool() && s["wear"].toInt() == 75,
                  "Task realism is fixed to source 75 percent");
        }
    }
    auto free = FieldLibrary::load("mazeBeginner", 1, "polygons", &error);
    check(!free.contains("task") && !free.contains("courseRules"),
          "Free polygon has no automatic task judgement");
    check(!free["fieldLocked"].toBool(), "Free field remains editable");
    auto a = FieldLibrary::load("mazeBeginner", 1, "tasks"),
         b = FieldLibrary::load("mazeBeginner", 2, "tasks");
    check(a["items"].toArray() != b["items"].toArray(), "Regeneration changes mutable field geometry");
    check(FieldLibrary::load("unknown", 1, "tasks", &error).isEmpty() && !error.isEmpty(),
          "Unknown field is rejected");
    auto tennis = FieldLibrary::load("tennis", 1, "tasks");
    auto tennisRobots = tennis["robots"].toArray();
    auto left = tennisRobots[0].toObject();
    check(std::abs(left["x"].toDouble() + left["bodyOffsetX"].toDouble() - left["bodyLength"].toDouble() / 2 -
                   3000) < 1e-8,
          "Tennis starts the actual EV3 rear edge at the boundary");
    left["bodyLength"] = 180;
    left["bodyOffsetX"] = -.252 * 180;
    tennisRobots[0] = left;
    tennis["robots"] = tennisRobots;
    FieldLibrary::alignTennisStarts(tennis);
    left = tennis["robots"].toArray()[0].toObject();
    check(std::abs(left["x"].toDouble() + left["bodyOffsetX"].toDouble() - 90 - 3000) < 1e-8,
          "Tennis starts adapt after retaining the student's EV3 construction");
    QTemporaryDir dir;
    auto path = dir.path() + "/roundtrip.xml";
    check(FieldLibrary::saveXml(path, a, &error), "Export XML succeeds");
    auto back = FieldLibrary::loadFile(path, &error);
    check(back == a, "XML preserves EV3 scene and metadata exactly");
    {
        auto unsupported = a;
        auto oldRobot = unsupported["robots"].toArray()[0].toObject();
        oldRobot["platform"] = "zmrobo";
        oldRobot["controller"] = "H";
        unsupported["robots"] = QJsonArray{oldRobot};
        const auto rejected = [&] (const QString &file, const char *message) {
            check(FieldLibrary::loadFile(file, &error).isEmpty() && error.contains("H-RCU") &&
                      error.contains("больше не поддерживается"), message);
        };
        const auto jsonPath = dir.path() + "/unsupported-controller.json";
        QFile json(jsonPath);
        check(json.open(QIODevice::WriteOnly), "Unsupported-controller JSON fixture opens");
        json.write(QJsonDocument(unsupported).toJson()); json.close();
        rejected(jsonPath, "Native JSON rejects H-RCU explicitly without converting it to E6");
        json.open(QIODevice::WriteOnly | QIODevice::Truncate);
        json.write(QJsonDocument(QJsonObject{{"format", "zmrobo-project"}, {"version", 1},
                                             {"scene", unsupported}, {"programs", QJsonObject{}}}).toJson());
        json.close();
        rejected(jsonPath, "Portable project rejects H-RCU before accepting program assignments");
        const auto annotatedPath = dir.path() + "/unsupported-native.xml";
        check(FieldLibrary::saveXml(annotatedPath, unsupported, &error),
              "Historical native annotation fixture saves");
        rejected(annotatedPath, "Native XML annotation cannot bypass H-RCU rejection");
        const auto xmlPath = dir.path() + "/unsupported-source.xml";
        for (const auto &attributes : {QByteArray("model=\"H\""),
                                       QByteArray("model=\"E6\" controller=\"H\"")}) {
            QFile source(xmlPath);
            source.open(QIODevice::WriteOnly | QIODevice::Truncate);
            source.write("<zmrobo-scene><field/><robots><robot id=\"r1\" " + attributes +
                         "/></robots></zmrobo-scene>");
            source.close();
            rejected(xmlPath, "Source XML rejects removed model and controller overrides explicitly");
        }
    }
    {
        auto curvedScene = a;
        QJsonObject wall{{"type", "curvedWall"}, {"x", 100}, {"y", 200},
                          {"cx1", 300}, {"cy1", 100}, {"cx2", 400}, {"cy2", 500},
                          {"x2", 600}, {"y2", 300}, {"strokeWidth", 24}, {"color", "#123456"}};
        curvedScene["items"] = QJsonArray{wall};
        auto presetRobot = curvedScene["robots"].toArray()[0].toObject();
        presetRobot["mechanism"] = QJsonObject{{"type", "fixed"}, {"shape", "narrow"},
                                               {"artworkPreset", "static-claw-v1"}};
        curvedScene["robots"] = QJsonArray{presetRobot};
        const auto curvedPath = dir.path() + "/curved-wall.xml";
        check(FieldLibrary::saveXml(curvedPath, curvedScene, &error), "Solid curved wall XML saves");
        check(FieldLibrary::loadFile(curvedPath, &error) == curvedScene,
              "Curved wall geometry and thickness roundtrip exactly through project XML");
        QFile canonical(curvedPath);
        canonical.open(QIODevice::ReadOnly);
        auto projected = QString::fromUtf8(canonical.readAll()); canonical.close();
        projected.remove(QRegularExpression("<ev3studio-native>.*?</ev3studio-native>",
                                           QRegularExpression::DotMatchesEverythingOption));
        canonical.open(QIODevice::WriteOnly | QIODevice::Truncate);
        canonical.write(projected.toUtf8()); canonical.close();
        const auto projectedScene = FieldLibrary::loadFile(curvedPath, &error);
        const auto recovered = projectedScene["items"].toArray()[0].toObject();
        check(recovered["type"] == "curvedWall" && recovered["strokeWidth"] == 24 &&
                  recovered["points"].toArray() == QJsonArray{QJsonArray{100, 200}, QJsonArray{300, 100},
                                                               QJsonArray{400, 500}, QJsonArray{600, 300}},
              "Canonical XML retains solid cubic geometry without the native annotation");
        const auto projectedClaw = projectedScene["robots"].toArray()[0].toObject()["mechanism"].toObject();
        check(projectedClaw["shape"] == "narrow" && projectedClaw["artworkPreset"] == "static-claw-v1" &&
                  std::abs(projectedClaw["x"].toDouble() - presetRobot["bodyOffsetX"].toDouble() -
                           presetRobot["bodyLength"].toDouble() / 2) < .001,
              "Canonical XML preserves the static artwork preset and its resolved mounting anchor");
    }
    QFile xml(dir.path() + "/source.xml");
    xml.open(QIODevice::WriteOnly);
    xml.write("<zmrobo-scene version=\"1.0\"><field><wall coords=\"1 2 3 4\"/><shape type=\"cubicBezier\" "
              "points=\"1 2 7 8 3 4 5 6\" width=\"0.5\" stroke=\"#123456ff\"/><region id=\"finish\" "
              "kind=\"ellipse\" rect=\"10 20 30 40\"/></field><robots><robot id=\"r1\" start=\"10 20 90\" "
              "body=\"16\" motors=\"2 3\"><sensor port=\"1\" type=\"sonar\" pose=\"7 -2 45\"/><sensor "
              "port=\"8\" type=\"sonar\" pose=\"1 2 3\"/><memory><cell index=\"156\" value=\"4095\"/>"
              "</memory></robot></robots></zmrobo-scene>");
    xml.close();
    QStringList warnings;
    auto imported = FieldLibrary::loadFile(xml.fileName(), &error, &warnings);
    check(!imported.isEmpty(), "Source ZMROBO XML loads");
    auto items = imported["items"].toArray();
    check(items[0].toObject()["x"].toDouble() == 10 && items[0].toObject()["height"].toDouble() == 40,
          "XML geometry centimetres converts to native millimetres");
    auto curve = items[1].toObject();
    check(curve["points"].toArray()[1].toArray() == QJsonArray({30, 40}),
          "XML Bezier control points retain source ordering");
    check(curve["color"].toString() == "#ff123456", "CSS alpha color converts to Qt ordering");
    check(imported["robots"].toArray()[0].toObject()["angle"].toDouble() == 90,
          "XML robot heading remains degrees");
    check(warnings.isEmpty(), "All eight original ZM sensor ports import without EV3 conversion warnings");
    const auto importedRobot = imported["robots"].toArray()[0].toObject();
    check(importedRobot["platform"] == "zmrobo" && importedRobot["controller"] == "E6" &&
              importedRobot["sensors"].toArray().size() == 2 &&
              importedRobot["sensors"].toArray()[1].toObject()["port"] == 8 &&
              importedRobot["sensors"].toArray()[0].toObject()["type"] == "sonar",
          "Source robots retain constructor identity and raw sonar semantics");
    check(importedRobot["cells"].toObject()["156"] == 4095, "Source XML imports ZMROBO cell 156");

    // Generated by the unmodified 5.2.7 scene_xml serializer and parser, rather
    // than by RoboMost's exporter (which could otherwise mask symmetric bugs).
    const QString fixture = QString(STUDIO_SOURCE_DIR) + "/tests/fixtures/zmrobo-5.2.7/";
    const auto sourceScene = FieldLibrary::loadFile(fixture + "scene.xml", &error, &warnings);
    check(!sourceScene.isEmpty() && error.isEmpty() && warnings.isEmpty(),
          "Official source-generated scene fixture imports without discarded data");
    const auto typed = sourceScene["robots"].toArray();
    check(typed.size() == 4, "All four source robot models import");
    const auto sport = typed[0].toObject(), compact = typed[1].toObject(), e7 = typed[2].toObject(),
               car = typed[3].toObject();
    check(sport["platform"] == "zmrobo" && sport["controller"] == "E6" && sport["chassis"] == "e6-sport" &&
              sport["motorType"] == "sport",
          "E6 sport preserves its distinct chassis and encoder profile");
    check(compact["controller"] == "M6" && compact["chassis"] == "m6" && e7["controller"] == "E7" &&
              car["controller"] == "E6" && car["chassis"] == "car",
          "M6, E7 and Car remain typed controllers with their own chassis");
    check(sport["x"] == 100 && sport["y"] == 200 && sport["angle"] == 90 && sport["bodySize"] == 180 &&
              sport["wheelDiameter"] == 56,
          "Only source centimetre dimensions convert; wheel diameter and angles retain units");
    check(sport["wear"] == 72 && compact["wear"] == 12 && e7["wear"] == 31 && car["wear"] == 50,
          "Each source robot retains its own wear value");
    check(sport["leftPort"] == "A" && sport["rightPort"] == "C" && sport["reverseLeft"] == true &&
              e7["leftPort"] == "B" && e7["rightPort"] == "G",
          "Drive ports beyond EV3 A-D and independent motor reversal survive import");
    check(sport["cells"].toObject()["1"] == 123 && sport["cells"].toObject()["128"] == 4095,
          "All source memory indices and 12-bit cell values are retained");
    const auto sensor = sport["sensors"].toArray()[0].toObject();
    check(sensor["type"] == "light" && sensor["x"] == 70 && sensor["y"] == -20 && sensor["angle"] == 45 &&
              sensor["heightModules"] == 3 && sensor["direction"] == "forward",
          "ZM light keeps its own type, mounting units, height and direction");
    check(sport["sensors"].toArray()[2].toObject()["settings"].toObject()["lineColors"].toArray() ==
                  QJsonArray({0, 1, 2, 3, 4, 5, 7}) &&
              sport["sensors"].toArray()[2].toObject()["settings"].toObject()["lineThreshold"] == 42,
          "Seven line LEDs and threshold are applied to the mounted device");
    check(e7["sensors"].toArray()[0].toObject()["settings"].toObject()["eyeColors"].toArray().size() == 8 &&
              e7["deviceSettings"].toObject()["8"].toObject()["eyeColor"] == 0x123456,
          "Eight eye LEDs, mode and custom color retain original per-port state");
    const auto grip = sport["mechanism"].toObject(), kick = e7["mechanism"].toObject();
    check(grip["type"] == "gripper" && grip["port"] == "B" && grip["x"] == 120 && grip["y"] == -20 &&
              grip["angle"] == 45 && grip["maxOpening"] == 80,
          "Gripper motor, pivot mount and opening import together");
    check(kick["type"] == "kicker" && kick["port"] == "H" && kick["initialAngle"] == 275 &&
              kick["lengthPreset"] == "extraLong" && kick["x"] == 150 && kick["angle"] == -90,
          "Kicker retains eighth motor port, initial angle, mount and beam length");
    check(compact["mechanism"].toObject()["type"] == "fixed" &&
              compact["mechanism"].toObject()["shape"] == "large" &&
              car["mechanism"].toObject()["shape"] == "straight",
          "Passive source claws are actual geometry, not lost decorations");
    check(car["drive"].toObject()["differential"] == false && car["drive"].toObject()["type"] == "car" &&
              car["bodySize"] == 392,
          "Car preserves its steering/traction geometry and differential setting");
    check(sport["sourceProgram"] == "../external/student.py",
          "An XML program reference is preserved only as metadata");
    const auto sourceItems = sourceScene["items"].toArray();
    bool solidCircle = false, sourceBall = false, movingProp = false;
    for (const auto &value : sourceItems) {
        const auto item = value.toObject();
        solidCircle |= item["type"] == "circle" && item["solid"] == true && item["width"] == 120;
        sourceBall |= item["type"] == "ball" && item["radius"] == 27.5;
        movingProp |= item["id"] == "prop2" && item["motion"].toObject()["originX"] == 20 && item["x"] == 200;
    }
    check(!sourceItems[0].toObject().contains("id"),
          "Importing prop settings never injects null IDs into unlabelled geometry");
    check(solidCircle && sourceBall && sourceScene["ballDiameter"] == 55,
          "Source circle obstacles stay solid and ball diameter converts once");
    check(movingProp, "Prop positions convert to mm while source motion rule coordinates remain cm");
    check(sourceScene["backgroundRect"].toArray() == QJsonArray({0, 0, 1000, 500}),
          "Source background placement converts to native millimetres");
    const auto rawSource = FieldLibrary::loadFile(fixture + "scene.json", &error);
    check(rawSource == sourceScene, "Raw source JSON and XML produce identical typed native scenes");
    auto package = FieldLibrary::loadFile(fixture + "project.zmproject", &error);
    const auto programs = package["importedPrograms"].toArray();
    check(error.isEmpty() && programs.size() == 2,
          "Portable project imports embedded code and null assignments");
    check(programs[0].toObject()["robot"] == 0 && programs[0].toObject()["sourceId"] == "sport" &&
              programs[0].toObject()["kind"] == "python" &&
              programs[0].toObject()["source"].toString().startsWith("from zmrobo"),
          "Embedded Python is associated with the numeric robot and source participant");
    check(programs[1].toObject()["kind"] == "blocks" &&
              programs[1].toObject()["blockProject"].toObject()["controller"] == "E7" &&
              programs[1].toObject()["source"].toString().startsWith("# generated"),
          "Portable Blockly workspace and generated Python both remain available");
    package.remove("importedPrograms");
    package["sourceFormat"] = "zmrobo-scene";
    check(package == sourceScene, "Portable envelope does not distort the centimetre source scene");
    auto existing = QJsonObject{{"id", 17},
                                {"platform", "ev3"},
                                {"controller", "SPIKE"},
                                {"name", "Моя тележка"},
                                {"x", 1111},
                                {"y", 2222},
                                {"angle", 33},
                                {"sensors", QJsonArray{QJsonObject{{"type", "touch"}, {"port", 6}}}},
                                {"program", "keep.py"},
                                {"mechanism", QJsonObject{{"port", "F"}}}};
    auto merged = FieldLibrary::withRobots(sourceScene, QJsonArray{existing});
    auto retained = merged["robots"].toArray()[0].toObject();
    check(retained["id"] == 17 && retained["controller"] == "SPIKE" && retained["program"] == "keep.py" &&
              retained["sensors"] == existing["sensors"] && retained["mechanism"] == existing["mechanism"],
          "Field-only import retains current constructor, configuration and student program context");
    check(retained["x"] == 100 && retained["y"] == 200 && retained["angle"] == 90 &&
              retained["sourceId"] == "sport",
          "Field-only import can adopt source starts and task participant aliases");
    check(FieldLibrary::withRobots(sourceScene, QJsonArray{existing}, false)["robots"].toArray()[0] ==
              existing,
          "Field-only import can preserve current start poses exactly");
    check(
        !FieldLibrary::withRobots(FieldLibrary::loadFile(fixture + "project.zmproject"), QJsonArray{existing})
             .contains("importedPrograms"),
        "Field-only import never replaces existing program assignments");
    const auto sourceExport = dir.path() + "/source-export.xml";
    check(FieldLibrary::saveXml(sourceExport, sourceScene, &error) &&
              FieldLibrary::loadFile(sourceExport, &error) == sourceScene,
          "Typed ZM scene roundtrips exactly through its native XML annotation");
    QFile projectionFile(sourceExport);
    projectionFile.open(QIODevice::ReadOnly);
    auto projection = QString::fromUtf8(projectionFile.readAll());
    projectionFile.close();
    projection.remove(QRegularExpression("<ev3studio-native>.*?</ev3studio-native>",
                                         QRegularExpression::DotMatchesEverythingOption));
    projectionFile.open(QIODevice::WriteOnly | QIODevice::Truncate);
    projectionFile.write(projection.toUtf8());
    projectionFile.close();
    const auto sourceBack = FieldLibrary::loadFile(sourceExport, &error);
    check(sourceBack == sourceScene, "Interoperable XML retains controllers, ports, claws, cells and device "
                                     "settings without native annotation");
    check(projection.contains("model=\"M6\"") && projection.contains("model=\"E7\"") &&
              projection.contains("model=\"Car\"") && projection.contains("motorType=\"sport\"") &&
              projection.contains("differential=\"false\""),
          "Export advertises actual source models and physics settings");
    QJsonObject mixed = sourceScene;
    mixed["robots"] = QJsonArray{sport, existing,
                                 QJsonObject{{"id", 29},
                                             {"controller", "NXT"},
                                             {"platform", "ev3"},
                                             {"leftPort", "B"},
                                             {"rightPort", "C"},
                                             {"sensors", QJsonArray{}}}};
    const auto mixedPath = dir.path() + "/mixed.xml";
    check(FieldLibrary::saveXml(mixedPath, mixed, &error) &&
              FieldLibrary::loadFile(mixedPath, &error) == mixed,
          "Native annotation preserves a mixed ZM, SPIKE and NXT scene exactly");
    QFile mixedFile(mixedPath);
    mixedFile.open(QIODevice::ReadOnly);
    const auto mixedXml = mixedFile.readAll();
    check(mixedXml.contains("model=\"SPIKE\"") && mixedXml.contains("model=\"NXT\""),
          "Export never masquerades LEGO constructors as ZM E6");
    QFile portableFile(fixture + "project.zmproject");
    portableFile.open(QIODevice::ReadOnly);
    auto malformedPackage = QJsonDocument::fromJson(portableFile.readAll()).object();
    auto malformedPrograms = malformedPackage["programs"].toObject();
    auto malformedProgram = malformedPrograms["sport"].toObject();
    malformedProgram["name"] = "../outside.py";
    malformedPrograms["sport"] = malformedProgram;
    malformedPackage["programs"] = malformedPrograms;
    QFile malicious(dir.path() + "/invalid.zmproject");
    malicious.open(QIODevice::WriteOnly);
    malicious.write(QJsonDocument(malformedPackage).toJson());
    malicious.close();
    check(FieldLibrary::loadFile(malicious.fileName(), &error).isEmpty() && !error.isEmpty(),
          "Portable embedded names cannot contain paths");
    QFile legacy(dir.path() + "/legacy.iofe");
    legacy.open(QIODevice::WriteOnly);
    legacy.write(QJsonDocument(a).toJson());
    legacy.close();
    check(FieldLibrary::loadFile(legacy.fileName(), &error) == a,
          "Legacy native files without platform metadata retain EV3 identity unchanged");
    check(sourceScene["propSettings"].toObject().keys() == QStringList{"prop2"} &&
              sport["deviceSettings"].toObject().keys() == QStringList{"3"} &&
              compact["deviceSettings"].toObject().isEmpty(),
          "Read-only settings lookups never inject null ports or unnamed props into exported source data");
    QFile officialXml(fixture + "scene.xml");
    officialXml.open(QIODevice::ReadOnly);
    const auto originalXml = officialXml.readAll();
    auto rejectSource = [&](QByteArray data, const char *message) {
        QFile malformed(dir.path() + "/invalid-source.xml");
        malformed.open(QIODevice::WriteOnly | QIODevice::Truncate);
        malformed.write(data);
        malformed.close();
        check(FieldLibrary::loadFile(malformed.fileName(), &error).isEmpty() && !error.isEmpty(), message);
    };
    rejectSource(QByteArray(originalXml).replace("version=\"1.0\"", "version=\"2.0\""),
                 "Unsupported source XML versions cannot be interpreted as a different scene schema");
    rejectSource(QByteArray(originalXml).replace("model=\"M6\"", "model=\"Unknown\""),
                 "Unknown controller identities are rejected rather than converted into EV3");
    rejectSource(QByteArray(originalXml).replace("id=\"compact\"", "id=\"sport\""),
                 "Duplicate source robot identities cannot silently reassign programs and task aliases");
    rejectSource(QByteArray(originalXml).replace("index=\"128\"", "index=\"157\""),
                 "Source memory index bounds are enforced");
    rejectSource(QByteArray(originalXml).replace("value=\"4095\"", "value=\"4096\""),
                 "Source memory value bounds are enforced");
    rejectSource(QByteArray(originalXml).replace("port=\"8\"", "port=\"9\""),
                 "An invalid source sensor port is rejected rather than discarded");
    rejectSource(QByteArray(originalXml).replace("points=\"", "points=\"bad "),
                 "Malformed geometry numbers cannot be silently discarded");
    rejectSource(QByteArray(originalXml).replace("id=\"prop2\"", "id=\"ball1\""),
                 "Duplicate prop identifiers cannot corrupt task references");
    const auto implicitPropPath = dir.path() + "/implicit-prop.xml";
    QFile implicitProps(implicitPropPath);
    implicitProps.open(QIODevice::WriteOnly);
    implicitProps.write(QByteArray(originalXml).replace(" id=\"ball1\"", ""));
    implicitProps.close();
    bool implicitId = false;
    for (const auto &value : FieldLibrary::loadFile(implicitPropPath, &error)["items"].toArray()) {
        const auto item = value.toObject();
        implicitId |= item["type"] == "ball" && item["id"] == "prop1";
    }
    check(implicitId, "Source implicit prop IDs count props independently of preceding walls and circles");
    auto markerless = mixed;
    markerless.remove("format");
    markerless["futureMetadata"] = QJsonObject{{"retain", true}};
    const auto markerlessPath = dir.path() + "/markerless.xml";
    check(
        FieldLibrary::saveXml(markerlessPath, markerless, &error) &&
            FieldLibrary::loadFile(markerlessPath, &error) == markerless,
        "Markerless legacy native scenes preserve mixed actors and unknown metadata through XML annotations");
    QFile bad(dir.path() + "/bad.xml");
    bad.open(QIODevice::WriteOnly);
    bad.write("<!DOCTYPE x [<!ENTITY a SYSTEM 'file:///etc/passwd'>]><zmrobo-scene/>");
    bad.close();
    check(FieldLibrary::loadFile(bad.fileName(), &error).isEmpty(), "XML DTD is rejected");
    QFile trik(dir.path() + "/trik.xml");
    trik.open(QIODevice::WriteOnly);
    trik.write("<root><world><walls><wall begin=\"0:0\" end=\"100:0\" width=\"5\"/></walls>"
               "<colorFields><cubicBezier begin=\"0:10\" end=\"100:10\" cp1=\"25:20\" cp2=\"75:20\" "
               "stroke=\"#ff123456\"/></colorFields>"
               "<regions><region id=\"finish\" x=\"0\" y=\"0\" width=\"100\" height=\"100\"/></regions>"
               "<robot><startPosition x=\"10\" y=\"20\" direction=\"90\"/></robot></world>"
               "<constraints><event id=\"goal\"><condition><inside objectId=\"robot1\" "
               "regionId=\"finish\"/></condition><trigger><success/></trigger></event></constraints></root>");
    trik.close();
    auto importedTrik = FieldLibrary::loadFile(trik.fileName(), &error, &warnings);
    check(!importedTrik.isEmpty() && error.isEmpty(), "TRIK world XML imports natively");
    check(importedTrik["items"].toArray()[0].toObject()["strokeWidth"].toDouble() == 17.5,
          "TRIK normalization uses the original 0.35 scale and millimetres");
    check(importedTrik["task"].toObject()["nodes"].toArray().size() == 1,
          "TRIK constraints become declarative task rules");
    check(TaskEngine::validate(importedTrik["task"].toObject(), importedTrik).isEmpty(),
          "Imported TRIK task rules validate");
    check(importedTrik["items"].toArray()[1].toObject()["stroke"].toString() == "#ff123456",
          "TRIK Qt alpha colors retain their ordering");
    auto scene = FieldLibrary::load("empty");
    scene["items"] = QJsonArray{zone("first"), zone("second", 1000)};
    auto model = TaskEngine::emptyBuilder();
    model["title"] = "Маршрут";
    model["steps"] = QJsonArray{stage("reach", "first", 10), stage("reach", "second", 20)};
    compile(scene, model);
    QJsonObject memory;
    auto result = TaskEngine::evaluateCustom(scene, state(scene, 1200, 200, 0), memory);
    check(result["score"].toDouble() == 0, "Ordered second zone cannot score before first");
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 100), memory);
    check(result["score"].toDouble() == 10 && !result["finished"].toBool(), "First ordered zone awards once");
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 200), memory);
    check(result["score"].toDouble() == 10, "One-shot stage cannot score twice");
    result = TaskEngine::evaluateCustom(scene, state(scene, 1200, 200, 300), memory);
    check(result["status"].toString() == "success" && result["score"].toDouble() == 30,
          "Ordered route completes with exact points");
    check(result["messages"].toArray().size() == 3, "Task messages and final announcement are retained");
    model["steps"] = QJsonArray{stage("stop", "first", 5)};
    compile(scene, model);
    memory = {};
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 0), memory);
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 900), memory);
    check(!result["finished"].toBool(), "Stationary stage waits requested duration");
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 1000), memory);
    check(result["status"].toString() == "success", "Stationary stage completes after one second");
    model["limit"] = .5;
    compile(scene, model);
    memory = {};
    TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 0), memory);
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 500), memory);
    check(result["failed"].toBool() && result["timedOut"].toBool(),
          "Task limit fails at exact elapsed boundary");
    model["limit"] = 0;
    model["steps"] = QJsonArray{stage("reach", "second")};
    model["violations"] = QJsonArray{QJsonObject{
        {"robot", "robot1"}, {"region", "first"}, {"penalty", 7}, {"action", "fail"}, {"message", "Запрет"}}};
    compile(scene, model);
    memory = {};
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 0), memory);
    check(result["failed"].toBool() && result["score"].toDouble() == -7 &&
              result["reason"].toString() == "Запрет",
          "Violation priority applies penalty and failure before stages");
    model["violations"] = QJsonArray{};
    model["steps"] = QJsonArray{stage("deliver", "first", 5)};
    auto is = scene["items"].toArray();
    is.append(QJsonObject{{"type", "can"}, {"id", "cargo1"}, {"x", 100}, {"y", 200}, {"radius", 33}});
    is.append(QJsonObject{{"type", "can"}, {"id", "cargo2"}, {"x", 1000}, {"y", 200}, {"radius", 33}});
    scene["items"] = is;
    compile(scene, model);
    memory = {};
    auto snap = state(scene, 700, 700, 0);
    result = TaskEngine::evaluateCustom(scene, snap, memory);
    check(result["score"].toDouble() == 5 && !result["finished"].toBool(),
          "Delivery awards each object separately");
    auto si = snap["items"].toArray();
    auto p = si[3].toObject();
    p["x"] = 250;
    si[3] = p;
    snap["items"] = si;
    snap["time"] = 100;
    result = TaskEngine::evaluateCustom(scene, snap, memory);
    check(result["score"].toDouble() == 10 && result["finished"].toBool(),
          "Simultaneous delivery completes after both objects enter");
    auto invalid = scene["task"].toObject();
    auto nodes = invalid["nodes"].toArray();
    nodes.append(QJsonObject{{"tag", "eval"}});
    invalid["nodes"] = nodes;
    check(!TaskEngine::validate(invalid, scene).isEmpty(), "Unknown task instructions are rejected");
    const auto n = [](QString tag, QJsonObject attrs = QJsonObject{}, QJsonArray children = QJsonArray{}) {
        return QJsonObject{{"tag", tag}, {"attrs", attrs}, {"children", children}};
    };
    auto timedTask = QJsonObject{
        {"nodes",
         QJsonArray{
             n("event", {{"id", "activate"}},
               {n("condition", {}, {n("inside", {{"objectId", "robot1"}, {"regionId", "first"}})}),
                n("triggers", {}, {n("setUp", {{"id", "later"}})})}),
             n("event", {{"id", "later"}, {"settedUpInitially", false}},
               {n("condition", {}, {n("timer", {{"timeout", 500}})}), n("triggers", {}, {n("success")})})}}};
    scene["task"] = timedTask;
    memory = {};
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 200), memory);
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 600), memory);
    check(!result["finished"].toBool(), "Enabled event timer begins at setUp instead of program start");
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 700), memory);
    check(result["status"].toString() == "success",
          "A delayed enabled event completes at its own timer boundary");
    auto invalidNumeric = timedTask;
    invalidNumeric["nodes"] = QJsonArray{n("timelimit", {{"value", "abc"}})};
    check(!TaskEngine::validate(invalidNumeric, scene).isEmpty(), "Invalid numeric rule values are rejected");
    auto cmTask = QJsonObject{
        {"coordinateUnit", "cm"},
        {"nodes",
         QJsonArray{
             n("event", {{"id", "position"}},
               {n("condition", {},
                  {n("equals", {}, {n("objectState", {{"object", "robot1.x"}}), n("int", {{"value", 20}})})}),
                n("triggers", {}, {n("success")})})}}};
    scene["task"] = cmTask;
    memory = {};
    result = TaskEngine::evaluateCustom(scene, state(scene, 200, 200, 0), memory);
    check(result["status"].toString() == "success",
          "Imported source objectState positions retain centimetre units");

    auto toolRobot =
        QJsonObject{{"id", 0},
                    {"x", 1000},
                    {"y", 1000},
                    {"angle", 0},
                    {"bodyLength", 40},
                    {"bodyWidth", 40},
                    {"sensors", QJsonArray{}},
                    {"mechanism", QJsonObject{{"type", "kicker"},
                                              {"port", "A"},
                                              {"x", 0},
                                              {"y", 0},
                                              {"angle", 0},
                                              {"initialAngle", 0},
                                              {"points", QJsonArray{QJsonArray{0, 0}, QJsonArray{400, 0}}}}}};
    QJsonObject toolScene{
        {"items", QJsonArray{zone("swing", 950, 985, 500, 30)}},
        {"robots", QJsonArray{toolRobot}},
        {"task", QJsonObject{{"nodes",
                              QJsonArray{n("event", {{"id", "tool-inside"}},
                                           {n("condition", {},
                                              {n("inside", {{"objectId", "robot1"}, {"regionId", "swing"}})}),
                                            n("triggers", {}, {n("success")})})}}}}};
    check(TaskEngine::validate(toolScene["task"].toObject(), toolScene).isEmpty(),
          "A task can use the complete mechanism footprint");
    memory = {};
    result = TaskEngine::evaluateCustom(toolScene, toolScene, memory);
    check(result["status"].toString() == "success",
          "A horizontal kicker is judged by its real beam and motor rather than two fixed fingers");
    toolRobot["mechanismAngle"] = 90;
    toolScene["robots"] = QJsonArray{toolRobot};
    memory = {};
    result = TaskEngine::evaluateCustom(toolScene, toolScene, memory);
    check(!result["finished"].toBool(),
          "A task uses the live mechanism angle when the kicker leaves its zone");
    toolRobot.remove("mechanismAngle");
    toolRobot["mechanismState"] = QJsonObject{{"angle", 90}};
    toolScene["robots"] = QJsonArray{toolRobot};
    memory = {};
    result = TaskEngine::evaluateCustom(toolScene, toolScene, memory);
    check(!result["finished"].toBool(), "Mechanism state snapshots retain the same judging footprint");
    TaskEditor editor(scene);
    check(editor.configuration() == scene, "Cancelling editor preserves original scene");
    std::cout << checks - failures << " / " << checks << " field and task checks passed\n";
    return failures ? 1 : 0;
}
