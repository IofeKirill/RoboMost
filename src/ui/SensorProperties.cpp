#include "../app/Localization.h"
#include "ScrollSafeSpinBox.h"
#include "SensorProperties.h"
#include "../device/SensorCatalog.h"
#include "../device/SensorGeometry.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPixmap>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>

namespace studio {
namespace {
void fitForm(QFormLayout *form) {
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    for (int row = 0; row < form->rowCount(); ++row)
        if (auto *item = form->itemAt(row, QFormLayout::LabelRole))
            if (auto *label = qobject_cast<QLabel *>(item->widget())) {
                label->setWordWrap(true);
                label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
            }
}
void fitChoices(QWidget *parent) {
    for (auto *combo : parent->findChildren<QComboBox *>()) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(0);
        combo->setMinimumWidth(0);
        combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
}
void selectData(QComboBox *combo, const QString &value) {
    const int index = combo->findData(value);
    if (index >= 0)
        combo->setCurrentIndex(index);
}

QString valuesText(const QJsonValue &value, const QJsonArray &fallback = {}) {
    const auto array = value.isArray() ? value.toArray() : fallback;
    QStringList values;
    for (const auto &v : array)
        values.append(QString::number(v.toDouble(), 'g', 12));
    return values.join(", ");
}

bool parseValues(QString text, QJsonArray *values) {
    text = text.trimmed();
    if (text.startsWith('[') && text.endsWith(']'))
        text = text.mid(1, text.size() - 2);
    const auto pieces = text.split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
    QJsonArray result;
    for (const auto &piece : pieces) {
        bool ok = false;
        const auto value = piece.toDouble(&ok);
        if (!ok || !std::isfinite(value))
            return false;
        result.append(value);
    }
    if (result.isEmpty())
        return false;
    *values = result;
    return true;
}

} // namespace

SensorPropertiesEditor::SensorPropertiesEditor(const QJsonObject &sensor, QWidget *parent, bool showEv3RgbCalibration, bool showGeometry)
    : QWidget(parent), m_sensor(sensor), m_settings(sensor.value("settings").toObject()) {
    setObjectName("sensorPropertiesEditor");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    const bool zm = sensor.value("platform").toString() == "zmrobo";
    const bool vex = sensor.value("platform") == "vex";
    const auto type = zm ? sensor.value("type").toString() : SensorCatalog::normaliseType(sensor.value("type").toString());
    const bool hideRgb = !showEv3RgbCalibration && !zm && type == "color" &&
                         sensor.value("controller").toString("EV3") == "EV3";
    auto info = SensorCatalog::find(type, sensor);
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    if (!zm && !vex && !info.physicalSupported) {
        auto *support = new QLabel(studio::Localization::text("Реальный EV3: драйвер этого датчика пока не реализован."));
        support->setObjectName("sensorPhysicalSupport");
        support->setWordWrap(true);
        m_layout->addWidget(support);
    }
    auto *general = new QFormLayout;
    m_mode = new QComboBox;
    m_mode->setObjectName("sensorInitialMode");
    for (const auto &mode : info.modes)
        m_mode->addItem(Localization::displayText(mode.title), mode.id);
    if (info.modes.isEmpty())
        m_mode->addItem(studio::Localization::text("Не применимо"), QString());
    m_mode->setEnabled(!info.modes.isEmpty());
    selectData(m_mode, SensorCatalog::normaliseMode(type, sensor.value("mode"), sensor));
    if (!zm && !(vex && type == "color"))
        general->addRow(studio::Localization::text("Начальный режим"), m_mode);
    else { m_mode->setParent(this); m_mode->hide(); }
    if (showGeometry && (type == "color" || type == "nxt_color" || type == "nxt_light" || (zm && (type == "light" || type == "line")))) {
        auto *direction = new QComboBox;
        direction->setObjectName("sensorDirection");
        direction->addItem(studio::Localization::text("Вниз"), "down");
        direction->addItem(studio::Localization::text("Вперёд"), "forward");
        selectData(direction, sensor.value("direction").toString("down"));
        if (type != "line")
            general->addRow(studio::Localization::text("Направление"), direction);
        else { direction->setParent(this); direction->hide(); }
        auto *height = new SensorHeightSpinBox;
        height->setObjectName("sensorHeightModules");
        height->setRange(1, 5);
        const double module = zm ? 10 : SensorGeometry::moduleMm;
        const int legacyModules = qBound(
            1, qRound(sensor.value("height").toDouble(module) / module),
            5);
        height->setValue(qBound(1, sensor.value("heightModules").toInt(legacyModules), 5));
        height->setSuffix(Localization::text(" мод."));
        auto *heightRow = new QWidget;
        auto *heightLayout = new QHBoxLayout(heightRow);
        heightLayout->setContentsMargins(0, 0, 0, 0);
        heightLayout->addWidget(height);
        auto *millimetres = new QLabel;
        millimetres->setObjectName("sensorHeightMillimetres");
        heightLayout->addWidget(millimetres);
        auto updateHeight = [height, millimetres, module] {
            millimetres->setText(studio::Localization::text("%1 мм").arg(height->value() * module));
        };
        connect(height, qOverload<int>(&QSpinBox::valueChanged), this, updateHeight);
        updateHeight();
        general->insertRow(0, tr("Высота над полем"), heightRow);
        m_geometryReaders.append([direction, height](QJsonObject &out) {
            out["direction"] = direction->currentData().toString();
            out["heightModules"] = height->value();
        });
        connect(direction, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { emit changed(); });
        connect(height, qOverload<int>(&QSpinBox::valueChanged), this, [this] { emit changed(); });
    }
    m_layout->addLayout(general);
    fitForm(general);
    if (!hideRgb) {
        if (!info.settingsHint.isEmpty() && !(zm && type == "light")) {
            auto *hint = new QLabel(Localization::displayText(info.settingsHint));
            hint->setWordWrap(true);
            m_layout->addWidget(hint);
        }
        rebuildSettings();
    }
    fitChoices(this);
    connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { emit changed(); });
}

