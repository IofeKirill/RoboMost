#include "../app/Localization.h"
#include <QToolButton>
#include "ScrollSafeSpinBox.h"
#include "RobotSettingsPanel.h"
#include "SensorProperties.h"
#include "../app/ControllerProfile.h"
#include "../app/VexIQ.h"
#include "../sim/Canvas.h"
#include "../sim/World.h"
#include "../sim/ZMRobotData.h"
#include "../sim/LegoModelData.h"
#include "../device/SensorCatalog.h"
#include <QComboBox>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QLabel>
#include <QIcon>
#include <QScopedValueRollback>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <QTimer>
#include <algorithm>

namespace studio {
namespace {
QJsonObject inspectorSensor(QJsonObject sensor) {
    for (const auto *key : {"x", "y", "angle"}) sensor.remove(key);
    return sensor;
}
QJsonObject inspectorRobot(QJsonObject robot) {
    for (const auto *key : {"x", "y", "angle"}) robot.remove(key);
    auto mechanism = robot.value("mechanism").toObject();
    if (!mechanism.isEmpty()) {
        for (const auto *key : {"x", "y", "angle"}) mechanism.remove(key);
        robot["mechanism"] = mechanism;
    }
    QJsonArray sensors;
    for (const auto &value : robot.value("sensors").toArray()) sensors.append(inspectorSensor(value.toObject()));
    robot["sensors"] = sensors;
    return robot;
}
void select(QComboBox *box, const QString &value) {
    const int index = box->findData(value);
    box->setCurrentIndex(index >= 0 ? index : 0);
}
void choices(QComboBox *box, const QList<QPair<QString, QString>> &entries) {
    bool same = box->count() == entries.size();
    for (int i = 0; same && i < entries.size(); ++i)
        same = box->itemData(i).toString() == entries[i].second && box->itemText(i) == entries[i].first;
    if (same) return;
    // A model reset during QComboBox's currentIndexChanged can invalidate the
    // native popup's selection transaction. Keep unchanged models intact.
    const auto previous = box->currentData().toString();
    box->clear();
    for (const auto &entry : entries) box->addItem(entry.first, entry.second);
    select(box, previous);
}
void ensureMotor(QJsonObject &robot, const QString &port, const QString &fallback, const QString &role) {
    auto types = robot.value("motorTypes").toObject();
    QString type = types.value(port).toString("none");
    if (type == "none" || type.isEmpty()) type = fallback;
    types[port] = type;
    robot["motorTypes"] = types;
    auto devices = robot.value("motorDevices").toArray();
    bool found = false;
    for (int i = 0; i < devices.size(); ++i) {
        auto device = devices[i].toObject();
        if (device.value("port").toString() != port) continue;
        device["type"] = type; device["role"] = role; devices[i] = device; found = true; break;
    }
    if (!found) devices.append(QJsonObject{{"port", port}, {"type", type}, {"role", role}});
    robot["motorDevices"] = devices;
}
void visibleRow(QWidget *field, bool enabled) {
    field->setVisible(enabled);
    if (auto *form = qobject_cast<QFormLayout *>(field->parentWidget()->layout()))
        if (auto *label = form->labelForField(field)) label->setVisible(enabled);
}
}

QDoubleSpinBox *RobotSettingsPanel::addNumber(QFormLayout *form, const QString &key,
                                            const QString &label, double low, double high,
                                            const QString &suffix) {
    auto *control = new ScrollSafeSpinBox<QDoubleSpinBox>;
    control->setObjectName(QStringLiteral("robotSetting_") + key);
    control->setRange(low, high);
    control->setDecimals(2);
    control->setSuffix(suffix);
    control->setKeyboardTracking(false);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->addRow(label, control);
    m_numbers.insert(key, control);
    // Stepping with arrows applies immediately; keyboardTracking(false) still
    // waits for a complete typed number or focus change before valueChanged.
    connect(control, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &RobotSettingsPanel::commit);
    return control;
}

RobotSettingsPanel::RobotSettingsPanel(World *world, Canvas *canvas, QWidget *parent)
    : QWidget(parent), m_world(world), m_canvas(canvas) {
    setObjectName("robotSettingsPanel");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    auto *identity = new QGroupBox(studio::Localization::text("Робот"));
    auto *identityForm = new QFormLayout(identity);
    identityForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_controller = new QComboBox; m_controller->setObjectName("robotController");
    m_chassis = new QComboBox; m_chassis->setObjectName("robotChassis");
    m_motorType = new QComboBox; m_motorType->setObjectName("robotMotorProfile");
    m_motorType->addItem(studio::Localization::text("Обычные BE-3570A"), "standard"); m_motorType->addItem(studio::Localization::text("Спортивные BE-9523"), "sport");
    m_spikeModel = new QComboBox; m_spikeModel->setObjectName("spikeHubModel");
    m_spikeModel->addItem("SPIKE Prime · LEGO SPIKE App 3", "lego-prime");
    m_spikeModel->addItem("SPIKE Prime · Pybricks", "pybricks-prime");
    m_spikeModel->addItem("SPIKE Essential · Pybricks", "pybricks-essential");
    m_spikeModel->setToolTip(studio::Localization::text("Prime использует SPIKE App 3 или Pybricks. Для Essential выбери код Pybricks."));
    identityForm->addRow(studio::Localization::text("Контроллер"), m_controller); identityForm->addRow(studio::Localization::text("Робот"), m_chassis); identityForm->addRow(studio::Localization::text("Моторы"), m_motorType);
    identityForm->addRow(studio::Localization::text("Хаб SPIKE"), m_spikeModel);
    layout->addWidget(identity);
    for (auto *combo : {m_controller, m_chassis, m_motorType, m_spikeModel}) connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, &RobotSettingsPanel::commit);
    m_sensorGroup = new QGroupBox(studio::Localization::text("Датчик"));
    auto *sensorGroupLayout = new QVBoxLayout(m_sensorGroup);
    m_sensorPicker = new QComboBox;
    m_sensorPicker->setObjectName("robotSensorPicker");
    auto *deleteSensor = new QShortcut(QKeySequence(Qt::Key_Delete), m_sensorPicker);
    deleteSensor->setContext(Qt::WidgetShortcut);
    connect(deleteSensor, &QShortcut::activated, this, [this] {
        if (m_canvas->selectedRobot() == m_robotId && m_canvas->selectedSensorPort() > 0)
            m_canvas->deleteSelection();
    });
    sensorGroupLayout->addWidget(m_sensorPicker);
    m_sensorContainer = new QWidget;
    m_sensorLayout = new QVBoxLayout(m_sensorContainer);
    m_sensorLayout->setContentsMargins(0, 0, 0, 0);
    sensorGroupLayout->addWidget(m_sensorContainer);
    layout->addWidget(m_sensorGroup);
    connect(m_sensorPicker, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (m_updating) return;
        m_canvas->selectSensor(m_robotId, m_sensorPicker->currentData().toInt());
        refreshSensor();
    });
    auto *constructionToggle = new QToolButton(this);
    constructionToggle->setObjectName("robotConstructionToggle");
    constructionToggle->setText(studio::Localization::text("Конструкция"));
    constructionToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    constructionToggle->setArrowType(Qt::RightArrow);
    constructionToggle->setCheckable(true);
    constructionToggle->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    layout->addWidget(constructionToggle);
    auto *constructionBody = new QWidget(this);
    auto *constructionLayout = new QVBoxLayout(constructionBody);
    constructionLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(constructionBody);
    constructionBody->hide();
    connect(constructionToggle, &QToolButton::toggled, constructionBody, &QWidget::setVisible);
    connect(constructionToggle, &QToolButton::toggled, constructionToggle,
            [constructionToggle](bool open) { constructionToggle->setArrowType(open ? Qt::DownArrow : Qt::RightArrow); });
    auto *construction = new QGroupBox(studio::Localization::text("Размеры"));
    auto *dimensions = new QFormLayout(construction);
    dimensions->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addNumber(dimensions, "bodyLength", "Длина вдоль движения", 30, 1000);
    addNumber(dimensions, "bodyWidth", "Ширина", 30, 1000);
    addNumber(dimensions, "wheelDiameter", "Диаметр колёс", 10, 300);
    addNumber(dimensions, "track", "Колея", 20, 1000);
    constructionLayout->addWidget(construction);
    m_carGroup = new QGroupBox(studio::Localization::text("Рулевое управление"));
    auto *car = new QFormLayout(m_carGroup);
    car->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_drivePort = new QComboBox;
    m_drivePort->setObjectName("carTractionPort");
    m_steeringPort = new QComboBox;
    m_steeringPort->setObjectName("carSteeringPort");
    for (auto *box : {m_drivePort, m_steeringPort}) {
        for (const auto &port : {"A", "B", "C", "D"}) box->addItem(port, port);
        connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, &RobotSettingsPanel::commit);
    }
    car->addRow(studio::Localization::text("Мотор тяги"), m_drivePort);
    car->addRow(studio::Localization::text("Мотор руля"), m_steeringPort);
    addNumber(car, "wheelBase", "Колёсная база", 30, 1000);
    addNumber(car, "frontTrack", "Передняя колея", 20, 1000);
    addNumber(car, "rearTrack", "Задняя колея", 20, 1000);
    addNumber(car, "tractionRatio", "Передача привода", .05, 100, "");
    addNumber(car, "steeringRatio", "Передача руля", .05, 100, "");
    addNumber(car, "steeringLimit", "Предел поворота колёс", 1, 70, "°");
    addNumber(car, "initialSteeringAngle", "Начальный поворот", -70, 70, "°");
    auto *calibration = new QLabel(studio::Localization::text("Передача и предел руля настраиваются под собранный механизм."));
    calibration->setWordWrap(true);
    calibration->setProperty("role", "muted");
    car->addRow(calibration);
    m_differential = new QCheckBox(studio::Localization::text("Дифференциал"));
    m_differential->setObjectName("carDifferential");
    car->addRow(m_differential);
    connect(m_differential, &QCheckBox::toggled, this, &RobotSettingsPanel::commit);
    constructionLayout->addWidget(m_carGroup);
    auto *mechanismGroup = new QGroupBox(studio::Localization::text("Клешни и механизмы"));
    auto *mechanism = new QFormLayout(mechanismGroup);
    mechanism->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_mechanism = new QComboBox;
    m_mechanism->setObjectName("robotMechanismType");
    for (const auto &entry : QList<QPair<QString, QString>>{{"Нет", "none"}, {"Неподвижные клешни", "fixed"},
             {"Захват", "gripper"}, {"Пиналка", "kicker"}})
        m_mechanism->addItem(entry.first, entry.second);
    mechanism->addRow(studio::Localization::text("Механизм"), m_mechanism);
    m_shape = new QComboBox;
    m_shape->setObjectName("robotClawShape");
    for (const auto &entry : QList<QPair<QString, QString>>{{"Малая", "small"}, {"Большая", "large"},
             {"Узкая", "narrow"}, {"Прямая", "straight"}})
        m_shape->addItem(QIcon(":/images/zm_claw_" + entry.second + ".png"), entry.first, entry.second);
    m_shape->setIconSize(QSize(96, 54));
    mechanism->addRow(studio::Localization::text("Клешни"), m_shape);
    m_port = new QComboBox;
    m_port->setObjectName("robotMechanismPort");
    for (const auto &port : {"A", "B", "C", "D"}) m_port->addItem(port, port);
    mechanism->addRow(studio::Localization::text("Мотор механизма"), m_port);
    m_kickerLength = new QComboBox;
    m_kickerLength->setObjectName("robotKickerLength");
    for (const auto &entry : QList<QPair<QString, QString>>{{"Короткая", "short"}, {"Средняя", "medium"},
             {"Длинная", "long"}, {"Очень длинная", "extraLong"}})
        m_kickerLength->addItem(entry.first, entry.second);
    mechanism->addRow(studio::Localization::text("Длина пиналки"), m_kickerLength);
    addNumber(mechanism, "mechanismX", "Крепление вперёд", -1000, 1000);
    addNumber(mechanism, "mechanismY", "Крепление вправо", -1000, 1000);
    addNumber(mechanism, "mountAngle", "Поворот крепления", -180, 180, "°");
    addNumber(mechanism, "jawWidth", "Расстояние между осями", 8, 500);
    addNumber(mechanism, "maxOpening", "Раскрытие захвата", 0, 180, "°");
    addNumber(mechanism, "initialAngle", "Начальный угол механизма", -360, 360, "°");
    addNumber(mechanism, "ratio", "Передача механизма", .05, 100, "");
    auto *mountHint = new QLabel(studio::Localization::text("Перемещение — мышью на поле. Поворот — стрелкой у механизма."));
    mountHint->setObjectName("mechanismMountHint");
    mountHint->setWordWrap(true);
    mountHint->setProperty("role", "muted");
    mechanism->addRow(mountHint);
    constructionLayout->addWidget(mechanismGroup);
    layout->addStretch();
    for (auto *box : {m_mechanism, m_port, m_shape, m_kickerLength})
        connect(box, qOverload<int>(&QComboBox::currentIndexChanged), this, &RobotSettingsPanel::commit);
    for (auto *form : findChildren<QFormLayout *>()) {
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        for (int row = 0; row < form->rowCount(); ++row)
            if (auto *item = form->itemAt(row, QFormLayout::LabelRole))
                if (auto *label = qobject_cast<QLabel *>(item->widget())) {
                    label->setWordWrap(true);
                    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
                }
    }
    for (auto *combo : findChildren<QComboBox *>()) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(0);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    connect(canvas, &Canvas::selectionChanged, this, [this] {
        if (!m_updating && m_canvas->selectedRobot() == m_robotId) refresh();
    });
    refresh();
}

