#include "ui/BrickWidget.h"
#include "ui/PortsDialog.h"
#include "device/SensorGeometry.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDebug>
#include <QFocusEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QStandardItemModel>
#include <QVector>

namespace {
int checks = 0;

void check(bool condition, const char *description) {
    ++checks;
    if (!condition)
        qFatal("Brick/ports check failed: %s", description);
}

QJsonObject sensor(const QJsonObject &robot, int port) {
    for (const auto &value : robot.value("sensors").toArray())
        if (value.toObject().value("port").toInt() == port)
            return value.toObject();
    return {};
}

QJsonObject motor(const QJsonObject &robot, const QString &port) {
    for (const auto &value : robot.value("motorDevices").toArray())
        if (value.toObject().value("port").toString() == port)
            return value.toObject();
    return {};
}

QComboBox *combo(QObject &dialog, const QString &name) {
    auto *result = dialog.findChild<QComboBox *>(name);
    check(result != nullptr, "port control exists");
    return result;
}

void select(QObject &dialog, const QString &name, const QString &value) {
    auto *control = combo(dialog, name);
    const int index = control->findData(value);
    check(index >= 0, "port option exists");
    control->setCurrentIndex(index);
}

QPointF brickPoint(const QWidget &brick, const QPointF &source) {
    QSizeF fitted(960, 1280);
    fitted.scale(QSizeF(brick.size()) - QSizeF(8, 8), Qt::KeepAspectRatio);
    return QPointF((brick.width() - fitted.width()) / 2, (brick.height() - fitted.height()) / 2) +
           QPointF(source.x() * fitted.width() / 960, source.y() * fitted.height() / 1280);
}

void mouse(QWidget &brick, QEvent::Type type, const QPointF &position, Qt::MouseButton button,
           Qt::MouseButtons buttons) {
    QMouseEvent event(type, position, position, brick.mapToGlobal(position.toPoint()), button, buttons,
                      Qt::NoModifier);
    QApplication::sendEvent(&brick, &event);
}

void key(QWidget &brick, QEvent::Type type, int code) {
    QKeyEvent event(type, code, Qt::NoModifier);
    QApplication::sendEvent(&brick, &event);
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    const QJsonObject original{
        {"id", 3},
        {"name", "Test EV3"},
        {"x", 410},
        {"y", 620},
        {"angle", 20},
        {"bodyLength", 160},
        {"track", 120},
        {"leftPort", "B"},
        {"rightPort", "C"},
        {"reverseLeft", true},
        {"reverseRight", false},
        {"custom", "preserved"},
        {"motorTypes", QJsonObject{{"B", "large"}, {"C", "medium"}}},
        {"motorDevices",
         QJsonArray{QJsonObject{
             {"port", "B"}, {"type", "large"}, {"x", 11}, {"y", -59}, {"angle", 31}, {"custom", true}}}},
        {"sensors",
         QJsonArray{QJsonObject{{"port", 1},
                                {"type", "color"},
                                {"x", 88},
                                {"y", 25},
                                {"angle", 45},
                                {"mode", "color"},
                                {"settings", QJsonObject{{"black", QJsonArray{3, 4, 5}},
                                                         {"white", QJsonArray{800, 900, 1020}},
                                                         {"customCalibration", 7}}},
                                {"custom", "calibrated"}},
                    QJsonObject{{"port", 2}, {"type", "ultrasonic"}, {"x", 91}, {"y", -17}, {"angle", 90}}}}};
    studio::PortsDialog ports(original);
    auto *apply = ports.findChild<QPushButton *>("applyPorts");
    check(apply && apply->isEnabled(), "valid existing ports can be applied");
    auto result = ports.configuration();
    check(result.value("custom").toString() == "preserved" && result.value("x").toInt() == 410,
          "robot geometry and unrelated metadata preserved");
    // The dialog may add profile metadata; every existing field must retain its value.
    const auto expectedSensor = sensor(original, 1), preservedSensor = sensor(result, 1);
    bool originalFieldsPreserved = true;
    for (auto field = expectedSensor.begin(); field != expectedSensor.end(); ++field)
        originalFieldsPreserved &= preservedSensor.value(field.key()) == field.value();
    check(originalFieldsPreserved, "existing sensor pose calibration and unknown fields preserved");
    check(studio::SensorGeometry::direction(preservedSensor) == "down" &&
              studio::SensorGeometry::heightModules(preservedSensor) == 1 &&
              studio::SensorGeometry::heightMm(preservedSensor) == 8,
          "legacy optical configuration without mounting fields means down at one 8mm module");
    check(motor(result, "B").value("x").toInt() == 11 && motor(result, "B").value("angle").toInt() == 31 &&
              motor(result, "B").value("custom").toBool(),
          "existing motor pose and metadata preserved");
    check(combo(ports, "sensorMode1")->count() == 5, "five EV3 color modes available");
    select(ports, "sensorMode1", "rgbRaw");
    select(ports, "sensorType2", "none");
    select(ports, "sensorType3", "gyro");
    result = ports.configuration();
    check(sensor(result, 1).value("mode").toString() == "rgbRaw", "selected color mode saved");
    check(sensor(result, 1).value("angle").toInt() == 45, "mode change preserves manual placement");
    check(sensor(result, 2).isEmpty(), "disconnected sensor removed");
    check(sensor(result, 3).value("type").toString() == "gyro" && sensor(result, 3).contains("x"),
          "new sensor receives a usable field position");
    select(ports, "motorTypeA", "medium");
    const auto roleEnabled = [](QComboBox *box, const QString &role) {
        return qobject_cast<QStandardItemModel *>(box->model())->item(box->findData(role))->isEnabled();
    };
    auto *roleA = combo(ports, "motorRoleA");
    check(!roleEnabled(roleA, "left"), "an assigned wheel role is disabled on the other ports");
    select(ports, "motorRoleB", "aux");
    check(roleEnabled(roleA, "left"), "the role is available again when it is cleared");
    select(ports, "motorRoleA", "left");
    check(apply->isEnabled(), "wheel assignment can move to another port");
    auto *reverseA = ports.findChild<QCheckBox *>("motorReverseA");
    check(reverseA, "reverse setting exists");
    reverseA->setChecked(true);
    result = ports.configuration();
    check(result.value("leftPort").toString() == "A" && result.value("reverseLeft").toBool(),
          "wheel role and reverse follow selected port");
    check(motor(result, "B").value("role").toString() == "aux", "old wheel becomes auxiliary motor");
    select(ports, "motorTypeC", "none");
    check(apply->isEnabled() && roleEnabled(roleA, "right"), "a single drive motor can be saved");
    check(ports.configuration().value("rightPort").toString("missing").isEmpty(),
          "disconnection clears the right wheel rather than reassigning it");
    apply->click();
    check(ports.result() == QDialog::Accepted, "Apply accepts actual port configuration");

    studio::PortsDialog spike(QJsonObject{{"controller", "SPIKE"}, {"leftPort", ""}, {"rightPort", ""},
                                          {"motorTypes", QJsonObject{{"A", "large"}}}});
    select(spike, "motorTypeA", "large");
    auto *applySpike = spike.findChild<QPushButton *>("applyPorts");
    check(applySpike && applySpike->isEnabled(), "SPIKE accepts a single auxiliary motor");
    const auto oneMotor = spike.configuration();
    check(oneMotor.value("leftPort").toString("missing").isEmpty() &&
          oneMotor.value("rightPort").toString("missing").isEmpty() &&
          motor(oneMotor, "A").value("role").toString() == "aux" &&
          oneMotor.value("motorDevices").toArray().size() == 1,
          "a SPIKE auxiliary motor retains its port without reserving either wheel");

    studio::BrickWidget brick;
    brick.resize(480, 640);
    brick.show();
    app.processEvents();
    QVector<QPair<int, bool>> events;
    QObject::connect(&brick, &studio::BrickWidget::buttonChanged,
                     [&events](int bit, bool pressed) { events.append({bit, pressed}); });
    const QVector<QPair<int, QPointF>> buttons{{1, {505, 710}}, {2, {505, 820}},  {4, {505, 920}},
                                               {8, {650, 820}}, {16, {360, 820}}, {32, {300, 640}}};
    for (const auto &button : buttons) {
        events.clear();
        const QPointF point = brickPoint(brick, button.second);
        mouse(brick, QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton);
        mouse(brick, QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton);
        check(events == QVector<QPair<int, bool>>{{button.first, true}, {button.first, false}},
              "physical artwork hotspot sends correct EV3 button press and release");
    }
    events.clear();
    key(brick, QEvent::KeyPress, Qt::Key_Left);
    key(brick, QEvent::KeyPress, Qt::Key_Return);
    key(brick, QEvent::KeyRelease, Qt::Key_Left);
    key(brick, QEvent::KeyRelease, Qt::Key_Return);
    check(events == QVector<QPair<int, bool>>{{16, true}, {2, true}, {16, false}, {2, false}},
          "keyboard supports independent simultaneous buttons");
    events.clear();
    key(brick, QEvent::KeyPress, Qt::Key_Escape);
    QFocusEvent blur(QEvent::FocusOut);
    QApplication::sendEvent(&brick, &blur);
    check(events == QVector<QPair<int, bool>>{{32, true}, {32, false}}, "focus loss releases held buttons");
    const auto blank = brick.grab().toImage();
    brick.setSnapshot({{"screen", QJsonArray{QJsonObject{{"x", 0}, {"y", 0}, {"text", "EV3 READY"}}}}});
    const auto drawn = brick.grab().toImage();
    int changed = 0;
    const QRect display(brickPoint(brick, {282, 193}).toPoint(), brickPoint(brick, {729, 478}).toPoint());
    for (int y = 0; y < blank.height(); ++y)
        for (int x = 0; x < blank.width(); ++x)
            if (blank.pixel(x, y) != drawn.pixel(x, y)) {
                ++changed;
                check(display.contains(x, y), "screen rendering stays within real display");
            }
    check(changed > 30, "snapshot text renders into brick LCD");
    if (argc > 1) {
        brick.resize(480, 640);
        brick.grab().save(QString::fromLocal8Bit(argv[1]) + "/brick.png");
        studio::PortsDialog preview(original);
        preview.resize(640, 520);
        preview.grab().save(QString::fromLocal8Bit(argv[1]) + "/ports.png");
    }
    qInfo() << checks << "brick/ports checks passed";
    return 0;
}
