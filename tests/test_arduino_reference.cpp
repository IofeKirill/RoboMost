#include "arduino/ArduinoReference.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSet>
#include <cstdio>

using namespace studio::arduino;
namespace {
int failures = 0, checks = 0;
void require(bool value, const char *message) {
    ++checks;
    if (!value) { ++failures; std::fprintf(stderr, "FAIL: %s\n", message); }
}
QJsonObject named(const QJsonArray &commands, const QString &name, const QString &folder = {}) {
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        if (command.value("name") == name && (folder.isEmpty() || command.value("libraryFolder") == folder)) return command;
    }
    return {};
}
}
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto commands = ArduinoReference::commands();
    const auto coverage = ArduinoReference::coverage();
    require(commands.size() > 4000, "The offline reference loads the full generated public-header inventory");
    require(coverage.value("libraryCount").toInt() == 26, "All26 pinned libraries have reference folders");
    require(coverage.value("standardReferencePages").toInt() == 261, "All official standard language index pages are represented");
    require(coverage.value("standardCommandCount").toInt() > 300, "Standard Arduino and built-in library reference is populated");
    QSet<QString> ids, packages;
    for (const auto &entry : commands) {
        const auto command = entry.toObject();
        const auto id = command.value("id").toString();
        require(!id.isEmpty() && !ids.contains(id), "Reference IDs are unique and stable");
        ids.insert(id);
        require(!command.value("name").toString().isEmpty() && !command.value("signature").toString().isEmpty(), "Every reference has a name and syntax");
        require(!command.value("description").toString().trimmed().isEmpty(), "Every reference explains the command or its library purpose");
        require(!command.value("category").toString().isEmpty(), "Every reference has a navigable category");
        require(ArduinoReference::find(id) == command, "Indexed lookup preserves the complete overload record");
        if (!command.value("libraryFolder").toString().isEmpty()) packages.insert(command.value("libraryFolder").toString());
    }
    require(packages.size() == 26, "No pinned library is lost when loading the catalogue");
    require(!named(commands, "pinMode").isEmpty() && !named(commands, "Wire.beginTransmission").isEmpty(), "Core and Wire calls have dedicated help");
    require(!named(commands, "Servo.attach", "Servo").isEmpty(), "Servo public API is included");
    int attaches = 0;
    for (const auto &entry : commands) if (entry.toObject().value("name") == "Servo.attach") ++attaches;
    require(attaches == 2, "Both pinned Servo.attach overloads are retained");
    require(named(commands, "AccelStepper.computeNewSpeed", "AccelStepper").isEmpty(), "Protected stepper implementation methods are not user commands");
    require(!named(commands, "AccelStepper.run", "AccelStepper").isEmpty() && !named(commands, "GStepper2.setTarget", "GyverStepper").isEmpty(), "Both stepper APIs have actual pinned-header signatures");
    require(!named(commands, "IRrecv.decodedIRData", "IRremote").isEmpty(), "Public receiver data are available alongside callable methods");
    require(!named(commands, "NEO_GRB", "Adafruit_NeoPixel").isEmpty(), "Library configuration constants are discoverable");
    require(!named(commands, "CFastLED.show", "FastLED").isEmpty() && !named(commands, "CFastLED.addLeds", "FastLED").isEmpty(), "Conditional FastLED class helpers do not hide its main public API");
    require(!named(commands, "ServoSmooth.tick", "ServoSmooth").isEmpty() && !named(commands, "Button.click", "EncButton").isEmpty(), "Public inherited methods are indexed for the concrete user class");
    require(!named(commands, "GyverLCD_UTF8.setCursor", "GyverLCD").isEmpty() && !named(commands, "GyverLCD_UTF8.print", "GyverLCD").isEmpty(), "Template inheritance retains LCD control and Print API");
    const auto resolution = named(commands, "analogWriteResolution");
    require(!resolution.isEmpty() && !resolution.value("availableOnAvr").toBool(true), "Architecture-specific Arduino calls do not claim Uno/Nano/Mega availability");
    const auto completions = ArduinoReference::completionCommands();
    QSet<QString> names;
    for (const auto &entry : completions) {
        const auto record = entry.toObject();
        require(!names.contains(record.value("name").toString()), "Completion merges overloads instead of creating duplicate names");
        names.insert(record.value("name").toString());
        require(record.value("kind") != "library" && record.value("kind") != "constructor", "Completion never inserts an overview include or constructor by a colliding name");
    }
    require(ArduinoReference::completionCommands() == completions, "Cached completion records are stable across requests");
    const auto servo = named(commands, "Servo.attach", "Servo");
    const auto dark = ArduinoReference::helpHtml(servo, false), light = ArduinoReference::helpHtml(servo, true);
    require(dark != light && dark.contains(QString::fromUtf8("Синтаксис")), "Help has readable theme-aware content");
    require(!dark.contains("Servo_h") && !dark.contains("Аргумент из сигнатуры"), "Implementation guards and placeholder parameter prose stay out of visible help");
    QJsonObject hostile{{"title", "<script>"}, {"description", "<img src=x>"}, {"signature", "value<T>()"}};
    const auto escaped = ArduinoReference::helpHtml(hostile, false);
    require(!escaped.contains("<script>") && escaped.contains("&lt;script&gt;"), "Reference strings are escaped as text");
    // Optional explicit SDK byte check is used by the release verification.
    if (argc > 1) {
        const QDir sdk(QString::fromLocal8Bit(argv[1]));
        for (const auto &entry : coverage.value("libraries").toArray()) {
            const auto library = entry.toObject();
            for (const auto &value : library.value("headers").toArray()) {
                const auto record = value.toObject();
                QFile file(sdk.filePath("user/libraries/" + library.value("folder").toString() + "/" + record.value("file").toString()));
                require(file.open(QIODevice::ReadOnly), "Every indexed header exists in the pinned SDK");
                const auto actual = QString::fromLatin1(QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex());
                require(actual == record.value("sha256").toString(), "Reference signatures use the distributed SDK header bytes");
            }
        }
    }
    std::printf("%s Arduino reference: %d checks, %d records, %d completions, %d failures\n", failures ? "FAIL" : "PASS", checks, commands.size(), completions.size(), failures);
    return failures ? 1 : 0;
}