void RobotSettingsPanel::setRobotId(int id) {
    m_robotId = id;
    refresh();
}
void RobotSettingsPanel::selectSensor(int robotId, int port) {
    m_robotId = robotId;
    refresh();
    const int index = m_sensorPicker->findData(port);
    if (index >= 0) m_sensorPicker->setCurrentIndex(index);
    m_sensorGroup->setVisible(index >= 0);
    refreshSensor();
}
void RobotSettingsPanel::setEditingEnabled(bool enabled) {
    m_editable = enabled;
    setEnabled(enabled && !m_world->robotConfig(m_robotId).isEmpty());
}

void RobotSettingsPanel::refresh() {
    if (m_updating) return;
    const auto robot = m_world->robotConfig(m_robotId);
    setEnabled(m_editable && !robot.isEmpty());
    const int canvasRobot = m_canvas->selectedRobot(), canvasSensor = m_canvas->selectedSensorPort();
    if (robot == m_lastRobot && canvasRobot == m_lastCanvasRobot && canvasSensor == m_lastCanvasSensor) return;
    if (!m_lastRobot.isEmpty() && inspectorRobot(robot) == inspectorRobot(m_lastRobot) &&
        canvasRobot == m_lastCanvasRobot && canvasSensor == m_lastCanvasSensor) {
        // Pose updates arrive for every mouse move. The visible form has not
        // changed; keep its editor, focused control and scroll geometry intact.
        refreshSensor();
        m_lastRobot = robot;
        return;
    }
    QScopedValueRollback<bool> update(m_updating, true);
    // A picked sensor is the current editing target. Keep its first controls
    // above construction settings so they also fit a laptop-height viewport.
    auto *panelLayout = qobject_cast<QVBoxLayout *>(layout());
    const int sensorPosition = m_canvas->selectedRobot() == m_robotId && m_canvas->selectedSensorPort() > 0 ? 0 : 1;
    if (panelLayout->indexOf(m_sensorGroup) != sensorPosition) {
        panelLayout->removeWidget(m_sensorGroup);
        panelLayout->insertWidget(sensorPosition, m_sensorGroup);
    }
    const bool zm = ZMRobotData::isZM(robot), nxt = robot["controller"].toString() == "NXT";
    const bool vex = VexIQ::matches(robot);
    if (vex) {
        choices(m_controller, {{VexIQ::title("IQ2"), "IQ2"}, {VexIQ::title("IQ1"), "IQ1"}});
        choices(m_chassis, {{Localization::text("Стандартный робот"), "vex-sprint"}});
    } else if (zm) {
        choices(m_controller, {{"E6-RCU", "E6"}, {"M6-RCU", "M6"}, {"E7-RCU", "E7"}});
        choices(m_chassis, {{"E6 — обычная", "e6-standard"}, {"E6 — спортивная", "e6-sport"}, {"M6", "m6"}, {"Автомобиль", "car"}});
    } else {
        choices(m_controller, {{"EV3", "EV3"}, {"NXT", "NXT"}, {"SPIKE", "SPIKE"}});
        QList<QPair<QString, QString>> chassis{{"Двухколёсный", "standard"}};
        if (robot["drive"].toObject()["type"] == "car") chassis.append(qMakePair(QString("Автомобиль"), QString("car")));
        choices(m_chassis, chassis);
    }
    select(m_controller, robot["controller"].toString("EV3")); select(m_chassis, robot["chassis"].toString(robot["drive"].toObject()["type"] == "car" ? "car" : "standard"));
    select(m_motorType, robot["motorType"].toString("standard")); visibleRow(m_motorType, zm && robot["chassis"].toString().startsWith("e6-"));
    const bool spike = robot["controller"] == "SPIKE";
    const bool essential = spike && robot["spikeModel"] == "Essential";
    select(m_spikeModel, ControllerProfile::spikeProfile(robot));
    visibleRow(m_spikeModel, spike);
    const int ports = vex ? 12 : zm ? ZMRobotData::motorCount(robot) : nxt ? 3 : essential ? 2 : spike ? 6 : 4;
    QList<QPair<QString, QString>> portChoices;
    for (int i = 0; i < ports; ++i) {
        const auto port = vex ? QString(QChar('A' + i)) : ZMRobotData::portName(i);
        const auto caption = vex ? QString::number(i + 1) : zm ? QString("M%1").arg(i + 1) : port;
        portChoices.append(qMakePair(caption, port));
    }
    for (auto *box : {m_drivePort, m_steeringPort, m_port}) choices(box, portChoices);
    const auto drive = robot.value("drive").toObject();
    const bool car = drive.value("type").toString() == "car" || robot.value("driveType").toString() == "car";
    auto set = [this](const QString &key, double value) { m_numbers.value(key)->setValue(value); };
    set("bodyLength", robot.value("bodyLength").toDouble(car ? 311.6 : 124));
    set("bodyWidth", robot.value("bodyWidth").toDouble(car ? 180 : 164));
    set("wheelDiameter", robot.value("wheelDiameter").toDouble(56));
    set("track", robot.value("track").toDouble(120));
    set("wheelBase", drive.value("wheelBase").toDouble(216));
    set("frontTrack", drive.value("frontTrack").toDouble(151.488));
    set("rearTrack", drive.value("rearTrack").toDouble(134.456));
    set("tractionRatio", drive.value("tractionRatio").toDouble(.6));
    set("steeringRatio", drive.value("steeringRatio").toDouble(1));
    m_differential->setChecked(drive.value("differential").toBool(true));
    set("steeringLimit", drive.value("steeringLimit").toDouble(35));
    set("initialSteeringAngle", drive.value("initialSteeringAngle").toDouble());
    select(m_drivePort, drive.value("tractionPort").toString("B"));
    select(m_steeringPort, drive.value("steeringPort").toString("A"));
    const auto mech = robot.value("mechanism").toObject();
    // Imported geometry stays intact until an explicit new type or preset is chosen.
    select(m_mechanism, mech.value("type").toString(mech.isEmpty() ? "none" : "fixed"));
    const auto shape = mech.value("shape").toString("small");
    for (int i = m_shape->count() - 1; i >= 4; --i)
        if (m_shape->itemData(i).toString() != shape) m_shape->removeItem(i);
    if (m_shape->findData(shape) < 0) {
        m_shape->addItem(studio::Localization::text("Клешни из проекта"), shape);
        if (auto *model = qobject_cast<QStandardItemModel *>(m_shape->model()))
            model->item(m_shape->count() - 1)->setEnabled(false);
    }
    select(m_shape, shape);
    QString freePort = "A";
    const QString first = car ? m_drivePort->currentData().toString() : robot.value("leftPort").toString("B");
    const QString second = car ? m_steeringPort->currentData().toString() : robot.value("rightPort").toString("C");
    for (const auto &p : {"A", "B", "C", "D"})
        if (p != first && p != second) { freePort = p; break; }
    select(m_port, mech.value("port").toString(freePort));
    select(m_kickerLength, mech.value("lengthPreset").toString("short"));
    set("mechanismX", mech.value("x").toDouble(robot.value("bodyOffsetX").toDouble() + robot.value("bodyLength").toDouble(124) / 2));
    set("mechanismY", mech.value("y").toDouble());
    set("mountAngle", mech.value("angle").toDouble());
    set("jawWidth", mech.value("width").toDouble(mech.value("type").toString() == "gripper" ? 24 : 88));
    set("maxOpening", mech.value("maxOpening").toDouble(120));
    set("initialAngle", mech.value("initialAngle").toDouble());
    set("ratio", mech.value("ratio").toDouble(1));
    m_carGroup->setVisible(car);
    m_numbers.value("track")->setEnabled(!car);
    m_numbers.value("bodyWidth")->setEnabled(!zm);
    const int wanted = m_canvas->selectedSensorPort() > 0 ? m_canvas->selectedSensorPort() : m_sensorPicker->currentData().toInt();
    QList<QPair<QString, int>> sensorChoices;
    for (const auto &value : robot.value("sensors").toArray()) {
        const auto sensor = value.toObject();
        const auto port = sensor.value("port").toInt();
        const auto type = SensorCatalog::find(sensor.value("type").toString(), sensor);
        const auto label = QString(vex ? "%1 · %2" : zm ? "P%1 · %2" : "S%1 · %2")
                               .arg(port).arg(Localization::displayText(type.title));
        sensorChoices.append(qMakePair(label, port));
    }
    bool sameSensors = sensorChoices.size() == m_sensorPicker->count();
    for (int i = 0; sameSensors && i < sensorChoices.size(); ++i)
        sameSensors = m_sensorPicker->itemText(i) == sensorChoices[i].first &&
                      m_sensorPicker->itemData(i).toInt() == sensorChoices[i].second;
    if (!sameSensors) {
        m_sensorPicker->clear();
        for (const auto &entry : sensorChoices) m_sensorPicker->addItem(entry.first, entry.second);
    }
    const int index = m_sensorPicker->findData(wanted);
    m_sensorPicker->setCurrentIndex(index >= 0 ? index : 0);
    m_sensorGroup->setVisible(m_sensorPicker->count() > 0);
    visibility();
    refreshSensor();
    m_lastRobot = robot;
    m_lastCanvasRobot = canvasRobot;
    m_lastCanvasSensor = canvasSensor;
}

