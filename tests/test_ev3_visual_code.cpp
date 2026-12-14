#include "app/EV3VisualCode.h"
#include <QCoreApplication>
#include <QDebug>
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using namespace studio::EV3VisualCode;
    const QString source = "int main() { SetMotorSpeed(B, 35); Wait(150); StopMotor(B); return 0; }";
    if (generate(source, {}, "cpp", nullptr) != source) return 1;
    for (QString language : {"python", "basic"}) {
        QString error;
        auto code = generate(source, {}, language, &error);
        if (!error.isEmpty() || !code.contains("150") || !code.contains("35")) {
            qCritical() << language << error << code; return 2;
        }
        if (!generate("invalid @", {}, language, &error).isEmpty() || error.isEmpty()) return 3;
    }
    return 0;
}