void SensorPropertiesEditor::rebuildSettings() {
    const bool vex = m_sensor.value("platform") == "vex";
    const bool zm = m_sensor.value("platform").toString() == "zmrobo";
    const auto type = zm ? m_sensor.value("type").toString() : SensorCatalog::normaliseType(m_sensor.value("type").toString());
    auto *content = m_settingsWidget = new QWidget;
    auto *form = new QFormLayout(content);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_layout->addWidget(content);
    auto numeric = [&](const QString &title, const QString &key, double fallback, double low, double high,
                       int decimals = 1) {
        auto *value = new ScrollSafeSpinBox<QDoubleSpinBox>;
        value->setObjectName(key);
        value->setRange(low, high);
        value->setDecimals(decimals);
        value->setValue(m_settings.value(key).toDouble(fallback));
        form->addRow(Localization::displayText(title), value);
        m_readers.append([value, key](QJsonObject &out) {
            out[key] = value->value();
            return QString();
        });
        return value;
    };
    auto boolean = [&](const QString &title, const QString &key, bool fallback) {
        auto *value = new QCheckBox;
        value->setObjectName(key);
        value->setChecked(m_settings.value(key).toBool(fallback));
        form->addRow(Localization::displayText(title), value);
        m_readers.append([value, key](QJsonObject &out) {
            out[key] = value->isChecked();
            return QString();
        });
        return value;
    };
    auto array = [&](const QString &title, const QString &key, const QJsonArray &fallback, int required = 0,
                     bool bytes = false) {
        auto *value = new QLineEdit(valuesText(m_settings.value(key), fallback));
        value->setObjectName(key);
        form->addRow(Localization::displayText(title), value);
        m_readers.append([value, key, required, bytes](QJsonObject &out) {
            QJsonArray values;
            if (!parseValues(value->text(), &values))
                return tr("В поле «%1» нужны числа через запятую.").arg(key);
            if (required > 0 && values.size() != required)
                return tr("В поле «%1» нужно %2 значений.").arg(key).arg(required);
            if (values.size() > 32)
                return QString("Не больше 32 значений в ответе.");
            if (bytes)
                for (const auto &v : values)
                    if (v.toDouble() < 0 || v.toDouble() > 255 || v.toInt() != v.toDouble())
                        return QString("Байты ответа должны быть целыми числами 0–255.");
            out[key] = values;
            return QString();
        });
        return value;
    };
    if (zm) {
        auto note = [&](const QString &text) {
            auto *label = new QLabel(Localization::displayText(text));
            label->setWordWrap(true);
            form->addRow(label);
        };
        const QStringList lamps{tr("Выкл."), tr("Красный"), tr("Зелёный"), tr("Синий"),
                                tr("Жёлтый"), tr("Фиолетовый"), tr("Голубой"), tr("Белый")};
        auto colorButton = [&](const QString &label, const QString &key, int initial) {
            auto *button = new QPushButton;
            button->setObjectName(key); button->setProperty("rgb", initial);
            auto refresh = [button] {
                const auto color = QColor::fromRgb(button->property("rgb").toInt());
                button->setText(color.name().toUpper());
                QPixmap swatch(16, 16); swatch.fill(color); button->setIcon(QIcon(swatch));
            };
            refresh(); form->addRow(label, button);
            connect(button, &QPushButton::clicked, this, [this, button, refresh] {
                const auto color = QColorDialog::getColor(QColor::fromRgb(button->property("rgb").toInt()), this, tr("Цвет светодиода"));
                if (color.isValid()) {
                    button->setProperty("rgb", int(color.rgb() & 0xffffff)); refresh();
                    if (button->objectName().startsWith("eyeColor"))
                        if (auto *mode = findChild<QComboBox *>("eyeMode")) mode->setCurrentIndex(0);
                    emit changed();
                }
            });
            return button;
        };
        if (type == "line") {
            note("Элементы 1–7 слева направо. 3–5: 3 см; 2–6: 5 см; 1–7: 10 см.");
            const auto colors = m_settings.value("lineColors").toArray();
            QList<QComboBox *> controls;
            for (int i = 0; i < 7; ++i) {
                auto *combo = new QComboBox; combo->addItems(lamps);
                combo->setObjectName(QString("lineColor%1").arg(i + 1));
                combo->setCurrentIndex(qBound(0, i < colors.size() ? colors[i].toInt(7) : 7, 7));
                form->addRow(studio::Localization::text("Цвет %1").arg(i + 1), combo); controls << combo;
            }
            m_readers.append([controls](QJsonObject &out) { QJsonArray colors;
                for (auto *control : controls) colors.append(control->currentIndex());
                out["lineColors"] = colors; return QString(); });
            numeric("Порог чёрного, 0–100", "lineThreshold", 50, 0, 100, 0);
        } else if (type == "eye") {
            note("Светодиоды 1–8: от верхнего по часовой стрелке.");
            const auto colors = m_settings.value("eyeColors").toArray();
            QList<QPushButton *> controls;
            for (int i = 0; i < 8; ++i)
                controls << colorButton(tr("Светодиод %1").arg(i + 1), QString("eyeColor%1").arg(i + 1), i < colors.size() ? colors[i].toInt() : 0);
            m_readers.append([controls](QJsonObject &out) { QJsonArray colors;
                for (auto *control : controls) colors.append(control->property("rgb").toInt());
                out["eyeColors"] = colors; return QString(); });
            auto *mode = new QComboBox; mode->setObjectName("eyeMode");
            mode->addItems({tr("Ручные цвета"), tr("Постоянный свет"), tr("Мигание"), tr("Пульс"), tr("По часовой стрелке"),
                            tr("Против часовой стрелки"), tr("Два огня"), tr("Чётные / нечётные"), tr("Заполнение"), tr("Искры")});
            mode->setCurrentIndex(qBound(0, m_settings.value("eyeMode").toInt(), 9)); form->addRow(studio::Localization::text("Режим"), mode);
            auto *base = colorButton(tr("Цвет эффекта"), "eyeEffectColor", m_settings.value("eyeColor").toInt(0xff0000));
            m_readers.append([mode, base](QJsonObject &out) { out["eyeMode"] = mode->currentIndex(); out["eyeColor"] = base->property("rgb").toInt(); return QString(); });
        } else if (type == "color") {
            numeric("Калибровка: чёрный", "blackLevel", 100, 0, 65535, 0);
            numeric("Калибровка: белый", "whiteLevel", 1000, 1, 65535, 0);
            m_readers.append([](QJsonObject &out) { return out.value("whiteLevel").toDouble() > out.value("blackLevel").toDouble()
                ? QString() : QString("Калибровка белого должна быть больше чёрного."); });
        } else if (type == "led") {
            auto *color = new QComboBox; color->setObjectName("initialColor"); color->addItems(lamps);
            color->setCurrentIndex(qBound(0, m_settings.value("initialColor").toInt(), 7)); form->addRow(studio::Localization::text("Цвет при запуске"), color);
            m_readers.append([color](QJsonObject &out) { out["initialColor"] = color->currentIndex(); return QString(); });
        } else if (type == "gyro") {
            boolean("Обнулить при запуске", "zeroAtStart", true);
            numeric("Начальное смещение, °", "offset", 0, -36000, 36000);
        } else if (type == "sound") {
            numeric("Модель: уровень звука", "simulationValue", 0, 0, 100);
        } else if (type == "nfc") {
            numeric("Модель: номер метки", "simulationValue", 0, 0, 3, 0);
        } else if (type == "rf" || type == "iot") {
            numeric("Модель: данные", "simulationValue", 0, -1e9, 1e9, 6);
        } else if (type == "ai_camera") {
            note("Ответ ИИ-камеры для выбранного режима задаётся как JSON.");
            const auto initial = m_settings.value("simulationValue");
            const auto encoded = QJsonDocument(QJsonArray{initial.isUndefined() ? QJsonValue(0) : initial}).toJson(QJsonDocument::Compact);
            auto *answer = new QLineEdit(QString::fromUtf8(encoded.mid(1, encoded.size() - 2))); answer->setObjectName("simulationValue"); form->addRow(studio::Localization::text("Ответ модели"), answer);
            m_readers.append([answer](QJsonObject &out) { QJsonParseError error;
                const auto data = QJsonDocument::fromJson(("[" + answer->text() + "]").toUtf8(), &error);
                if (error.error != QJsonParseError::NoError || data.array().size() != 1) return QString("В ответе камеры нужен корректный JSON.");
                out["simulationValue"] = data.array().first(); return QString(); });
        } else if (type == "touch") note("Кнопка нажимается при контакте с препятствием или другим роботом.");
        else if (type == "sonar" || type == "laser" || type == "ir") note("Расстояние определяется положением датчика и препятствий.");
    } else if (vex) {
        if (type == "ultrasonic")
            numeric("Максимальная дальность, мм", "maxDistanceMm", 2000, 1, 2000, 0);
    } else if (type == "color" || type == "nxt_color") {
        array("Чёрный RGB", "black", QJsonArray{0, 0, 0}, 3);
        array("Белый RGB", "white", QJsonArray{1020, 1020, 1020}, 3);
        m_readers.append([](QJsonObject &out) {
            const auto black = out.value("black").toArray(), white = out.value("white").toArray();
            for (int n = 0; n < 3; ++n)
                if (black[n].toDouble() >= white[n].toDouble())
                    return QString("Каждый канал белого должен быть больше соответствующего канала чёрного.");
            return QString();
        });
    } else if (type == "ultrasonic" || type == "nxt_ultrasonic") {
        const bool spike=m_sensor.value("controller").toString()=="SPIKE";
        if(spike)numeric("Максимальная дальность, мм", "maxDistanceMm", 2000, 1, 2000, 0);
        else numeric("Максимальная дальность, см", "maxDistance", 255, 1, 255);
        if (type == "ultrasonic"&&!spike)
            boolean("Другой ультразвук слышен в модели", "simulationListen", false);
    } else if (type == "gyro") {
        boolean("Обнулить при запуске", "zeroAtStart", true);
        numeric("Смещение угла, °", "offset", 0, -36000, 36000);
    } else if (type == "touch") {
        if(m_sensor.value("controller").toString()!="SPIKE") {
            numeric("Подавление дребезга, мс", "debounceMs", 20, 0, 1000, 0);
            boolean("Сбросить счётчик при запуске", "resetBumpsAtStart", true);
        }
        if (m_sensor.value("controller").toString() == "SPIKE") {
            auto *manual = boolean("Задать усилие вручную в модели", "manualSimulationForce",
                                   m_settings.contains("simulationForce"));
            auto *force = numeric("Модель: усилие, 0–100", "simulationForce", 0, 0, 100, 0);
            force->setEnabled(manual->isChecked());
            connect(manual, &QCheckBox::toggled, force, &QWidget::setEnabled);
            m_readers.append([manual](QJsonObject &out) {
                if (!manual->isChecked()) out.remove("simulationForce");
                out.remove("manualSimulationForce");
                return QString();
            });
        }
    } else if (type == "ir") {
        auto *channel = numeric("Канал маяка / пульта", "channel", 1, 1, 4, 0);
        auto *note = new QLabel(studio::Localization::text("Расширенный режим пульта EV3 использует только канал 1."));
        note->setWordWrap(true);
        form->addRow(note);
        auto applyChannelMode = [this, channel, note] {
            const bool advanced = m_mode->currentData().toString() == "remoteAdvanced";
            if (advanced)
                channel->setValue(1);
            channel->setEnabled(!advanced);
            note->setVisible(advanced);
        };
        connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this, applyChannelMode);
        applyChannelMode();
        numeric("Модель: направление маяка", "simulationHeading", 0, -25, 25, 0);
        numeric("Модель: расстояние (128 — нет маяка)", "simulationDistance", 128, 0, 128, 0);
        numeric("Модель: код кнопок пульта", "simulationRemote", 0, 0, 11, 0);
        array("Модель: расширенный ответ", "simulationRemoteAdvanced", QJsonArray{0, 0, 0, 0});
    } else if (type == "irseeker") {
        numeric("Модель: направление (0 — сигнал не найден)", "simulationDirection", 0, 0, 9, 0);
        array("Модель: сила пяти приёмников", "simulationStrengths", QJsonArray{0, 0, 0, 0, 0}, 5);
        m_readers.append([](QJsonObject &out) {
            for (const auto &value : out.value("simulationStrengths").toArray())
                if (value.toDouble() < 0 || value.toDouble() > 255)
                    return QString("Сила сигнала должна быть в диапазоне 0–255.");
            return QString();
        });
    } else if (type == "compass") {
        auto *manual = boolean("Задать показание вручную в модели", "manualSimulationHeading",
                               m_settings.contains("simulationHeading"));
        auto *heading = numeric("Модель: направление, °", "simulationHeading", 0, 0, 359.9);
        heading->setEnabled(manual->isChecked());
        connect(manual, &QCheckBox::toggled, heading, &QWidget::setEnabled);
        m_readers.append([manual](QJsonObject &out) {
            if (!manual->isChecked())
                out.remove("simulationHeading");
            out.remove("manualSimulationHeading");
            return QString();
        });
    } else if (type == "energy") {
        array("Модель: семь показаний", "simulationValues", QJsonArray{0, 0, 0, 0, 0, 0, 0}, 7);
    } else if (type == "nxt_servo") {
        numeric("Адрес I²C (7 бит)", "i2cAddress7bit", 88, 1, 127, 0);
        array("Начальные позиции 8 каналов, мкс", "simulationValues", QJsonArray{1500,1500,1500,1500,1500,1500,1500,1500},8);
    } else if (type == "i2c" || type == "nxt_i2c") {
        numeric("Адрес I²C (7 бит, десятичный)", "i2cAddress7bit", m_settings.value("i2cAddress").toInt(1), 0,
                127, 0);
        numeric("Регистр (десятичный)", "i2cRegister", 0, 0, 255, 0);
        numeric("Число байтов ответа", "i2cReadLength", 1, 1, 32, 0);
        auto *format = new QComboBox;
        format->setObjectName("i2cFormat");
        for (const auto &p : QList<QPair<QString, QString>>{{"Байты", "bytes"},
                                                            {"Беззнаковое 8 бит", "u8"},
                                                            {"Знаковое 8 бит", "i8"},
                                                            {"Беззнаковое 16 бит LE", "u16le"},
                                                            {"Беззнаковое 16 бит BE", "u16be"},
                                                            {"Знаковое 16 бит LE", "i16le"},
                                                            {"Знаковое 16 бит BE", "i16be"},
                                                            {"Беззнаковое 32 бит LE", "u32le"},
                                                            {"Беззнаковое 32 бит BE", "u32be"},
                                                            {"Знаковое 32 бит LE", "i32le"},
                                                            {"Знаковое 32 бит BE", "i32be"},
                                                            {"Число float32 LE", "f32le"},
                                                            {"Число float32 BE", "f32be"}})
            format->addItem(Localization::displayText(p.first), p.second);
        auto initialFormat = m_settings.value("i2cFormat").toString("bytes");
        if (initialFormat == "s8")
            initialFormat = "i8";
        if (initialFormat == "s16le")
            initialFormat = "i16le";
        if (initialFormat == "s16be")
            initialFormat = "i16be";
        selectData(format, initialFormat);
        form->addRow(studio::Localization::text("Формат числа"), format);
        m_readers.append([format](QJsonObject &out) {
            out["i2cFormat"] = format->currentData().toString();
            if (out.value("i2cFormat").toString().contains("16") && out.value("i2cReadLength").toInt() < 2)
                return QString("Для 16-битного числа нужны как минимум два байта ответа.");
            if (out.value("i2cFormat").toString().contains("32") && out.value("i2cReadLength").toInt() < 4)
                return QString("Для 32-битного числа нужны как минимум четыре байта ответа.");
            return QString();
        });
        auto *write = new QLineEdit(m_settings.value("i2cWrite").toString());
        write->setObjectName("i2cWrite");
        write->setPlaceholderText(studio::Localization::text("Например: 01 A0; пусто — только регистр"));
        form->addRow(studio::Localization::text("Команда перед чтением (HEX)"), write);
        m_readers.append([write](QJsonObject &out) {
            auto text = write->text().trimmed();
            text.remove(QRegularExpression("\\s+"));
            if (text.size() % 2 || !QRegularExpression("^[0-9A-Fa-f]*$").match(text).hasMatch())
                return QString("Команда HEX должна содержать полные пары шестнадцатеричных цифр.");
            if (text.size() > 64)
                return QString("Команда I²C не должна превышать 32 байта.");
            out["i2cWrite"] = text.toUpper();
            return QString();
        });
        array("Модель: байты ответа", "simulationValues", QJsonArray{0}, 0, true);
    } else if (type == "nxt_light") {
        numeric("Уровень чёрного", "blackLevel", 0, 0, 1023, 0);
        numeric("Уровень белого", "whiteLevel", 1023, 0, 1023, 0);
        m_readers.append([](QJsonObject &out) {
            return out.value("blackLevel").toDouble() < out.value("whiteLevel").toDouble()
                       ? QString()
                       : QString("Уровень белого должен быть больше уровня чёрного.");
        });
    } else if (type == "nxt_sound") {
        numeric("Модель: уровень звука, %", "simulationValue", 0, 0, 100);
    } else {
        array("Модель: показания", "simulationValues", QJsonArray{0});
    }

    fitForm(form);
    fitChoices(content);
    for (auto *spin : content->findChildren<QDoubleSpinBox *>())
        connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this] { emit changed(); });
    for (auto *line : content->findChildren<QLineEdit *>())
        connect(line, &QLineEdit::textChanged, this, [this] { emit changed(); });
    for (auto *check : content->findChildren<QCheckBox *>())
        connect(check, &QCheckBox::toggled, this, [this] { emit changed(); });
    for (auto *combo : content->findChildren<QComboBox *>())
        connect(combo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { emit changed(); });
}

