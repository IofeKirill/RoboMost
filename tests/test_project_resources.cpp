#include "app/ProjectResources.h"
#include "app/PortDeclarations.h"
#include "device/SensorCatalog.h"
#include "screen.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtEndian>
#include <QDebug>
#include <cmath>
#include <algorithm>

namespace {
int checks = 0;

void check(bool yes, const char *message) {
    ++checks;
    if (!yes)
        qFatal("Project resource check: %s", message);
}

void write(const QString &path, const QByteArray &bytes) {
    check(QDir().mkpath(QFileInfo(path).absolutePath()), "fixture parent directory created");
    QFile file(path);
    check(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "fixture file written");
}

QByteArray read(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly), "generated file opens");
    return file.readAll();
}

qint64 modificationTime(const QString &path) {
    return QFileInfo(path).lastModified().toMSecsSinceEpoch();
}

qint64 markPast(const QString &path) {
    QFile file(path);
    check(file.open(QIODevice::ReadWrite), "fixture timestamp file opens");
    const auto past = QDateTime::fromString("2001-02-03T04:05:06Z", Qt::ISODate);
    check(file.setFileTime(past, QFileDevice::FileModificationTime), "fixture modification time set");
    file.close();
    const auto actual = modificationTime(path);
    check(actual == past.toMSecsSinceEpoch(), "fixture has the known past modification time");
    return actual;
}

void put16(QByteArray &bytes, int offset, quint16 value) {
    qToLittleEndian<quint16>(value, reinterpret_cast<uchar *>(bytes.data() + offset));
}

void put32(QByteArray &bytes, int offset, quint32 value) {
    qToLittleEndian<quint32>(value, reinterpret_cast<uchar *>(bytes.data() + offset));
}

QByteArray stereoWave() {
    constexpr int frames = 160, channels = 2, rate = 16000, bits = 16;
    QByteArray bytes(44 + frames * channels * 2, 0);
    bytes.replace(0, 4, "RIFF");
    bytes.replace(8, 8, "WAVEfmt ");
    bytes.replace(36, 4, "data");
    put32(bytes, 4, quint32(bytes.size() - 8));
    put32(bytes, 16, 16);
    put16(bytes, 20, 1);
    put16(bytes, 22, channels);
    put32(bytes, 24, rate);
    put32(bytes, 28, rate * channels * bits / 8);
    put16(bytes, 32, channels * bits / 8);
    put16(bytes, 34, bits);
    put32(bytes, 40, frames * channels * bits / 8);
    for (int i = 0; i < frames; ++i) {
        const auto sample = qint16(std::sin(i * .25) * 14000);
        put16(bytes, 44 + i * 4, quint16(sample));
        put16(bytes, 46 + i * 4, quint16(sample / 2));
    }
    return bytes;
}

