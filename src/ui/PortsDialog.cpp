#include "../app/Localization.h"
#include "PortsDialog.h"
#include "PortMapWidget.h"
#include <QScrollArea>
#include "MotorRoles.h"
#include "../device/SensorCatalog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPalette>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>

namespace studio {
namespace {

QString portName(int index) {
    return QString(QChar('A' + index));
}

QJsonObject deviceForPort(const QJsonArray &devices, const QJsonValue &port) {
    for (const auto &value : devices) {
        const auto device = value.toObject();
        if (device.value("port") == port)
            return device;
    }
    return {};
}

void selectData(QComboBox *combo, const QString &value) {
    const int index = combo->findData(value);
    if (index >= 0)
        combo->setCurrentIndex(index);
}

class MotorReverseCheckBox final : public QCheckBox {
public:
    QSize sizeHint() const override { return {28, 28}; }

protected:
    bool hitButton(const QPoint &position) const override { return rect().contains(position); }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);

        const auto group = isEnabled() ? QPalette::Active : QPalette::Disabled;
        const auto text = palette().color(group, QPalette::Text);
        const auto accent = palette().color(QPalette::Active, QPalette::Link);
        const bool highlighted = isEnabled() && isChecked();
        painter.setPen(QPen(highlighted ? accent : text, 1.6));
        painter.setBrush(highlighted ? accent : palette().color(group, QPalette::Base));
        painter.drawRoundedRect(QRectF(-9, -9, 18, 18), 3, 3);