void RobotSettingsPanel::visibility() {
    const auto type = m_mechanism->currentData().toString();
    const bool active = type == "gripper" || type == "kicker";
    visibleRow(m_shape, type == "fixed");
    visibleRow(m_port, active);
    visibleRow(m_kickerLength, type == "kicker");
    for (const auto &key : {"mechanismX", "mechanismY", "mountAngle"}) visibleRow(m_numbers.value(key), false);
    visibleRow(m_numbers.value("jawWidth"), false);
    visibleRow(m_numbers.value("maxOpening"), false);
    visibleRow(m_numbers.value("initialAngle"), type == "kicker");
    visibleRow(m_numbers.value("ratio"), false);
    if (auto *hint = findChild<QLabel *>("mechanismMountHint")) hint->setVisible(type != "none");
}

void RobotSettingsPanel::refreshSensor() {
    QJsonObject sensor;
    const int port = m_sensorPicker->currentData().toInt();
    for (const auto &value : m_world->robotConfig(m_robotId).value("sensors").toArray())
        if (value.toObject().value("port").toInt() == port) sensor = value.toObject();
    if (m_sensorEditor && m_sensorEditorRobotId == m_robotId && inspectorSensor(sensor) == inspectorSensor(m_lastSensor)) {
        m_sensorEditor->updatePlacement(sensor);
        m_lastSensor = sensor;
        return;
    }
    m_lastSensor = sensor;
    if (m_sensorEditor) {
        m_sensorLayout->removeWidget(m_sensorEditor);
        m_sensorEditor->hide();
        m_sensorEditor->deleteLater();
        m_sensorEditor = nullptr;
    }
    m_sensorEditorRobotId = -1;
    if (sensor.isEmpty()) return;
    m_sensorEditorRobotId = m_robotId;
    auto *editor = m_sensorEditor = new SensorPropertiesEditor(sensor, nullptr, false);
    m_sensorLayout->addWidget(editor);
    connect(editor, &SensorPropertiesEditor::changed, this, [this, editor, port] {
        if (m_updating || !m_editable || editor != m_sensorEditor) return;
        QJsonObject sensor; QString error;
        if (!editor->configuration(&sensor, &error)) { emit errorOccurred(error); return; }
        QScopedValueRollback<bool> update(m_updating, true);
        m_canvas->applySensorSettings(m_robotId, port, sensor);
        for (const auto &value : m_world->robotConfig(m_robotId).value("sensors").toArray())
            if (value.toObject().value("port").toInt() == port) m_lastSensor = value.toObject();
        emit configurationEdited(m_robotId);
    });
}