void compilePorts(const QString &folder, const QString &runtime, bool forcedHeader) {
    auto compiler = QStandardPaths::findExecutable("c++");
    if (compiler.isEmpty())
        compiler = QStandardPaths::findExecutable("g++");
    if (compiler.isEmpty())
        compiler = QStandardPaths::findExecutable("cl.exe");
    check(!compiler.isEmpty(), "C++ compiler is available for port declaration integration");
    const auto binary = QDir(folder).absoluteFilePath("ports-program.exe");
    const auto header = QDir(folder).absoluteFilePath("studio_ports.h");
    QStringList arguments;
    if (QFileInfo(compiler).baseName().compare("cl", Qt::CaseInsensitive) == 0) {
        arguments = QStringList{"/nologo", "/std:c++17", "/EHsc", "/utf-8", "/I" + runtime, "/I" + folder};
        if (forcedHeader)
            arguments << "/FI" + header;
        arguments << "main.cpp" << "helper.cpp" << "/Fe:" + binary;
    } else {
        arguments = QStringList{"-std=c++17", "-I", runtime, "-I", folder};
        if (forcedHeader)
            arguments << "-include" << header;
        arguments << "main.cpp" << "helper.cpp" << "-o" << binary;
    }
    QProcess process;
    process.setWorkingDirectory(folder);
    process.start(compiler, arguments);
    check(process.waitForFinished(30000), "port declaration integration compilation finishes");
    if (process.exitCode() != 0)
        qWarning().noquote() << process.readAllStandardError() << process.readAllStandardOutput();
    check(process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
          "visible aliases generated header and helper translation unit compile and link together");
    process.start(binary, QStringList{});
    check(process.waitForFinished(10000) && process.exitCode() == 0 &&
              process.exitStatus() == QProcess::NormalExit,
          "compiled program reads the configured enum values from both translation units");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    check(temp.isValid(), "isolated resource directory exists");
    const auto project = temp.filePath("project"), build = temp.filePath("build");
    check(QDir().mkpath(project), "project root exists");
    for (const auto &path : QStringList{"assets/picture.png", "assets/deep/data.txt", "картинки/поле.png"})
        check(studio::ProjectResources::safeRelativePath(path),
              "portable project-relative asset name accepted");
    for (const auto &path : QStringList{"", ".", "..", "../escape", "assets/../escape", "./picture.png",
                                        "assets//pic.png", "/absolute", "E:/outside.png", "E:\\outside.png",
                                        "..\\escape", "\\absolute", "assets/pic.png/"})
        check(!studio::ProjectResources::safeRelativePath(path),
              "absolute or ambiguous resource path rejected");
    check(!studio::ProjectResources::safeRelativePath(QString("bad") + QChar::Null + ".txt"),
          "NUL path rejected");
    const QJsonObject robot{
        {"leftPort", "C"},
        {"rightPort", "B"},
        {"reverseLeft", true},
        {"reverseRight", false},
        {"motorTypes", QJsonObject{{"A", "medium"}, {"B", "large"}, {"C", "medium"}, {"D", "none"}}},
        {"motorDevices",
         QJsonArray{QJsonObject{{"port", "A"}}, QJsonObject{{"port", "B"}}, QJsonObject{{"port", "C"}}}},
        {"motorReverse", QJsonObject{{"B", true}, {"C", false}}},
        {"motorNames", QJsonObject{{"A", "LIFT"}, {"B", "RIGHT_MOTOR"}}},
        {"sensorNames", QJsonObject{{"1", "COLOR_LEFT"}, {"4", "SPARE_SENSOR"}}},
        {"sensors",
         QJsonArray{
             QJsonObject{{"port", 1},
                         {"type", "color"},
                         {"mode", "rgbRaw"},
                         {"settings", QJsonObject{{"black", QJsonArray{1, 2, 3}},
                                                  {"white", QJsonArray{801, 902, 1003}}}}},
             QJsonObject{{"port", 2},
                         {"type", "gyro"},
                         {"mode", "angleAndRate"},
                         {"settings", QJsonObject{{"zeroAtStart", false}, {"offset", 17.5}}}},
             QJsonObject{{"port", 3},
                         {"type", "i2c"},
                         {"mode", "normal"},
                         {"settings", QJsonObject{{"i2cAddress7bit", 42},
                                                  {"i2cRegister", 16},
                                                  {"i2cReadLength", 4},
                                                  {"i2cFormat", "f32le"},
                                                  {"i2cWrite", "01A0"},
                                                  {"simulationValues", QJsonArray{0, 0, 128, 63}}}}}}}};
    QString error;
    const QString manualCode = "// Lesson code stays byte-for-byte.\n"
                               "constexpr MotorPort MANUAL_TOOL = D;\n"
                               "int main() { return MANUAL_TOOL == D && LIFT == A ? 0 : 1; }";
    const auto visible = studio::PortDeclarations::synchronize(manualCode, robot);
    check(visible.error.isEmpty() && visible.changed && visible.text.endsWith(manualCode) &&
              visible.text.startsWith("// <EV3-STUDIO-PORTS>\n"),
          "configured aliases are visible at the beginning while all manual code is retained");
    check(visible.text.contains("inline constexpr MotorPort LIFT = A;") &&
              visible.text.contains("inline constexpr SensorPort COLOR_LEFT = S1;") &&
              visible.text.contains("#include \"ev3.h\""),
          "visible declarations use exact entered names and typed canonical mappings");
    const auto repeated = studio::PortDeclarations::synchronize(visible.text, robot);
    check(repeated.error.isEmpty() && !repeated.changed && repeated.text == visible.text,
          "synchronizing the same aliases is idempotent");
    const QString outsidePrefix = "/* User license header. */\n";
    const QString outsideSuffix = "\n// User footer without final newline";
    const auto movedBlock = outsidePrefix + visible.text + outsideSuffix;
    auto visibleRenamedRobot = robot;
    auto visibleMotorNames = robot.value("motorNames").toObject();
    visibleMotorNames["A"] = "GrabMotor";
    visibleRenamedRobot["motorNames"] = visibleMotorNames;
    const auto renamedVisible = studio::PortDeclarations::synchronize(visible.text, visibleRenamedRobot);
    check(renamedVisible.error.isEmpty() && renamedVisible.changed &&
              renamedVisible.text.contains("MotorPort GrabMotor = A;") &&
              !renamedVisible.text.contains("MotorPort LIFT = A;") &&
              renamedVisible.text.count("// <EV3-STUDIO-PORTS>") == 1 &&
              renamedVisible.text.endsWith(manualCode),
          "renaming replaces the managed declaration once without changing manual aliases");
    auto unnamedRobot = robot;
    unnamedRobot["motorNames"] = QJsonObject{};
    unnamedRobot["sensorNames"] = QJsonObject{};
    const auto removed = studio::PortDeclarations::synchronize(renamedVisible.text, unnamedRobot);
    check(removed.error.isEmpty() && removed.changed && removed.text == manualCode,
          "deleting the last configured name restores the exact original manual source");
    check(studio::PortDeclarations::synchronize(movedBlock, unnamedRobot).text ==
              outsidePrefix + manualCode + outsideSuffix,
          "removing a moved block retains every manual prefix and suffix byte");
    const auto noPorts = studio::PortDeclarations::synchronize(manualCode, unnamedRobot);
    check(noPorts.error.isEmpty() && !noPorts.changed && noPorts.text == manualCode,
          "unnamed ports do not introduce a block or alter manually written aliases");
    const QString windowsCode =
        QString(QChar::ByteOrderMark) + "// Windows source\r\nint main()\r\n{ return 0; }";
    const auto windowsVisible = studio::PortDeclarations::synchronize(windowsCode, robot);
    auto windowsWithoutCrLf = windowsVisible.text;
    windowsWithoutCrLf.replace("\r\n", "");
    check(windowsVisible.error.isEmpty() && windowsVisible.text.startsWith(QChar::ByteOrderMark) &&
              !windowsWithoutCrLf.contains('\n') &&
              studio::PortDeclarations::synchronize(windowsVisible.text, unnamedRobot).text == windowsCode,
          "managed insertion and removal preserve BOM CRLF and the absence of a final newline");
    const auto emptyVisible = studio::PortDeclarations::synchronize({}, robot);
    check(emptyVisible.error.isEmpty() &&
              studio::PortDeclarations::synchronize(emptyVisible.text, unnamedRobot).text.isEmpty(),
          "an empty source can gain and lose its managed block without leftover whitespace");
    const QString quotedCode = R"CPP(const char *text = u8R"tag(
// <EV3-STUDIO-PORTS>
constexpr MotorPort LIFT = B;
// </EV3-STUDIO-PORTS>
)tag";
const char *quoted = "constexpr MotorPort LIFT = B; // <EV3-STUDIO-PORTS>";
/* constexpr MotorPort LIFT = B; */
namespace Other { constexpr MotorPort LIFT = C; }
struct State { MotorPort LIFT; };
int Read(MotorPort LIFT) { return LIFT; }
auto selectedPort = LIFT;
static_assert(RIGHT_MOTOR);
int main() { MotorPort LIFT = C; return Read(LIFT); }
)CPP";
    const auto quotedVisible = studio::PortDeclarations::synchronize(quotedCode, robot);
    check(quotedVisible.error.isEmpty() && quotedVisible.text.endsWith(quotedCode) &&
              studio::PortDeclarations::synchronize(quotedVisible.text, robot).text == quotedVisible.text,
          "comments literals raw strings local shadows and ordinary alias uses are preserved");
    for (const auto &declaration :
         QStringList{"constexpr MotorPort LIFT = B;", "constexpr MotorPort LIFT = A;", "const auto LIFT = B;",
                     "MotorPort LIFT;", "using LIFT = MotorPort;", "typedef MotorPort LIFT;", "int LIFT();",
                     "int first, LIFT;", "constexpr MotorPort (LIFT) = B;", "int (*LIFT)(int);",
                     "int value = B<C, LIFT = 0;", "enum MotorName { LIFT = 1 };",
                     "extern \"C\" { MotorPort LIFT; }", "#define LIFT B\n", "#define LIFT(x) (x)\n",
                     "#define \\\n LIFT B\n", "#undef EV3_STUDIO_PORT_DECLARATIONS\n"}) {
        const auto conflict = studio::PortDeclarations::synchronize(declaration, robot);
        check(!conflict.error.isEmpty() && conflict.text == declaration && !conflict.changed,
              "manual global declarations and macros produce an explicit conflict without edits");
    }
    for (const auto &broken : QStringList{
             "// <EV3-STUDIO-PORTS>\nint main() {}", "// </EV3-STUDIO-PORTS>\n// <EV3-STUDIO-PORTS>\n",
             visible.text + "\n// <EV3-STUDIO-PORTS>\n// </EV3-STUDIO-PORTS>\n"}) {
        const auto conflict = studio::PortDeclarations::synchronize(broken, robot);
        check(!conflict.error.isEmpty() && conflict.text == broken && !conflict.changed,
              "malformed or repeated managed markers never delete manual source");
    }
    auto guardRobot = unnamedRobot;
    guardRobot["motorNames"] = QJsonObject{{"B", "EV3_STUDIO_PORT_DECLARATIONS"}};
    check(!studio::PortDeclarations::synchronize(manualCode, guardRobot).error.isEmpty(),
          "the shared generated macro is reserved as an alias name");
    const auto bomMacro = QString(QChar::ByteOrderMark) + "#define LIFT B\nint main() {}\n";
    const auto bomConflict = studio::PortDeclarations::synchronize(bomMacro, robot);
    check(!bomConflict.error.isEmpty() && bomConflict.text == bomMacro,
          "BOM-prefixed preprocessor macros cannot silently override generated aliases");
    const auto header = build + "/studio_ports.h";
    check(studio::ProjectResources::writePortHeader(robot, header, &error) && error.isEmpty(),
          "C++ alias header generated");
    const auto aliases = read(header);
    check(aliases.contains("inline constexpr MotorPort LIFT = A;") &&
              aliases.contains("inline constexpr SensorPort COLOR_LEFT = S1;") &&
              aliases.contains("inline constexpr SensorPort SPARE_SENSOR = S4;"),
          "generated aliases preserve types and disconnected port names");
    const auto runtime =
        QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath()).absoluteFilePath("../runtime");
    check(QFileInfo::exists(runtime + "/ev3.h"), "actual runtime header is available for compilation checks");
    const QString compileBody = "int Helper();\nstatic_assert(LIFT == A && COLOR_LEFT == S1);\n"
                                "int main() { return Helper() == S1 ? 0 : 1; }\n";
    const auto compileVisible = studio::PortDeclarations::synchronize(compileBody, robot);
    check(compileVisible.error.isEmpty(), "compile fixture gets the actual managed block");
    write(build + "/main.cpp", compileVisible.text.toUtf8());
    write(build + "/helper.cpp", "#include \"ev3.h\"\nint Helper() { return COLOR_LEFT; }\n");
    compilePorts(build, runtime, true);
    const auto explicitBody = "#include \"studio_ports.h\"\n" + compileBody;
    write(build + "/main.cpp", studio::PortDeclarations::synchronize(explicitBody, robot).text.toUtf8());
    write(build + "/helper.cpp", "#include \"studio_ports.h\"\nint Helper() { return COLOR_LEFT; }\n");
    compilePorts(build, runtime, false);
    const auto emptyDeclarations = studio::PortDeclarations::guardedDeclarations(unnamedRobot, &error);
    check(error.isEmpty() && emptyDeclarations.contains("#define EV3_STUDIO_PORT_DECLARATIONS") &&
              !emptyDeclarations.contains("inline constexpr"),
          "a header with no aliases still guards stale managed blocks in all translation units");
    const auto headerTime = markPast(header);
    check(studio::ProjectResources::writePortHeader(robot, header, &error) &&
              modificationTime(header) == headerTime && read(header) == aliases,
          "identical aliases preserve header bytes and modification time for incremental builds");
    auto renamedRobot = robot;
    auto renamedMotors = robot.value("motorNames").toObject();
    renamedMotors["A"] = "GRAB";
    renamedRobot["motorNames"] = renamedMotors;
    check(studio::ProjectResources::writePortHeader(renamedRobot, header, &error),
          "changed alias header writes successfully");
    const auto renamedAliases = read(header);
    check(renamedAliases.size() == aliases.size() && renamedAliases != aliases &&
              renamedAliases.contains("MotorPort GRAB = A;") && modificationTime(header) != headerTime,
          "same-length alias changes update both generated bytes and modification time");
    check(studio::ProjectResources::writePortHeader(robot, header, &error), "original aliases restored");
    auto badRobot = robot;
    badRobot["sensorNames"] = QJsonObject{{"1", "LIFT"}};
    error.clear();
    check(!studio::ProjectResources::writePortHeader(badRobot, header, &error) && !error.isEmpty(),
          "duplicate aliases rejected before build");
    check(read(header) == aliases, "invalid aliases do not replace last valid header");
    const auto config = build + "/studio-config.txt";
    error.clear();
    check(studio::ProjectResources::writeDeviceConfig(robot, config, &error),
          "device configuration generated");
    const auto settings = read(config);
    check(settings.contains("motor.A.type=medium\n") && settings.contains("motor.D.type=none\n"),
          "connected and disconnected motor types preserved");
    check(settings.contains("motor.C.reverse=1\n") && settings.contains("motor.B.reverse=0\n"),
          "drive reversals override legacy per-port values consistently");
    check(settings.contains("sensor.1.mode=rgbRaw\n") && settings.contains("sensor.1.black=1,2,3\n") &&
              settings.contains("sensor.2.zeroAtStart=0\n") && settings.contains("sensor.2.offset=17.5\n"),
          "initial modes calibration and typed settings flattened without locale changes");
    check(settings.contains("sensor.3.i2cAddress7bit=42\n") &&
              settings.contains("sensor.3.i2cWrite=01A0\n") &&
              settings.contains("sensor.3.simulationValues=0,0,128,63\n") &&
              settings.contains("sensor.4.type=none\n"),
          "external settings and absent sensor explicit in runtime config");
    const auto configTime = markPast(config);
    check(studio::ProjectResources::writeDeviceConfig(robot, config, &error) &&
              modificationTime(config) == configTime && read(config) == settings,
          "identical device settings preserve config bytes and modification time");
    auto changedRobot = robot;
    auto changedSensors = robot.value("sensors").toArray();
    auto changedGyro = changedSensors[1].toObject();
    auto changedGyroSettings = changedGyro.value("settings").toObject();
    changedGyroSettings["offset"] = 18.5;
    changedGyro["settings"] = changedGyroSettings;
    changedSensors[1] = changedGyro;
    changedRobot["sensors"] = changedSensors;
    check(studio::ProjectResources::writeDeviceConfig(changedRobot, config, &error),
          "changed sensor configuration writes successfully");
    const auto changedSettings = read(config);
    check(changedSettings.size() == settings.size() && changedSettings != settings &&
              changedSettings.contains("sensor.2.offset=18.5\n") && modificationTime(config) != configTime,
          "same-length setting changes update the configuration and its modification time");
    check(studio::ProjectResources::writeDeviceConfig(robot, config, &error),
          "original device settings restored");

    QImage image(9, 2, QImage::Format_ARGB32);
    image.fill(Qt::white);
    image.setPixel(0, 0, qRgb(0, 0, 0));
    image.setPixel(7, 0, qRgb(0, 0, 0));
    image.setPixel(8, 0, qRgb(0, 0, 0));
    image.setPixel(2, 1, qRgba(0, 0, 0, 0));
    image.setPixel(3, 1, qRgb(64, 64, 64));
    check(QDir().mkpath(project + "/assets"), "asset folder created");
    check(image.save(project + "/assets/test.png"), "PNG fixture written");
    check(QDir().mkpath(project + "/картинки"), "Unicode asset folder created");
    check(image.save(project + "/картинки/поле.png"), "Unicode PNG fixture written");
    const auto wave = stereoWave();
    write(project + "/assets/tone.wav", wave);
    write(project + "/assets/data.txt", "line1\nline2\n");
    error.clear();
    check(studio::ProjectResources::stageAssets(
              project, {"assets/test.png", "assets/tone.wav", "assets/data.txt", "картинки/поле.png"}, build,
              &error) &&
              error.isEmpty(),
          "image sound and data resources staged together");
    const auto files = studio::ProjectResources::stagedFiles(build);
    check(files.contains("assets/test.png") && files.contains("assets/test.png.ev3img") &&
              files.contains("assets/tone.wav") && files.contains("assets/tone.wav.ev3.wav") &&
              files.contains("assets/data.txt") && files.contains("studio-config.txt"),
          "deployment manifest contains sources converted media and runtime settings");
    check(read(files.value("assets/tone.wav")) == wave &&
              read(files.value("assets/data.txt")) == QByteArray("line1\nline2\n"),
          "original sound and data resources copied exactly");
    const auto bitmap = ev3studio::display::Bitmap::load(files.value("assets/test.png.ev3img").toStdString());
    check(bitmap.width == 9 && bitmap.height == 2 && bitmap.pixel(0, 0) && bitmap.pixel(7, 0) &&
              bitmap.pixel(8, 0) && !bitmap.pixel(1, 0) && !bitmap.pixel(2, 1) && bitmap.pixel(3, 1),
          "staged PNG decodes with actual shared renderer including row padding and transparency");
    check(files.contains("картинки/поле.png.ev3img"), "Unicode asset appears in deployment manifest");
    const auto unicodeBitmap =
        ev3studio::display::Bitmap::load(files.value("картинки/поле.png.ev3img").toStdString());
    check(unicodeBitmap.width == 9 && unicodeBitmap.pixel(8, 0),
          "runtime image decoder opens staged Unicode path");
    const auto portableWave = read(files.value("assets/tone.wav.ev3.wav"));
    const auto *data = reinterpret_cast<const uchar *>(portableWave.constData());
    check(portableWave.startsWith("RIFF") && portableWave.mid(8, 4) == "WAVE" &&
              qFromLittleEndian<quint16>(data + 22) == 1 && qFromLittleEndian<quint32>(data + 24) == 8000 &&
              qFromLittleEndian<quint16>(data + 34) == 8,
          "brick sound converted to mono 8-bit 8000Hz WAV");
    int minimumSample = 255, maximumSample = 0;
    for (int i = 44; i < portableWave.size(); ++i) {
        minimumSample = std::min(minimumSample, int(quint8(portableWave[i])));
        maximumSample = std::max(maximumSample, int(quint8(portableWave[i])));
    }
    check(portableWave.size() == 124 && portableWave[44] == char(128) && minimumSample < 110 &&
              maximumSample > 145,
          "audio duration and varying samples survive normalization");

    const QStringList assetList{"assets/test.png", "assets/tone.wav", "assets/data.txt", "картинки/поле.png"};
    QMap<QString, qint64> stagedTimes;
    QMap<QString, QByteArray> stagedBytes;
    for (auto file = files.begin(); file != files.end(); ++file) {
        stagedTimes[file.value()] = markPast(file.value());
        stagedBytes[file.value()] = read(file.value());
    }
    const auto manifest = build + "/studio-assets.json";
    stagedTimes[manifest] = markPast(manifest);
    stagedBytes[manifest] = read(manifest);
    check(studio::ProjectResources::stageAssets(project, assetList, build, &error),
          "unchanged resources can be staged repeatedly");
    for (auto time = stagedTimes.begin(); time != stagedTimes.end(); ++time)
        check(modificationTime(time.key()) == time.value() &&
                  read(time.key()) == stagedBytes.value(time.key()),
              "unchanged assets conversions manifest and device config retain their bytes and timestamps");
    const QByteArray changedData("line1\nother\n");
    write(project + "/assets/data.txt", changedData);
    check(studio::ProjectResources::stageAssets(project, assetList, build, &error),
          "changed data resource stages successfully");
    const auto stagedData = build + "/assets/data.txt";
    check(changedData.size() == stagedBytes.value(stagedData).size() && read(stagedData) == changedData &&
              modificationTime(stagedData) != stagedTimes.value(stagedData),
          "same-length changed resource replaces staged bytes and modification time");
    for (auto time = stagedTimes.begin(); time != stagedTimes.end(); ++time)
        if (time.key() != stagedData)
            check(modificationTime(time.key()) == time.value(),
                  "changing one asset leaves unrelated staged files and manifest timestamps intact");

    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"assets/missing.png"},
                                                 temp.filePath("missing-build"), &error) &&
              !error.isEmpty(),
          "missing asset rejected");
    write(project + "/assets/test.png.ev3img", "reserved sidecar collision");
    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"assets/test.png", "assets/test.png.ev3img"},
                                                 temp.filePath("collision-build"), &error),
          "explicit asset cannot replace generated image sidecar");
    write(project + "/studio-config.txt", "reserved runtime configuration");
    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"studio-config.txt"},
                                                 temp.filePath("reserved-build"), &error),
          "asset cannot overwrite runtime configuration");
    error.clear();
    check(studio::ProjectResources::stageAssets(project, {"assets/data.txt"}, build, &error),
          "rebuilding with a reduced asset list succeeds");
    const auto reduced = studio::ProjectResources::stagedFiles(build);
    check(reduced.contains("assets/data.txt") && !reduced.contains("assets/test.png") &&
              !reduced.contains("assets/tone.wav.ev3.wav"),
          "removed assets are excluded from next deployment");