void SensorPropertiesEditor::updatePlacement(const QJsonObject &sensor) {
    for (const auto *key : {"x", "y", "angle"}) {
        if (sensor.contains(key)) m_sensor[key] = sensor.value(key);
        else m_sensor.remove(key);
    }
}

bool SensorPropertiesEditor::configuration(QJsonObject *sensor, QString *error) const {
    auto settings = m_settings;
    for (const auto &read : m_readers) {
        const auto message = read(settings);
        if (!message.isEmpty()) {
            if (error)
                *error = message;
            return false;
        }
    }
    auto result = m_sensor;
    const bool zm = result.value("platform").toString() == "zmrobo";
    const auto type = zm ? result.value("type").toString() : SensorCatalog::normaliseType(result.value("type").toString());
    result["type"] = type;
    if (!zm && !SensorCatalog::find(type, result).modes.isEmpty())
        result["mode"] = m_mode->currentData().toString();
    if (!zm && type == "ir" && m_mode->currentData().toString() == "remoteAdvanced")
        settings["channel"] = 1;
    result["settings"] = settings;
    for (const auto &read : m_geometryReaders)
        read(result);
    auto profiles = result.value("profiles").toObject();
    auto profile = profiles.value(type).toObject();
    profile["mode"] = result.value("mode");
    profile["settings"] = settings;
    profiles[type] = profile;
    result["profiles"] = profiles;
    if (sensor)
        *sensor = result;
    if (error)
        error->clear();
    return true;
}

