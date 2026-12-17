#pragma once

#include "ApplicationPaths.h"
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QStandardItemModel>

namespace studio::InstalledComponents {

enum class Component : unsigned {
    Lego = 1, Zmrobo = 2, Arduino = 4, Simulation3D = 8,
    Ev3 = 16, Nxt = 32, Spike = 64, E6 = 128, M6 = 256, E7 = 512,
    Uno = 1024, Aquarobots = 2048, Nano = 4096, Mega = 8192, VexIQ = 16384, RoboForma = 32768
};

inline Component forController(const QString &controller) {
    if (controller == "NXT") return Component::Nxt;
    if (controller == "SPIKE") return Component::Spike;
    if (controller == "E6") return Component::E6;
    if (controller == "M6") return Component::M6;
    if (controller == "E7") return Component::E7;
    if (controller == "UNO") return Component::Uno;
    if (controller == "IQ1" || controller == "IQ2") return Component::VexIQ;
    return Component::Ev3;
}

inline Component forArduinoBoard(const QString &board) {
    if (board == "nano" || board == "nano-old") return Component::Nano;
    if (board == "mega") return Component::Mega;
    return Component::Uno;
}

inline Component for3DSection(bool water) {
    return water ? Component::Aquarobots : Component::Simulation3D;
}

inline Component legacyComponent(Component component) {
    switch (component) {
    case Component::Ev3: case Component::Nxt: case Component::Spike: return Component::Lego;
    case Component::E6: case Component::M6: case Component::E7: return Component::Zmrobo;
    case Component::Uno: case Component::Nano: case Component::Mega: return Component::Arduino;
    case Component::Aquarobots: return Component::Simulation3D;
    default: return component;
    }
}

inline constexpr unsigned bit(Component component) {
    return static_cast<unsigned>(component);
}

inline const char *requiredFile(Component component) {
    switch (component) {
    case Component::Lego:
#ifdef Q_OS_WIN
        return "toolchains/manifest.json";
#else
        return "runtime/brick/CMakeLists.txt";
#endif
    case Component::Ev3: return "runtime/brick/CMakeLists.txt";
    case Component::Nxt: return "runtime/nxt/nxc_runtime.h";
    case Component::Spike: return "runtime/spike/ble_bridge.py";
    case Component::Zmrobo: case Component::E6: case Component::M6: case Component::E7:
        return "runtime/zmrobo/transport/usb_bridge.py";
    case Component::Arduino: case Component::Uno: case Component::Nano: case Component::Mega:
        return "arduino-sdk/ROBOMOST_BUNDLED_SDK.json";
    case Component::Simulation3D: case Component::Aquarobots:
        return "resources/simulator3d/index.html";
    case Component::RoboForma: return "resources/roboforma/index.html";
    case Component::VexIQ: return "resources/blocks/vex-catalog.js";
    }
    return "";
}

inline bool available(Component component, const QDir &root = QDir(ApplicationPaths::dataDirectory())) {
    if (component == Component::RoboForma) {
        const QSettings marker(ApplicationPaths::installMarker(root), QSettings::IniFormat);
        const auto selected = marker.value("Components/Selected").toUInt();
        // The Windows 1.0.x updater can only deliver files using the old component map.
        // An explicit choice in a 1.1+ installer always takes precedence.
        const bool legacy3D = !marker.contains("Components/FormaOption") &&
            (selected & (bit(Component::Simulation3D) | bit(Component::Aquarobots))) &&
            QFileInfo(root.filePath("distribution-manifest.json")).isFile();
        if (marker.value("Components/Schema").toInt() == 2 && !(selected & bit(component)) && !legacy3D &&
            !QFileInfo(root.filePath("resources/roboforma/local-110.test")).isFile()) return false;
        return QFileInfo(root.filePath("resources/roboforma/index.html")).isFile() && QFileInfo(root.filePath("resources/roboforma/forma-host.js")).isFile();
    }
    if (component == Component::VexIQ) return QFileInfo(root.filePath(QString::fromLatin1(requiredFile(component)))).isFile();
    const QSettings install(ApplicationPaths::installMarker(root), QSettings::IniFormat);
    const bool granular = install.value("Components/Schema").toInt() == 2;
    bool valid = false;
    const auto selection = install.value("Components/Selected").toUInt(&valid);
    const auto usable = [&](Component feature) {
        return (selection & bit(feature)) && QFileInfo(root.filePath(QString::fromLatin1(requiredFile(feature)))).isFile();
    };
    if (!granular) {
        if (!valid || selection > 15) return true; // Portable, developer and earlier full installations.
        return usable(legacyComponent(component));
    }
    constexpr unsigned allLeaves = bit(Component::Simulation3D) | bit(Component::Ev3) | bit(Component::Nxt) |
        bit(Component::Spike) | bit(Component::E6) | bit(Component::M6) | bit(Component::E7) |
        bit(Component::Uno) | bit(Component::Aquarobots) | bit(Component::Nano) | bit(Component::Mega) |
        bit(Component::VexIQ) | bit(Component::RoboForma);
    if (!valid || (selection & ~allLeaves)) return false;
    switch (component) {
    case Component::Lego: return usable(Component::Ev3) || usable(Component::Nxt) || usable(Component::Spike);
    case Component::Zmrobo: return usable(Component::E6) || usable(Component::M6) || usable(Component::E7);
    case Component::Arduino: return usable(Component::Uno) || usable(Component::Nano) || usable(Component::Mega);
    default: return usable(component);
    }
}

inline bool supportedWaterController(const QString &controller) {
    return controller == "EV3" || controller == "E6" || controller == "UNO";
}

inline bool availableIn3D(const QString &controller, bool water) {
    return water ? supportedWaterController(controller) && available(Component::Aquarobots)
                 : available(Component::Simulation3D) && available(forController(controller));
}

inline QString unavailableReason(Component component) {
    const char *name = nullptr;
    switch (component) {
    case Component::Lego: name = "LEGO Mindstorms"; break;
    case Component::RoboForma: name = "Конструктор роботов"; break;
    case Component::VexIQ: name = "VEX IQ"; break;
    case Component::Zmrobo: name = "ZMROBO"; break;
    case Component::Arduino: name = "Arduino — схемы"; break;
    case Component::Simulation3D: name = "3D-модель"; break;
    case Component::Aquarobots: name = "Аквароботы"; break;
    case Component::Ev3: name = "LEGO EV3"; break;
    case Component::Nxt: name = "LEGO NXT"; break;
    case Component::Spike: name = "LEGO SPIKE"; break;
    case Component::E6: name = "ZMROBO E6"; break;
    case Component::M6: name = "ZMROBO M6"; break;
    case Component::E7: name = "ZMROBO E7"; break;
    case Component::Uno: name = "Arduino Uno"; break;
    case Component::Nano: name = "Arduino Nano"; break;
    case Component::Mega: name = "Arduino Mega"; break;
    }
    return QCoreApplication::translate("InstalledComponents", "Установи компонент «%1» через установщик RoboMost.")
        .arg(QString::fromUtf8(name));
}

inline bool configureItem(QComboBox &combo, int row, Component component, bool availableInMode = false) {
    const bool installed = availableInMode || available(component);
    auto *model = qobject_cast<QStandardItemModel *>(combo.model());
    if (auto *item = model ? model->item(row) : nullptr) {
        item->setEnabled(installed);
        item->setToolTip(installed ? QString{} : unavailableReason(component));
    }
    return installed;
}

} // namespace studio::InstalledComponents