#ifdef Q_OS_UNIX
    const auto external = temp.filePath("outside");
    check(QDir().mkpath(external), "external path fixture exists");
    write(external + "/secret.txt", "outside\n");
    check(QFile::link(external + "/secret.txt", project + "/assets/escape.txt"),
          "source symlink fixture created");
    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"assets/escape.txt"},
                                                 temp.filePath("source-link-build"), &error),
          "source symlink cannot read outside project");
    const auto destination = temp.filePath("destination-link-build");
    check(QDir().mkpath(destination), "destination symlink build root exists");
    check(QFile::link(external, destination + "/assets"), "destination symlink fixture created");
    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"assets/data.txt"}, destination, &error) &&
              !QFileInfo::exists(external + "/data.txt"),
          "destination symlink cannot write outside build");
    const auto fileLinkBuild = temp.filePath("destination-file-link-build");
    check(QDir().mkpath(fileLinkBuild + "/assets"), "destination file-link fixture exists");
    const auto equalOutside = external + "/equal-data.txt";
    write(equalOutside, changedData);
    const auto outsideTime = markPast(equalOutside);
    check(QFile::link(equalOutside, fileLinkBuild + "/assets/data.txt"),
          "equal-content destination symlink created");
    error.clear();
    check(!studio::ProjectResources::stageAssets(project, {"assets/data.txt"}, fileLinkBuild, &error) &&
              !error.isEmpty() && read(equalOutside) == changedData &&
              modificationTime(equalOutside) == outsideTime,
          "identical bytes do not bypass destination symlink validation or touch outside files");
#endif
    qInfo() << checks << "project resource checks passed";
    return 0;
}