SensorPropertiesDialog::SensorPropertiesDialog(const QJsonObject &sensor, QWidget *parent)
    : QDialog(parent), m_result(sensor) {
    setObjectName("sensorPropertiesDialog");
    auto info = SensorCatalog::find(sensor.value("type").toString(), sensor);
    const auto port = sensor.value("platform") == "vex" ? QString::number(sensor.value("port").toInt())
                      : sensor.value("controller").toString() == "SPIKE"
                          ? QString(QChar('A' + sensor.value("port").toInt(1) - 1))
                          : QString("S%1").arg(sensor.value("port").toInt());
    setWindowTitle(QString("%1 · %2").arg(port, Localization::displayText(info.title)));
    resize(480, 380);
    auto *layout = new QVBoxLayout(this);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    m_editor = new SensorPropertiesEditor(sensor);
    auto *content = new QWidget;
    auto *contentLayout = new QVBoxLayout(content);
    contentLayout->addWidget(m_editor);
    contentLayout->addStretch();
    scroll->setWidget(content);
    layout->addWidget(scroll, 1);
    auto *error = new QLabel;
    error->setObjectName("sensorPropertiesError");
    error->setWordWrap(true);
    error->hide();
    layout->addWidget(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Применить"));
    buttons->button(QDialogButtonBox::Ok)->setObjectName("applySensorProperties");
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, this, [this, error] {
        QString message;
        if (!m_editor->configuration(&m_result, &message)) {
            error->setText(Localization::displayText(message));
            error->show();
            return;
        }
        accept();
    });
}

QJsonObject SensorPropertiesDialog::sensor() const {
    return m_result;
}

} // namespace studio