        if (isChecked()) {
            const QColor mark = !highlighted ? text
                : accent.lightness() >= 128 ? QColor("#13232f") : QColor(Qt::white);
            painter.setPen(QPen(mark, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF check[] = {{-4.5, 0}, {-1.4, 3.1}, {4.8, -3.5}};
            painter.drawPolyline(check, 3);
        }
        if (hasFocus()) {
            painter.setPen(QPen(accent, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(-12, -12, 24, 24), 5, 5);
        }
    }
};

} // namespace

PortsDialog::PortsDialog(const QJsonObject &robot, QWidget *parent, Scope scope, const QJsonObject &initialModes,
                         const QJsonValue &portNames, PortValidator portValidator)
    : QDialog(parent), m_robot(robot), m_scope(scope), m_initialSensorModes(initialModes),
      m_portValidator(std::move(portValidator)) {
    m_nxt = robot.value("controller").toString() == "NXT";
    m_spike = robot.value("controller").toString() == "SPIKE";
    const bool water = robot.value("aqua3D").toBool();
    const bool essential = m_spike && robot["spikeModel"] == "Essential";
    const bool readOnlyRobot = m_scope == Scope::DiagramReadOnlyRobot;
    const QString spikePorts = essential ? QStringLiteral("A–B") : QStringLiteral("A–F");
    m_motorCount = m_spike ? (essential ? 2 : 6) : m_nxt ? 3 : 4;
    m_sensorCount = m_spike ? m_motorCount : 4;
    setWindowTitle(m_spike ? studio::Localization::text("Устройства и порты SPIKE") : m_nxt ? studio::Localization::text("Устройства и порты NXT") : studio::Localization::text("Устройства и порты EV3"));
    resize(820, 560);
    auto *layout = new QVBoxLayout(this);
    auto *detailPane = new QScrollArea(this);
    detailPane->setWidgetResizable(true);
    auto *detail = new QWidget(detailPane);
    detailPane->setWidget(detail);
    auto *details = new QVBoxLayout(detail);
    if (m_spike || m_nxt) {
        auto *description = new QLabel(m_spike
            ? studio::Localization::text("Порты %1. К каждому подключается один мотор или датчик. "
                              "В SPIKE App 3 используется port.A, в Pybricks — Port.A.").arg(spikePorts)
            : studio::Localization::text("Выбери подключения и задай имена для программы NXC. "
                              "Моторные выходы обозначаются OUT_A–OUT_C, входы датчиков — IN_1–IN_4. "
                              "Датчики размещаются перетаскиванием на поле."));
        description->setWordWrap(true);
        details->addWidget(description);
    }
    auto *motorGroup = new QGroupBox(m_spike ? studio::Localization::text("Порты %1 · моторы").arg(spikePorts) : m_nxt ? studio::Localization::text("Выходы A–C · моторы NXT") : studio::Localization::text("Выходы A–D · моторы"));
    auto *motors = new QGridLayout(motorGroup);
    motors->addWidget(new QLabel(studio::Localization::text("Порт")), 0, 0);
    motors->addWidget(new QLabel(studio::Localization::text("Имя в программе")), 0, 1);
    if (!readOnlyRobot) {
        motors->addWidget(new QLabel(studio::Localization::text("Мотор")), 0, 2);
        motors->addWidget(new QLabel(studio::Localization::text("Назначение")), 0, 3);
        motors->addWidget(new QLabel(studio::Localization::text("Реверс")), 0, 4);
    }
    const auto motorTypes = robot.value("motorTypes").toObject();
    const auto motorDevices = robot.value("motorDevices").toArray();
    const auto motorReverse = robot.value("motorReverse").toObject();
    const auto programNames = portNames.toObject();
    const auto motorNames = (portNames.isObject() ? programNames : robot).value("motorNames").toObject();
    const auto drive = robot.value("drive").toObject();
    const bool car = drive.value("type").toString() == "car";
    const auto leftPort = car ? drive.value("tractionPort").toString("B") : robot.value("leftPort").toString("B");
    const auto rightPort = car ? drive.value("steeringPort").toString("A") : robot.value("rightPort").toString("C");
    for (int i = 0; i < m_motorCount; ++i) {
        const auto port = portName(i);
        const auto existing = deviceForPort(motorDevices, port);
        auto *name = m_motorNames[i] = new QLineEdit;
        name->setObjectName("motorName" + port);
        name->setPlaceholderText(studio::Localization::text("Необязательно"));
        name->setText(motorNames.value(port).toString(portNames.isObject() ? QString() : existing.value("name").toString()));
        name->setToolTip(studio::Localization::text("Имя порта в программе: буквы, цифры и _. Например, MOTOR_LEFT."));
        auto *type = m_motorTypes[i] = new QComboBox(motorGroup);
        type->setObjectName("motorType" + port);
        type->addItem(studio::Localization::text("Не подключён"), "none");
        type->addItem(m_spike ? studio::Localization::text("Большой угловой мотор") : m_nxt ? studio::Localization::text("Мотор NXT") : studio::Localization::text("Большой мотор"), "large");
        if (!m_nxt) type->addItem(m_spike ? studio::Localization::text("Средний угловой мотор") : studio::Localization::text("Средний мотор"), "medium");
        const QString defaultType = (port == leftPort || port == rightPort) ? "large" : "none";
        const auto initialType = existing.value("type").toString(motorTypes.value(port).toString(defaultType));
        if (type->findData(initialType) < 0)
            type->addItem(studio::Localization::text("Недоступный мотор: ") + initialType, initialType);
        selectData(type, initialType);
        auto *role = m_motorRoles[i] = new QComboBox(motorGroup);
        role->setObjectName("motorRole" + port);
        role->addItem(studio::Localization::text("Другой"), "aux");
        role->addItem(car ? studio::Localization::text("Тяга") : studio::Localization::text("Левое колесо"), "left");
        role->addItem(car ? studio::Localization::text("Руль") : studio::Localization::text("Правое колесо"), "right");
        selectData(role, port == leftPort ? "left" : port == rightPort ? "right" : "aux");
        auto *reverse = m_motorReverse[i] = m_nxt || m_spike ? new QCheckBox : new MotorReverseCheckBox;
        reverse->setObjectName("motorReverse" + port);
        reverse->setAccessibleName(studio::Localization::text("Реверс мотора ") + port);
        reverse->setToolTip(studio::Localization::text("Изменить направление вращения этого мотора"));
        reverse->setParent(motorGroup);
        reverse->setChecked(motorReverse.contains(port) ? motorReverse.value(port).toBool()
                            : existing.contains("reverse") ? existing.value("reverse").toBool()
                            : port == leftPort ? robot.value("reverseLeft").toBool()
                            : port == rightPort ? robot.value("reverseRight").toBool() : false);
        motors->addWidget(new QLabel(port), i + 1, 0);
        motors->addWidget(name, i + 1, 1);
        if (readOnlyRobot) {
            type->hide();
            role->hide();
            reverse->hide();
        } else {
            motors->addWidget(type, i + 1, 2);
            motors->addWidget(role, i + 1, 3);
            motors->addWidget(reverse, i + 1, 4, Qt::AlignCenter);
        }
        connect(name, &QLineEdit::textChanged, this, [this] { updateValidation(); });
        connect(type, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateValidation(); });
        connect(role, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { updateValidation(); });
    }
    motors->setColumnStretch(1, 1);
    if (!readOnlyRobot) {
        motors->setColumnStretch(2, 1);
        motors->setColumnStretch(3, 1);
    }
    details->addWidget(motorGroup);
    if (water) {
        auto *cargo = new QLabel(this);
        cargo->setWordWrap(true);
        const auto updateCargo = [this, cargo] {
            QStringList freePorts;
            for (int i = 0; i < m_motorCount; ++i)
                if (m_motorRoles[i]->currentData().toString() == "aux") freePorts.append(portName(i));
            cargo->setVisible(freePorts.size() == 2);
            if (freePorts.size() == 2)
                cargo->setText(Localization::text("В водной модели выдвижение манипулятора — %1, захват — %2. Свободные от гребных колёс порты назначаются автоматически.")
                    .arg(freePorts.at(0), freePorts.at(1)));
        };
        for (int i = 0; i < m_motorCount; ++i)
            connect(m_motorRoles[i], qOverload<int>(&QComboBox::currentIndexChanged), this, updateCargo);
        updateCargo();
        details->addWidget(cargo);
    }

