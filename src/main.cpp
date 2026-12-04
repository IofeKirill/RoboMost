#include "app/MainWindow.h"
#include "app/InstallationCleanup.h"
#include "app/Localization.h"
#include "app/OwnershipNotice.h"
#include "app/RussianTranslation.h"
#include "ui/ScrollSafeSpinBox.h"
#include "DesktopBuildSettings.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QTimer>
#include <QIcon>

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
#if ROBOMOST_BETA || ROBOMOST_ALPHA
    // Settings, recent projects and workspace paths belong to the same application.
    QCoreApplication::setApplicationName("RoboMostAlpha");
#endif
#if ROBOMOST_BETA
    QApplication::setApplicationDisplayName("RoboMost Beta");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(DesktopBetaVersion));
#elif ROBOMOST_ALPHA
    QApplication::setApplicationDisplayName("RoboMost Alpha");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(DesktopAlphaVersion));
#else
    // Retain the established settings/workspace location across the rename.
    QCoreApplication::setApplicationName("EV3Studio");
    QApplication::setApplicationDisplayName("RoboMost");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(DesktopVersion));
#endif
    if (studio::Localization::language() == QStringLiteral("ru")) studio::RussianTranslation::install();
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
