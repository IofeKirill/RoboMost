#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QStandardPaths>

namespace studio::ApplicationPaths {

inline QString dataDirectory() {
    const auto executableDirectory = QCoreApplication::applicationDirPath();
#ifdef Q_OS_MACOS
    const QDir directory(executableDirectory);
    const auto bundleResources = QDir::cleanPath(directory.filePath("../Resources"));
    if (directory.dirName() == "MacOS" && QFileInfo(directory.filePath("../Info.plist")).isFile()
        && QFileInfo(bundleResources).isDir())
        return bundleResources;
#endif
    return executableDirectory;
}

inline QString nodeExecutable(const QDir &runtime) {
#ifdef Q_OS_WIN
    return runtime.filePath("node/node.exe");
#else
    Q_UNUSED(runtime)
#ifdef Q_OS_MACOS
    const auto bundled = QDir(QCoreApplication::applicationDirPath()).filePath("../Helpers/node");
    if (QFileInfo(bundled).isExecutable()) return bundled;
#endif
    return QStandardPaths::findExecutable("node");
#endif
}

inline void useBundledAvrHelper(QProcessEnvironment &environment) {
#ifdef Q_OS_MACOS
    const auto helper = QDir(QCoreApplication::applicationDirPath()).filePath("robomost-avr-helper");
    if (!environment.contains("ROBOMOST_AVR_HELPER") && QFileInfo(helper).isExecutable())
        environment.insert("ROBOMOST_AVR_HELPER", helper);
#else
    Q_UNUSED(environment)
#endif
}

}