    auto *sensorGroup = new QGroupBox(m_spike ? studio::Localization::text("Порты %1 · датчики").arg(spikePorts) : studio::Localization::text("Входы S1–S4 · датчики"));
    auto *sensors = new QGridLayout(sensorGroup);
    sensors->addWidget(new QLabel(studio::Localization::text("Порт")), 0, 0);
    sensors->addWidget(new QLabel(studio::Localization::text("Имя в программе")), 0, 1);
    sensors->addWidget(new QLabel(studio::Localization::text("Датчик")), 0, 2);
    sensors->addWidget(new QLabel(studio::Localization::text("Начальный режим")), 0, 3);
    const auto sensorNames = (portNames.isObject() ? programNames : robot).value("sensorNames").toObject();
    for (int i = 0; i < m_sensorCount; ++i) {
        const auto port = QString::number(i + 1);
        const auto connected = deviceForPort(robot.value("sensors").toArray(), i + 1);
        const auto existing = connected.isEmpty()
                                  ? robot.value("sensorPortProfiles").toObject().value(port).toObject()
                                  : connected;
        m_sensorBases[i] = existing;
        auto *name = m_sensorNames[i] = new QLineEdit;
        name->setObjectName("sensorName" + port);
        name->setPlaceholderText(studio::Localization::text("Необязательно"));
        name->setText(sensorNames.value(port).toString(portNames.isObject() ? QString() : existing.value("name").toString()));
        name->setToolTip(studio::Localization::text("Имя датчика в программе, например COLOR_LEFT."));
        auto *type = m_sensorTypes[i] = new QComboBox;
        type->setObjectName("sensorType" + port);
        for (const auto &entry : SensorCatalog::forRobot(m_robot)) {
            if (m_robot.value("aqua3D").toBool() &&
                !QStringList{"none", "color", "gyro", "ultrasonic"}.contains(entry.id)) continue;
            if (m_robot.value("simulation3D").toBool() &&
                !QStringList{"none", "color", "gyro", "ultrasonic", "touch", "ir", "compass", "irseeker",
                             "nxt_light", "nxt_color", "nxt_touch", "nxt_ultrasonic"}.contains(entry.id)) continue;
            type->addItem(Localization::displayText(entry.title), entry.id);
            if (!m_availableSensorTypes.contains(entry.id)) m_availableSensorTypes.append(entry.id);
        }
        const auto initialType = connected.isEmpty()
                                     ? QString("none")
                                     : SensorCatalog::normaliseType(existing.value("type").toString("none"));
        if (type->findData(initialType) < 0) {
            const auto title = Localization::displayText(SensorCatalog::find(initialType).title);
            const auto label = m_nxt || m_spike
                ? Localization::text("Недоступен для %1: %2").arg(m_robot["controller"].toString(), title)
                : initialType;
            type->addItem(label, initialType);
        }
        selectData(type, initialType);
        auto *mode = m_sensorModes[i] = new QComboBox;
        mode->setObjectName("sensorMode" + port);
        const auto profiles = existing.value("profiles").toObject();
        for (auto it = profiles.begin(); it != profiles.end(); ++it)
            m_sensorProfiles[i][it.key()] = it.value().toObject();
        const auto savedType = SensorCatalog::normaliseType(existing.value("type").toString("none"));
        if (savedType != "none") {
            auto profile = m_sensorProfiles[i].value(savedType);
            profile["mode"] = SensorCatalog::normaliseMode(savedType, existing.value("mode"), m_robot);
            profile["settings"] = existing.value("settings").toObject();
            m_sensorProfiles[i][savedType] = profile;
        }
        if (savedType == initialType)
            m_sensorSettings[i] = existing.value("settings").toObject();
        m_currentSensorTypes[i] = initialType;
        sensors->addWidget(new QLabel(m_spike ? portName(i) + " · port." + portName(i) : "S" + port), i + 1, 0);
        sensors->addWidget(name, i + 1, 1);
        sensors->addWidget(type, i + 1, 2);
        sensors->addWidget(mode, i + 1, 3);
        updateSensorType(i, SensorCatalog::normaliseMode(initialType, existing.value("mode"), m_robot));
        if (readOnlyRobot) {
            type->setEnabled(false);
        }
        connect(name, &QLineEdit::textChanged, this, [this] { updateValidation(); });
        connect(type, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, i] {
            updateSensorType(i);
            updateValidation();
        });
    }
    sensors->setColumnStretch(1, 1);
    sensors->setColumnStretch(2, 1);
    sensors->setColumnStretch(3, 1);
    details->addWidget(sensorGroup);
    auto *modeHint = new QLabel(editsDeviceModes()
        ? tr("Режимы и параметры зависят от типа датчика. Команды чтения могут переключать режим автоматически. "
             "Параметры отдельного датчика открываются щелчком по нему на поле.")
        : tr("Имена портов и начальные режимы сохраняются в блок-схеме. «Как у робота» использует настройку робота. "
             "Команды чтения могут переключать режим во время выполнения."));
    modeHint->setWordWrap(true);
    details->addWidget(modeHint);
    if (readOnlyRobot) {
        layout->addWidget(detailPane, 1);
    } else {
        const auto readMotor = [this](int i) {
            const auto type = m_motorTypes[i]->currentData().toString();
            auto title = m_motorNames[i]->text().trimmed();
            if (title.isEmpty()) title = m_motorRoles[i]->currentData() == "aux"
                ? m_motorTypes[i]->currentText() : m_motorRoles[i]->currentText();
            return QJsonObject{{"title", type == "none" ? QString() : title}, {"type", type},
                               {"role", m_motorRoles[i]->currentData().toString()},
                               {"reverse", m_motorReverse[i]->isChecked()}, {"name", m_motorNames[i]->text()}};
        };
        const auto writeMotor = [this](int i, const QJsonObject &state) {
            selectData(m_motorTypes[i], state.value("type").toString("none"));
            selectData(m_motorRoles[i], state.value("role").toString("aux"));
            m_motorReverse[i]->setChecked(state.value("reverse").toBool());
            m_motorNames[i]->setText(state.value("name").toString());
        };
        const auto readSensor = [this](int i) {
            const auto type = m_sensorTypes[i]->currentData().toString();
            auto title = m_sensorNames[i]->text().trimmed();
            if (title.isEmpty()) {
                title = m_sensorTypes[i]->currentText();
                const auto y = m_sensorBases[i].value("y").toDouble();
                if (qAbs(y) > 1) title += y < 0 ? Localization::text(" · левый") : Localization::text(" · правый");
            }
            QJsonObject profiles;
            for (auto it = m_sensorProfiles[i].cbegin(); it != m_sensorProfiles[i].cend(); ++it) profiles[it.key()] = it.value();
            return QJsonObject{{"title", type == "none" ? QString() : title}, {"type", type},
                               {"name", m_sensorNames[i]->text()}, {"mode", m_sensorModes[i]->currentData().toString()},
                               {"base", m_sensorBases[i]}, {"profiles", profiles}, {"settings", m_sensorSettings[i]}};
        };
        const auto writeSensor = [this](int i, const QJsonObject &state) {
            const QSignalBlocker blockType(m_sensorTypes[i]);
            const QSignalBlocker blockMode(m_sensorModes[i]);
            const auto type = state.value("type").toString("none");
            m_currentSensorTypes[i] = type;
            m_sensorBases[i] = state.value("base").toObject();
            m_sensorSettings[i] = state.value("settings").toObject();
            m_sensorProfiles[i].clear();
            const auto profiles = state.value("profiles").toObject();
            for (auto it = profiles.constBegin(); it != profiles.constEnd(); ++it) m_sensorProfiles[i][it.key()] = it.value().toObject();
            selectData(m_sensorTypes[i], type);
            m_sensorModes[i]->clear();
            updateSensorType(i, state.value("mode").toString());
            if (!editsDeviceModes()) selectData(m_sensorModes[i], state.value("mode").toString());
            m_sensorNames[i]->setText(state.value("name").toString());
        };
        QList<PortMapWidget::Binding> bindings;
        if (m_spike) {
            for (int i = 0; i < m_sensorCount; ++i) {
                const auto port = portName(i);
                bindings.append({{"smart:" + port, port, QStringLiteral("Разъёмы SPIKE")},
                    [readMotor, readSensor, i] {
                        const auto motor = readMotor(i), sensor = readSensor(i);
                        const auto motorTitle = motor.value("title").toString();
                        return QJsonObject{{"motor", motor}, {"sensor", sensor}, {"title", motorTitle.isEmpty()
                            ? sensor.value("title").toString() : motorTitle}};
                    }, [writeMotor, writeSensor, i](const QJsonObject &state) {
                        writeMotor(i, state.value("motor").toObject());
                        writeSensor(i, state.value("sensor").toObject());
                    }, [this, i](const QJsonObject &state) {
                        return m_motorTypes[i]->findData(state.value("motor").toObject().value("type").toString()) >= 0 &&
                               m_sensorTypes[i]->findData(state.value("sensor").toObject().value("type").toString()) >= 0;
                    }});
            }
        } else {
            for (int i = 0; i < m_motorCount; ++i) {
                const auto port = portName(i);
                bindings.append({{"motor:" + port, port, QStringLiteral("Выходы моторов")},
                    [readMotor, i] { auto state = readMotor(i); state["group"] = "motor"; return state; },
                    [writeMotor, i](const QJsonObject &state) { writeMotor(i, state); },
                    [this, i](const QJsonObject &state) {
                        return state.value("group") == "motor" && m_motorTypes[i]->findData(state.value("type").toString()) >= 0;
                    }});
            }
            for (int i = 0; i < m_sensorCount; ++i) {
                const auto port = QString::number(i + 1);
                bindings.append({{"input:" + port, "S" + port, QStringLiteral("Входы датчиков")},
                    [readSensor, i] { auto state = readSensor(i); state["group"] = "sensor"; return state; },
                    [writeSensor, i](const QJsonObject &state) { writeSensor(i, state); },
                    [this, i](const QJsonObject &state) {
                        return state.value("group") == "sensor" && m_sensorTypes[i]->findData(state.value("type").toString()) >= 0;
                    }});
            }
        }
        PortMapWidget::addTab(*layout, detailPane, bindings, robot.value("portMapSelection").toString());
    }
    m_validation = new QLabel;
    m_validation->setObjectName("portValidation");
    auto validationPalette = m_validation->palette();
    validationPalette.setColor(QPalette::WindowText, validationPalette.color(QPalette::Link));
    m_validation->setPalette(validationPalette);
    m_validation->setWordWrap(true);
    layout->addWidget(m_validation);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    m_apply = buttons->button(QDialogButtonBox::Ok);
    m_apply->setText(studio::Localization::text("Применить"));
    m_apply->setObjectName("applyPorts");
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        updateValidation();
        if (validationError().isEmpty())
            accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    m_initialPortNames = programPortNames();
    updateValidation();
}

