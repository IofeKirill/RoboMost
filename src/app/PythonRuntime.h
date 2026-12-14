#pragma once

#include "ApplicationPaths.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStandardPaths>

namespace studio::PythonRuntime {
inline QString executable(QString *error = nullptr) {
    const auto configured = QSettings().value("tools/python").toString().trimmed();
    if (!configured.isEmpty()) {
        const auto resolved = QFileInfo(configured).isAbsolute() ? configured : QStandardPaths::findExecutable(configured);
        if (QFileInfo(resolved).isFile()) return resolved;
        if (error) *error = QStringLiteral("Не найден выбранный Python: ") + configured;
        return {};
    }
#ifdef Q_OS_WIN
    const QStringList bundled{QCoreApplication::applicationDirPath() + "/python/python.exe",
                              ApplicationPaths::dataDirectory() + "/runtime/zmrobo/python/python.exe"};
    for (const auto &path : bundled)
        if (QFileInfo(path).isFile()) return path;
    const QStringList names{"python.exe", "python3.exe", "py.exe"};
#else
#ifdef Q_OS_MACOS
    const auto bundled = QDir(ApplicationPaths::dataDirectory()).filePath("python/bin/python3");
    if (QFileInfo(bundled).isExecutable()) return bundled;
#endif
    const QStringList names{"python3", "python"};
#endif
    for (const auto &name : names) {
        const auto path = QStandardPaths::findExecutable(name);
        if (!path.isEmpty()) return path;
    }
    if (error) *error = QStringLiteral("Не найден Python. Восстанови папку runtime/zmrobo/python из комплекта RoboMost или укажи Python в настройках.");
    return {};
}

inline QProcessEnvironment environment() {
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("PYTHONHOME"); env.remove("PYTHONPATH");
    env.insert("PYTHONIOENCODING", "utf-8");
    env.insert("PYTHONUNBUFFERED", "1");
    env.insert("PYTHONDONTWRITEBYTECODE", "1");
    return env;
}

}
