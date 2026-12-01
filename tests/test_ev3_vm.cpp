#include "app/EV3VmCompiler.h"

#include <QDebug>
#include <QJsonArray>
#include <QtEndian>
#include <cstdlib>

namespace {

void check(bool condition, const QString &description) {
    if (condition) return;
    qCritical().noquote() << description;
    std::exit(EXIT_FAILURE);
}

QByteArray compile(const QString &source, const QJsonObject &robot) {
    const auto result = EV3VmCompiler::compile(source, robot);
    const auto &rbf = result.program;
    check(rbf.size() >= 29, "Expected EV3 bytecode: " + result.nativeReason);
    check(rbf.startsWith("LEGO") && qFromLittleEndian<quint32>(rbf.constData() + 4) == quint32(rbf.size()),
          "RBF header holds the exact image length");
    check(qFromLittleEndian<quint16>(rbf.constData() + 10) == 1 &&
              qFromLittleEndian<quint32>(rbf.constData() + 16) == 28 && rbf.back() == char(0x0a),
          "One executable VM thread with a terminating opcode");
    return rbf;
}

}

int main() {
    const QJsonObject robot{
        {"motorTypes", QJsonObject{{"A", "none"}, {"B", "large"}, {"C", "large"}, {"D", "none"}}},
        {"sensorNames", QJsonObject{{"1", "LEFT"}}},
        {"sensors", QJsonArray{QJsonObject{{"port", 1}, {"type", "color"}, {"mode", "reflected"}},
                               QJsonObject{{"port", 2}, {"type", "color"}, {"mode", "reflected"}}}}
    };

    const auto movement = QStringLiteral(R"cpp(#include "ev3.h"
        int main() {
            SetMotorSpeed(B, C, 100);
            Wait(1000);
            StopMotor(B, C, true);
            return 0;
        }
    )cpp");
    const auto paired = compile(movement, robot);
    check(paired.size() < 900, "Paired movement fits in one EV3 data packet");
    check(paired.contains(QByteArray::fromHex("a60006")) && paired.contains(QByteArray::fromHex("a3000601")),
          "The paired motor start and brake use the EV3 bitmask for B+C");
    auto slower = movement;
    slower.replace("100)", "80)");
    check(compile(slower, robot) != paired, "Editing motor speed updates the executable bytes");

    auto robotWithFourMotors = robot;
    robotWithFourMotors["motorTypes"] = QJsonObject{{"A", "large"}, {"B", "large"}, {"C", "large"}, {"D", "large"}};
    const auto grouped = compile(QStringLiteral(R"cpp(#include "ev3.h"
        int main() {
            SetMotorSpeed(A, B, C, D, 50);
            SetMotorPower(A, C, D, 20);
            SetMotorTime(A, B, D, 30, 250, false);
            SetMotorDegrees(A, B, C, D, 30, 90);
            StopMotor(A, C, D, false);
            return 0;
        }
    )cpp"), robotWithFourMotors);
    check(grouped.contains(QByteArray::fromHex("a6000f")) && grouped.contains(QByteArray::fromHex("a4000d14")) &&
              grouped.contains(QByteArray::fromHex("a6000b")) && grouped.contains(QByteArray::fromHex("aa000f")) &&
              grouped.contains(QByteArray::fromHex("a3000d00")),
          "Three and four selected motors compile to their EV3 masks for speed, power, time, angle and stop");

    const auto lineFollower = compile(QStringLiteral(R"cpp(#include "ev3.h"
        double speed = 70;
        double kP = 0.7;
        double last = 0;
        int main() {
            while (true) {
                double difference = GetColorReflected(S1) - GetColorReflected(S2);
                double correction = difference * kP + (difference - last);
                last = difference;
                SetMotorSpeed(B, speed + correction);
                SetMotorSpeed(C, speed - correction);
                if (GetColorReflected(LEFT) > 90) break;
                Wait(1);
            }
            StopMotor(B, C, true);
            return 0;
        }
    )cpp"), robot);
    check(lineFollower.size() < 900, "A reflected-light regulator fits in one data packet");
    check(lineFollower.contains(QByteArray::fromHex("991b")) || lineFollower.contains(QByteArray::fromHex("991c")),
          "The regulator uses the EV3 VM sensor opcode");

    for (const auto &source : {
        "#include <vector>\nint main() { return 0; }",
        "int main() { int *address = nullptr; return 0; }",
        "int main() { MissingCommand(); return 0; }",
        "int main() { SetMotorSpeed(B, C, ); return 0; }",
        "int main() { StopMotor(B, C, B); return 0; }"
    }) {
        const auto result = EV3VmCompiler::compile(QString::fromUtf8(source), robot);
        check(result.program.isEmpty() && !result.nativeReason.isEmpty(), "Falls back to ARM: " + QString::fromUtf8(source));
    }
}