void PortsDialog::updateSensorType(int i, const QString &requestedMode) {
    if (!m_sensorModes[i])
        return;
    const auto previousType = m_currentSensorTypes[i];
    const bool initial = m_sensorModes[i]->count() == 0;
    if (!initial && previousType != "none") {
        auto profile = m_sensorProfiles[i].value(previousType);
        if (editsDeviceModes()) profile["mode"] = m_sensorModes[i]->currentData().toString();
        profile["settings"] = m_sensorSettings[i];
        m_sensorProfiles[i][previousType] = profile;
        auto &base = m_sensorBases[i];
        if (base.isEmpty())
            base = {{"x", m_robot.value("bodyOffsetX").toDouble() +
                              m_robot.value("bodyLength").toDouble(160) / 2 + 70},
                    {"y", (i - (m_sensorCount - 1) / 2.0) * 45.0},
                    {"angle", 0.0}};
        base["port"] = i + 1;
        base["type"] = previousType;
        base["mode"] = profile.value("mode");
        base["settings"] = m_sensorSettings[i];
    }
    const auto type = m_sensorTypes[i]->currentData().toString();
    const auto entry = SensorCatalog::find(type, m_robot);
    const auto profile = m_sensorProfiles[i].value(type);
    if (type != previousType)
        m_sensorSettings[i] = profile.value("settings").toObject();
    const auto desired = requestedMode.isEmpty() ? profile.value("mode").toString() : requestedMode;
    const auto defaultMode = SensorCatalog::normaliseMode(type, desired, m_robot);
    QSignalBlocker block(m_sensorModes[i]);
    m_sensorModes[i]->clear();
    if (entry.modes.isEmpty())
        m_sensorModes[i]->addItem(studio::Localization::text("Не применимо"), QString());
    else {
        if (!editsDeviceModes()) {
            const auto inherited = std::find_if(entry.modes.cbegin(), entry.modes.cend(),
                [&](const SensorModeInfo &mode) { return mode.id == defaultMode; });
            m_sensorModes[i]->addItem(inherited == entry.modes.cend() ? tr("Как у робота")
                : tr("Как у робота · %1").arg(Localization::displayText(inherited->title)), QString());
        }
        for (const auto &mode : entry.modes)
            m_sensorModes[i]->addItem(Localization::displayText(mode.title), mode.id);
    }
    if (editsDeviceModes()) selectData(m_sensorModes[i], defaultMode);
    else if (initial) selectData(m_sensorModes[i], m_initialSensorModes.value(QString::number(i + 1)).toString());
    m_sensorModes[i]->setEnabled(!entry.modes.isEmpty() && type != "none");
    m_sensorModes[i]->setToolTip(Localization::displayText(entry.settingsHint));
    m_currentSensorTypes[i] = type;
}

