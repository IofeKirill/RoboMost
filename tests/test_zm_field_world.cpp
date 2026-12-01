#include "sim/FieldLibrary.h"
#include "sim/World.h"
#include <QGuiApplication>
#include <QJsonDocument>
#include <QSet>
#include <iostream>
#include <cmath>
using namespace studio;
static int checks = 0, failures = 0;

static void check(bool okay, const QString &message) {
    ++checks;
    if (!okay) {
        ++failures;
        std::cerr << "FAIL " << message.toStdString() << '\n';
    }
}

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (argc < 2) {
        std::cerr << "Expected source XML fixture\n";
        return 2;
    }
    QString error;
    QStringList warnings;
    auto scene = FieldLibrary::loadFile(QString::fromLocal8Bit(argv[1]), &error, &warnings);
    check(!scene.isEmpty() && error.isEmpty(), "Typed source XML imports: " + error);
    World world;
    check(world.loadScene(scene, &error), "Imported geometry accepted by World: " + error);
    if (failures)
        return 1;
    const auto robots = world.scene()["robots"].toArray();
    check(robots.size() == 4, "All four ZM source constructors imported");
    QSet<QString> constructors;
    for (const auto &entry : robots) {
        const auto robot = entry.toObject();
        const int id = robot["id"].toInt();
        const auto metadata = world.zmMetadata(id);
        check(robot["platform"] == "zmrobo", QString("Robot %1 keeps ZM platform").arg(id));
        check(!metadata.isEmpty(), "Native Python metadata available");
        constructors.insert(robot["chassis"].toString());
        check(robot["wear"].isDouble(), "Individual source wear retained");
        const auto before = world.snapshot(id);
        world.setRobotWear(id, 42);
        check(world.snapshot(id)["x"] == before["x"] && world.simulationTime() == 0,
              "Imported live wear preserves pose and clock");
        for (const auto &s : robot["sensors"].toArray()) {
            const auto sensor = s.toObject();
            const int port = sensor["port"].toInt();
            const auto value = world.zmCommand(id, "read", {port, sensor["type"]}, &error);
            (void)value;
            check(error.isEmpty(), QString("Source sensor %1/%2: ").arg(id).arg(port) + error);
        }
        const int left = metadata["left"].toInt();
        world.zmCommand(id, "motor", {left, 20}, &error);
        check(error.isEmpty(), "Source drive port executes");
        check(world.snapshot(id)["encoders"].toArray().size() == metadata["count"].toInt(),
              "Encoder capacity follows imported controller");
    }
    check(constructors.contains("e6-sport") && constructors.contains("m6") && constructors.contains("car"),
          "Distinct imported chassis remain distinct");
    world.step(.02);
    check(world.simulationTime() > 0, "Common native clock advances imported scene");
    std::cout << checks << " ZM import/world checks; " << failures << " failures\n";
    return failures ? 1 : 0;
}
