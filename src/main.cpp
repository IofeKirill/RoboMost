#include "app/MainWindow.h"
#include "app/BuildManager.h"
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QTextStream>
#include "app/ProfileMigration.h"
#include "app/InstallationCleanup.h"
#include "app/Localization.h"
#include "app/OwnershipNotice.h"
#include "app/RussianTranslation.h"
#include "ui/ScrollSafeSpinBox.h"
#include "DesktopBuildSettings.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QTimer>
#include <QIcon>
#include <algorithm>

namespace {

void applyInstallerLanguage() {
    const QDir root(studio::ApplicationPaths::dataDirectory());
    const QFileInfo marker(studio::ApplicationPaths::installMarker(root));
    if (!marker.isFile()) return;

    const QSettings installer(marker.absoluteFilePath(), QSettings::IniFormat);
    const auto language = installer.value(QStringLiteral("Localization/Language")).toString();
    if (language.isEmpty()) return;

    auto installationId = installer.value(QStringLiteral("Localization/InstallationId")).toString();
    if (installationId.isEmpty()) {
        // Earlier installers record only the language. They rewrite the marker at the end of setup.
        installationId = QStringLiteral("legacy-%1-%2")
            .arg(marker.lastModified().toMSecsSinceEpoch()).arg(language);
    }

    QSettings settings;
    const auto appliedKey = QStringLiteral("ui/installerLanguageApplied/") +
        QString::fromLatin1(installationId.toUtf8().toHex());
    if (settings.value(appliedKey).toBool()) return;

    const auto languages = studio::Localization::availableLanguages();
    if (std::none_of(languages.cbegin(), languages.cend(), [&language](const auto &choice) {
            return choice.first == language;
        })) return;

    settings.setValue(QStringLiteral("ui/language"), language);
    settings.setValue(appliedKey, true);
    settings.sync();
}

}

int main(int argc, char **argv) {
#ifndef Q_OS_WIN
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
#endif
#ifdef ROBOMOST_WEBENGINE
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#endif
    QApplication app(argc, argv);
    studio::SettingsWheelFilter settingsWheel;
    app.installEventFilter(&settingsWheel);
    QCoreApplication::setOrganizationName("RoboStudio");
    QCoreApplication::setApplicationName("RoboMost");
    QApplication::setApplicationDisplayName("RoboMost");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(DesktopVersion));
    const auto args = QCoreApplication::arguments();
    // The local updater probes Qt startup before committing the installation.
    // QCommandLineParser's --version opens a message box on Windows GUI builds.
    if (args.size() == 2 && args.at(1) == QStringLiteral("--check-installation"))
        return QApplication::platformName().isEmpty() ? 1 : 0;
    if (args.contains("--prepare-desktop")) {
        // Populate compiler lookups and shared runtime objects in the current
        // profile, without opening a project or executing a student's program.
        QTemporaryDir directory;
        if (!directory.isValid()) return 2;
        const bool vex = QFileInfo::exists(studio::BuildManager::runtimeDirectory() + "/vex/host/vex.h");
        const auto example = vex ? QByteArray("#include \"vex/host/vex.h\"\nint main() { vex::motor m(vex::PORT1, false); return 0; }\n")
                                 : QByteArray("#include \"ev3.h\"\nint main() { return 0; }\n");
        QFile source(directory.filePath("prepare.cpp"));
        if (!source.open(QIODevice::WriteOnly) || source.write(example) != example.size()) return 2;
        source.close();
        studio::BuildManager builder;
        QElapsedTimer clock;
        QObject::connect(&builder, &studio::BuildManager::output, [](const QString &msg){ QTextStream(stderr) << msg; });
        QObject::connect(&builder, &studio::BuildManager::finished, &app,
            [&](bool ok, const QString &, studio::BuildManager::Target) {
                QTextStream(stderr) << "Desktop " << clock.elapsed() << " ms\n";
                app.exit(ok ? 0 : 1);
            });
        QTimer::singleShot(0, &builder, [&] {
            clock.start();
            builder.build(source.fileName(), directory.filePath("out"), studio::BuildManager::Desktop);
        });
        QTimer::singleShot(120000, &app, [&]{ builder.cancel(); app.exit(3); });
        return app.exec();
    }
    if (!args.contains("--version") && !args.contains("-v") && !args.contains("--help") && !args.contains("--screenshot")) {
        const auto issues = studio::ProfileMigration::run();
        if (args.contains("--migrate-profile")) return issues.isEmpty() ? 0 : 2;
        if (!issues.isEmpty()) qWarning() << "Profile migration:" << issues;
    }
    applyInstallerLanguage();
    if (studio::Localization::language() != QStringLiteral("en")) studio::RussianTranslation::install();
    studio::Localization::install(app);
    QApplication::setWindowIcon(QIcon(":/icons/robomost.ico"));
    QCommandLineParser p;
    p.setApplicationDescription(studio::Localization::text("RoboMost — программирование роботов"));
    p.addHelpOption();
    p.addVersionOption();
    p.addPositionalArgument("project", studio::Localization::text("Проект .robomost или Arduino-схема .rmcircuit"));
#ifdef ROBOMOST_INTERNAL_CHECKS
    p.addOption({"verify-two", "Проверить две программы и обмен роботов", "report"});
    p.addOption({"verify", "Проверить компиляцию, выполнение и модель", "report"});
    p.addOption({"editor", "Открыть демонстрационный редактор"});
    p.addOption({"demo", "Открыть демонстрационный проект"});
#endif
    p.addOption({"arduino", "Открыть раздел Arduino — схемы"});
    p.addOption({"screenshot", "Сохранить снимок окна и закрыть", "file"});
    p.process(app);
#ifdef Q_OS_WIN
    studio::InstallationCleanup::removeObsoleteFiles(
        QCoreApplication::applicationDirPath(), QCoreApplication::applicationFilePath());
#endif
    bool autoGuidedTours = !p.isSet("screenshot");
#ifdef ROBOMOST_INTERNAL_CHECKS
    autoGuidedTours = autoGuidedTours && !p.isSet("verify") && !p.isSet("verify-two");
#endif
    studio::MainWindow window(nullptr, autoGuidedTours);
    studio::OwnershipNotice ownership(window, OwnershipHashes);
    window.show();
    if (p.isSet("arduino")) window.showArduinoCircuits();
#ifdef ROBOMOST_INTERNAL_CHECKS
    if (p.isSet("demo") || p.isSet("editor"))
        window.makeDemo();
    if (p.isSet("editor"))
        window.showEditor();
    if (p.isSet("verify-two"))
        QTimer::singleShot(100, &window, [&] { window.runVerification(p.value("verify-two"), true); });
    if (p.isSet("verify"))
        QTimer::singleShot(100, &window, [&] { window.runVerification(p.value("verify")); });
#endif
    if (!p.positionalArguments().isEmpty())
        window.openProject(p.positionalArguments().first());
    if (p.isSet("screenshot"))
        QTimer::singleShot(1200, &app, [&] {
            window.takeScreenshot(p.value("screenshot"));
            app.quit();
        });
    return app.exec();
}