QString PortsDialog::validationError() const {
    QStringList names;
    for (int i = 0; i < m_sensorCount; ++i) {
        if (m_motorNames[i])
            names.append(m_motorNames[i]->text());
        if (m_sensorNames[i])
            names.append(m_sensorNames[i]->text());
    }
    if (m_scope == Scope::DiagramReadOnlyRobot) {
        const auto error = SensorCatalog::aliasError(names);
        return error.isEmpty() && m_portValidator ? m_portValidator(m_robot, programPortNames()) : error;
    }
    if (m_nxt || m_spike) {
        for (int i = 0; i < m_motorCount; ++i) {
            const auto type = m_motorTypes[i]->currentData().toString();
            if (type != "none" && type != "large" && (!m_spike || type != "medium"))
                return tr("Выбери совместимый мотор %1 на порту %2.").arg(m_robot["controller"].toString(), portName(i));
        }
        for (int i = 0; i < m_sensorCount; ++i)
            if (!m_availableSensorTypes.contains(m_sensorTypes[i]->currentData().toString()))
                return tr("Датчик на %1 недоступен для %2. Выбери совместимый датчик.").arg(m_spike ? portName(i) : "S" + QString::number(i + 1), m_robot["controller"].toString());
    }
    if (m_spike) {
        const auto mechanism = m_robot["mechanism"].toObject();
        for (int i = 0; i < m_sensorCount; ++i) {
            const bool mechanismMotor = mechanism["type"].toString("fixed") != "fixed" && mechanism["port"].toString("A") == portName(i);
            if (m_sensorTypes[i]->currentData().toString() != "none" &&
                (m_motorTypes[i]->currentData().toString() != "none" || mechanismMotor))
                return tr("Общий порт %1 уже занят мотором. Выбери один тип устройства для этого порта.").arg(portName(i));
        }
    }
    const auto aliasError = SensorCatalog::aliasError(names);
    if (!aliasError.isEmpty())
        return aliasError;
    return m_portValidator ? m_portValidator(configuration(), programPortNames()) : QString();
}