void RobotSettingsPanel::commit() {
    if (m_updating || !m_editable) return;
    QScopedValueRollback<bool> update(m_updating, true);
    auto robot = m_world->robotConfig(m_robotId);
    if (robot.isEmpty()) return;
    const bool zm = ZMRobotData::isZM(robot);
    const auto controller = m_controller->currentData().toString();
    auto chassis = m_chassis->currentData().toString();
    if (VexIQ::matches(robot) && controller != robot.value("controller")) {
        robot["controller"] = controller;
        const bool applied = m_canvas->applyRobotConfiguration(m_robotId, robot);
        m_lastRobot = {};
        QTimer::singleShot(0, this, &RobotSettingsPanel::refresh);
        if (applied) emit configurationEdited(m_robotId);
        return;
    }
    if (zm && chassis.startsWith("e6-") && m_motorType->currentData().toString() != robot["motorType"].toString("standard")) chassis = m_motorType->currentData() == "sport" ? "e6-sport" : "e6-standard";
    if (controller != robot["controller"].toString("EV3") || (zm && chassis != robot["chassis"].toString("e6-standard"))) {
        auto changed = zm ? ZMRobotData::defaults(controller, chassis, m_robotId) : robot;
        for (auto key : {"id", "name", "x", "y", "angle", "mechanism", "cells", "motorNames"}) if (robot.contains(key)) changed[key] = robot[key];
        changed["controller"] = controller;
        const auto oldChassis = robot.value("chassis").toString("e6-standard");
        if (zm && controller == robot["controller"] && oldChassis.startsWith("e6-") && chassis.startsWith("e6-")) {
            for (auto key : {"leftPort", "rightPort", "motorTypes", "motorDevices", "motorReverse", "motorBrake",
                             "sensorNames", "sensorPortProfiles", "reverseLeft", "reverseRight", "wear",
                             "wheelDiameter", "track", "bodySize", "bodyLength", "bodyWidth"})
                if (robot.contains(key)) changed[key] = robot[key];
            // The sport chassis mounts the left motor the other way round. Preserve
            // the effective direction, including a deliberate pre-existing reversal.
            if (ZMRobotData::sport(robot) != ZMRobotData::sport(changed))
                changed["reverseLeft"] = !robot.value("reverseLeft").toBool();
            changed.remove("drive");
            changed.remove("axleOffsetX");
            changed = ZMRobotData::normalize(changed);
        }
        if (!zm) {
            auto base = World::defaultScene("empty")["robots"].toArray().first().toObject();
            for (auto key : {"bodyLength", "bodyWidth", "bodyOffsetX", "wheelDiameter", "track", "axleOffsetX", "profile", "drive"}) {
                changed.remove(key); if (base.contains(key)) changed[key] = base[key];
            }
            if (controller == "NXT" || controller == "SPIKE") {
                const auto defaults = controller == "SPIKE" ? LegoModelData::spikeGeometryDefaults() : LegoModelData::nxtGeometryDefaults();
                for (auto it = defaults.begin(); it != defaults.end(); ++it) changed[it.key()] = it.value();
            } else { changed["bodyLength"] = 124.; changed["bodyWidth"] = 164.; changed["bodyOffsetX"] = -.252 * 124.; }
        }
        QSet<QString> validTypes; for (const auto &type : SensorCatalog::forRobot(changed)) validTypes.insert(type.id);
        QJsonArray sensors;
        for (const auto &value : robot["sensors"].toArray()) {
            const auto sensor = value.toObject();
            if (sensor["port"].toInt() <= (zm ? ZMRobotData::sensorCount(changed) : 4) && validTypes.contains(sensor["type"].toString())) sensors.append(sensor);
        }
        changed["sensors"] = sensors;
        if (controller == "SPIKE") { changed.remove("motorDevices"); changed.remove("motorTypes"); }
        if (controller == "NXT") {
            auto motors = changed["motorTypes"].toObject(); motors.remove("D"); changed["motorTypes"] = motors;
            auto names = changed["motorNames"].toObject(); names.remove("D"); changed["motorNames"] = names;
            QJsonArray devices; for (const auto &v : changed["motorDevices"].toArray()) if (v.toObject()["port"] != "D") devices.append(v); changed["motorDevices"] = devices;
        }
        const bool applied = m_canvas->applyRobotConfiguration(m_robotId, changed);
        // Finish native popup activation before repopulating dependent controls.
        m_lastRobot = {};
        QTimer::singleShot(0, this, &RobotSettingsPanel::refresh);
        if (applied) emit configurationEdited(m_robotId);
        return;
    }
    if (controller == "SPIKE" && sender() == m_spikeModel) {
        const auto previous = robot["spikeModel"].toString("Prime");
        ControllerProfile::setSpikeProfile(robot, m_spikeModel->currentData().toString());
        const auto next = robot["spikeModel"].toString();
        if (previous != next) {
            const QStringList portFields{"leftPort", "rightPort", "reverseLeft", "reverseRight", "drive",
                "motorDevices", "motorTypes", "motorReverse", "motorNames", "sensorNames",
                "sensors", "sensorPortProfiles", "mechanism"};
            auto profiles = robot["spikePortProfiles"].toObject();
            QJsonObject previousPorts;
            for (const auto &key : portFields) {
                if (robot.contains(key)) previousPorts[key] = robot[key];
                robot.remove(key);
            }
            profiles[previous] = previousPorts;
            auto newPorts = profiles.value(next).toObject();
            if (newPorts.isEmpty()) {
                newPorts = next == "Essential"
                    ? QJsonObject{{"leftPort", "A"}, {"rightPort", "B"},
                                  {"motorTypes", QJsonObject{{"A", "medium"}, {"B", "medium"}}}}
                    : QJsonObject{{"leftPort", "B"}, {"rightPort", "C"}};
            }
            for (auto it = newPorts.constBegin(); it != newPorts.constEnd(); ++it) robot[it.key()] = it.value();
            robot["spikePortProfiles"] = profiles;
        }
        const bool applied = m_canvas->applyRobotConfiguration(m_robotId, robot);
        m_lastRobot = {};
        QTimer::singleShot(0, this, &RobotSettingsPanel::refresh);
        if (applied) emit configurationEdited(m_robotId);
        return;
    }
    if (zm) robot["motorType"] = m_motorType->currentData().toString();
    auto number = [this](const QString &key) { return m_numbers.value(key)->value(); };
    const double oldLength = robot.value("bodyLength").toDouble(124);
    robot["bodyLength"] = number("bodyLength"); robot["bodyWidth"] = number("bodyWidth");
    robot["wheelDiameter"] = number("wheelDiameter"); robot["track"] = number("track");
    if (zm) { robot["bodySize"] = number("bodyLength"); robot["bodyWidth"] = number("bodyLength") * (robot["chassis"] == "car" ? 1080. / 1920. : 1.); }
    auto drive = robot.value("drive").toObject();
    const bool car = drive.value("type").toString() == "car";
    if (!car && oldLength > 0) robot["bodyOffsetX"] = robot.value("bodyOffsetX").toDouble(-.252 * oldLength) * number("bodyLength") / oldLength;
    if (car) {
        if (m_drivePort->currentData() == m_steeringPort->currentData()) { emit errorOccurred("Для тяги и руля выбери разные моторы."); return; }
        drive["tractionPort"] = m_drivePort->currentData().toString(); drive["steeringPort"] = m_steeringPort->currentData().toString();
        for (const auto &key : {"wheelBase", "frontTrack", "rearTrack", "tractionRatio", "steeringRatio", "steeringLimit", "initialSteeringAngle"}) drive[key] = number(key);
        drive["wheelDiameter"] = number("wheelDiameter");
        drive["differential"] = m_differential->isChecked();
        robot["leftPort"] = drive.value(zm ? "steeringPort" : "tractionPort");
        robot["rightPort"] = drive.value(zm ? "tractionPort" : "steeringPort");
        auto motorTypes = robot.value("motorTypes").toObject();
        for (const auto &p : {drive.value("tractionPort").toString(), drive.value("steeringPort").toString()})
            if (motorTypes.value(p).toString("none") == "none") motorTypes[p] = "large";
        robot["motorTypes"] = motorTypes;
        ensureMotor(robot, drive.value("tractionPort").toString(), "large", "left");
        ensureMotor(robot, drive.value("steeringPort").toString(), "large", "right");
        robot["drive"] = drive;
    }
    const auto type = m_mechanism->currentData().toString();
    if (type == "none") robot.remove("mechanism");
    else {
        const QString first = car ? drive.value("tractionPort").toString() : robot.value("leftPort").toString("B");
        const QString second = car ? drive.value("steeringPort").toString() : robot.value("rightPort").toString("C");
        const QString port = m_port->currentData().toString();
        if (type != "fixed" && (port == first || port == second)) { emit errorOccurred("Мотор механизма уже используется для движения. Выбери свободный порт."); return; }
        auto mech = robot.value("mechanism").toObject();
        const bool changedType = mech.value("type").toString(mech.isEmpty() ? "none" : "fixed") != type;
        const bool changedPreset = sender() == m_shape;
        if (changedType || (type == "fixed" && changedPreset)) {
            const auto previous = mech;
            mech = QJsonObject{{"type", type}};
            for (const auto &key : {"x", "y", "angle"})
                if (previous.contains(key)) mech[key] = previous[key];
            if (type == "fixed") {
                mech["shape"] = m_shape->currentData().toString();
                mech["artworkPreset"] = "static-claw-v1";
            }
        }
        if (zm) mech["platform"] = "zmrobo";
        mech["type"] = type;
        if (type == "kicker" || type == "gripper") mech["port"] = port;
        if (type == "kicker") {
            if (changedType || sender() == m_kickerLength) {
                mech["lengthPreset"] = m_kickerLength->currentData().toString();
                mech.remove("points"); mech.remove("length"); mech.remove("kickerLength");
            }
            if (changedType || sender() == m_numbers.value("initialAngle"))
                mech["initialAngle"] = number("initialAngle");
        }
        robot["mechanism"] = mech;
        if (type == "gripper" || type == "kicker") ensureMotor(robot, port, "medium", "aux");
    }
    if (zm && !qFuzzyCompare(oldLength, number("bodyLength"))) {
        auto scaled = robot["drive"].toObject(); scaled.remove("chassisPolygons"); robot["drive"] = scaled; robot = ZMRobotData::normalize(robot);
    }
    const bool applied = m_canvas->applyRobotConfiguration(m_robotId, robot);
    visibility();
    m_lastRobot = {};
    QTimer::singleShot(0, this, &RobotSettingsPanel::refresh);
    if (applied) emit configurationEdited(m_robotId);
}
}