void PortsDialog::updateValidation() {
    if (m_scope != Scope::DiagramReadOnlyRobot) {
        QList<QComboBox *> roles;
        for (int i = 0; i < m_motorCount; ++i) {
            if (!m_motorTypes[i] || !m_motorRoles[i] || !m_motorReverse[i]) continue;
            const bool connected = m_motorTypes[i]->currentData().toString() != "none";
            m_motorRoles[i]->setEnabled(connected);
            m_motorReverse[i]->setEnabled(connected);
            roles.append(m_motorRoles[i]);
        }
        MotorRoles::update(roles, {"left", "right"});
    }
    if (!m_validation || !m_apply)
        return;
    const auto error = validationError();
    m_validation->setText(Localization::displayText(error));
    m_validation->setVisible(!error.isEmpty());
    m_apply->setEnabled(error.isEmpty());
}

QJsonObject PortsDialog::configuration() const {
    auto result = m_robot;
    result.remove("portMapSelection");
    result["leftPort"] = QString();
    result["rightPort"] = QString();
    result["reverseLeft"] = false;
    result["reverseRight"] = false;
    auto motorTypes = m_robot.value("motorTypes").toObject();
    auto reverseByPort = m_robot.value("motorReverse").toObject();
    auto motorNames = m_robot.value("motorNames").toObject();
    QJsonArray motorDevices;
    const auto previousMotors = m_robot.value("motorDevices").toArray();
    for (int i = m_motorCount; i < 6; ++i) {
        const auto port = portName(i); motorTypes.remove(port); reverseByPort.remove(port); motorNames.remove(port);
    }
    for (int i = 0; i < m_motorCount; ++i) {
        const auto port = portName(i), type = m_motorTypes[i]->currentData().toString(),
                   role = m_motorRoles[i]->currentData().toString();
        const auto name = m_scope == Scope::Robot ? m_motorNames[i]->text().trimmed()
            : motorNames.value(port).toString(deviceForPort(previousMotors, port).value("name").toString());
        if (name.isEmpty())
            motorNames.remove(port);
        else
            motorNames[port] = name;
        const bool reverse = m_motorReverse[i]->isChecked();
        motorTypes[port] = type;
        reverseByPort[port] = reverse;
        if (type == "none")
            continue;
        if (role == "left") {
            result["leftPort"] = port;
            result["reverseLeft"] = reverse;
        } else if (role == "right") {
            result["rightPort"] = port;
            result["reverseRight"] = reverse;
        }
        auto device = deviceForPort(previousMotors, port);
        device["port"] = port;
        device["type"] = type;
        device["role"] = role;
        device["reverse"] = reverse;
        if (name.isEmpty())
            device.remove("name");
        else
            device["name"] = name;
        // Existing placement metadata is kept for project compatibility, but motors have no field icon.
        motorDevices.append(device);
    }
    if (result.value("drive").toObject().value("type").toString() == "car") {
        auto drive = result.value("drive").toObject();
        drive["tractionPort"] = result.value("leftPort");
        drive["steeringPort"] = result.value("rightPort");
        drive.remove("reverseTraction"); drive.remove("reverseSteering");
        result["drive"] = drive;
    }
    result["motorTypes"] = motorTypes;
    result["motorDevices"] = motorDevices;
    result["motorReverse"] = reverseByPort;
    result["motorNames"] = motorNames;
    auto sensorNames = m_robot.value("sensorNames").toObject();
    auto portProfiles = m_robot.value("sensorPortProfiles").toObject();
    QJsonArray sensors;
    for (int i = m_sensorCount; i < 6; ++i) { const auto port = QString::number(i + 1); sensorNames.remove(port); portProfiles.remove(port); }
    const auto previousSensors = m_robot.value("sensors").toArray();
    for (int i = 0; i < m_sensorCount; ++i) {
        const auto key = QString::number(i + 1);
        const auto name = m_scope == Scope::Robot ? m_sensorNames[i]->text().trimmed()
            : sensorNames.value(key).toString(m_sensorBases[i].value("name").toString());
        if (name.isEmpty())
            sensorNames.remove(key);
        else
            sensorNames[key] = name;
        const auto type = m_sensorTypes[i]->currentData().toString();
        if (type == "none") {
            auto cached = m_sensorBases[i];
            if (!cached.isEmpty()) {
                const auto savedType = SensorCatalog::normaliseType(cached.value("type").toString());
                const auto profile = m_sensorProfiles[i].value(savedType);
                if (!profile.isEmpty()) {
                    cached["mode"] = profile.value("mode");
                    cached["settings"] = profile.value("settings");
                }
                QJsonObject profiles;
                for (auto it = m_sensorProfiles[i].begin(); it != m_sensorProfiles[i].end(); ++it)
                    profiles[it.key()] = it.value();
                cached["profiles"] = profiles;
                if (name.isEmpty())
                    cached.remove("name");
                else
                    cached["name"] = name;
                portProfiles[key] = cached;
            }
            continue;
        }
        auto sensor = m_sensorBases[i];
        if (sensor.isEmpty())
            sensor = {{"x", m_robot.value("bodyOffsetX").toDouble() +
                                m_robot.value("bodyLength").toDouble(160) / 2 + 70},
                      {"y", (i - (m_sensorCount - 1) / 2.0) * 45.0},
                      {"angle", 0.0}};
        sensor["port"] = i + 1;
        if (m_spike) sensor["controller"] = "SPIKE";
        else if (sensor["controller"] == "SPIKE") sensor.remove("controller");
        sensor["type"] = type;
        if (name.isEmpty())
            sensor.remove("name");
        else
            sensor["name"] = name;
        const auto mode = editsDeviceModes() ? m_sensorModes[i]->currentData().toString()
            : SensorCatalog::normaliseMode(type, m_sensorProfiles[i].value(type).value("mode"), m_robot);
        if (!mode.isEmpty())
            sensor["mode"] = mode;
        auto settings = m_sensorSettings[i];
        if (type == "ir" && mode == "remoteAdvanced")
            settings["channel"] = 1;
        if (!settings.isEmpty())
            sensor["settings"] = settings;
        else if (SensorCatalog::normaliseType(
                     deviceForPort(previousSensors, i + 1).value("type").toString()) != type)
            sensor.remove("settings");
        auto profiles = m_sensorProfiles[i];
        auto currentProfile = profiles.value(type);
        currentProfile["mode"] = mode;
        currentProfile["settings"] = settings;
        profiles[type] = currentProfile;
        if (!profiles.isEmpty()) {
            QJsonObject json;
            for (auto it = profiles.begin(); it != profiles.end(); ++it)
                json[it.key()] = it.value();
            sensor["profiles"] = json;
        }
        portProfiles[key] = sensor;
        sensors.append(sensor);
    }
    result["sensorNames"] = sensorNames;
    result["sensorPortProfiles"] = portProfiles;
    result["sensors"] = sensors;
    return result;
}

QJsonObject PortsDialog::initialSensorModes() const {
    auto modes = m_initialSensorModes;
    for (int i = 0; i < m_sensorCount; ++i) {
        if (!m_sensorModes[i]->isEnabled()) continue;
        const auto key = QString::number(i + 1);
        const auto mode = m_sensorModes[i]->currentData().toString();
        if (mode.isEmpty()) modes.remove(key);
        else modes[key] = mode;
    }
    return modes;
}

QJsonObject PortsDialog::programPortNames() const {
    QJsonObject motors, sensors;
    for (int i = 0; i < m_motorCount; ++i)
        motors[portName(i)] = m_motorNames[i]->text().trimmed();
    for (int i = 0; i < m_sensorCount; ++i)
        sensors[QString::number(i + 1)] = m_sensorNames[i]->text().trimmed();
    return {{"motorNames", motors}, {"sensorNames", sensors}};
}

bool PortsDialog::programPortNamesChanged() const {
    return programPortNames() != m_initialPortNames;
}

} // namespace studio
