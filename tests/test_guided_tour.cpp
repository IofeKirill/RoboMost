#include "app/MainWindow.h"
#include "app/InstalledComponents.h"
#include <QtWidgets>
#include <QThread>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;

void check(bool value, const char *description) {
    ++checks;
    if (!value) throw std::runtime_error(description);
}

void settle() {
    QApplication::processEvents(QEventLoop::AllEvents, 25);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents(QEventLoop::AllEvents, 25);
}

template <typename Condition> bool waitFor(Condition ready) {
    QElapsedTimer timer;
    timer.start();
    do {
        settle();
        if (ready()) return true;
        QThread::msleep(5);
    } while (timer.elapsed() < 2500);
    return false;
}

QWidget *visibleTour(studio::MainWindow &window) {
    auto *tour = window.findChild<QWidget *>("guidedTour");
    return tour && tour->isVisible() ? tour : nullptr;
}

void click(QWidget &owner, const char *name) {
    auto *button = owner.findChild<QAbstractButton *>(QString::fromLatin1(name));
    check(button && button->isVisible() && button->isEnabled(), name);
    button->click();
}

QString tourTitle(QWidget &tour) {
    auto *title = tour.findChild<QLabel *>("guidedTourTitle");
    check(title && title->isVisible() && !title->text().isEmpty(), "A visible step has a title");
    return title->text();
}

QStringList completedModes() {
    return QSettings().value("onboarding/completedModes").toStringList();
}

void finishTour(studio::MainWindow &window, const QString &mode) {
    for (int step = 0; step < 12 && visibleTour(window); ++step) {
        click(*visibleTour(window), "guidedTourNext");
        settle();
    }
    check(!visibleTour(window) && completedModes().contains(mode), "Finishing persists this mode and closes the overlay");
}

void resetInSettings(studio::MainWindow &window, bool save) {
    bool sawControls = false;
    QTimer answer;
    answer.setSingleShot(true);
    QObject::connect(&answer, &QTimer::timeout, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != "applicationSettingsDialog") {
            if (dialog) dialog->reject();
            return;
        }
        auto *enabled = dialog->findChild<QCheckBox *>("guidedTourEnabled");
        auto *reset = dialog->findChild<QPushButton *>("guidedTourReset");
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        auto *saveButton = buttons ? buttons->button(QDialogButtonBox::Save) : nullptr;
        sawControls = enabled && !enabled->isChecked() && reset && reset->isEnabled() && saveButton;
        if (sawControls) {
            reset->click();
            if (save && dialog->isVisible()) {
                saveButton->click();
                return;
            }
        }
        dialog->reject();
    });
    answer.start(0);
    click(window, "homeSettings");
    check(sawControls, "Home settings expose the saved disable state and a reset button");
    settle();
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("GuidedTour");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    try {
        check(temporary.isValid(), "An isolated settings profile is available");
        QString firstHeading;
        {
            studio::MainWindow window;
            window.resize(1150, 780);
            window.show();
            check(waitFor([&] { return visibleTour(window); }), "A fresh profile starts the home tour on launch");
            auto *tour = visibleTour(window);
            firstHeading = tourTitle(*tour);
            check(completedModes().isEmpty(), "Opening a guide does not mark the mode complete");
            auto *previous = tour->findChild<QAbstractButton *>("guidedTourPrevious");
            check(previous && !previous->isEnabled(), "The first step has no previous step");
            click(*tour, "guidedTourNext");
            check(tourTitle(*tour) != firstHeading, "Next advances the explanation");
            click(*tour, "guidedTourPrevious");
            check(tourTitle(*tour) == firstHeading, "Previous restores the first explanation");
            window.resize(1250, 840);
            check(waitFor([&] { return tour->size() == window.size(); }), "The spotlight follows a resized window");
            finishTour(window, "home");

            click(window, "homeCreateField");
            check(waitFor([&] { return visibleTour(window); }), "First entry in 2D starts its own guide");
            check(tourTitle(*visibleTour(window)) != firstHeading && completedModes() == QStringList{"home"},
                  "Completing home does not complete the 2D mode");
            finishTour(window, "2d");
            click(window, "workspaceHomeButton");
            settle();
            check(!visibleTour(window), "Returning home does not restart its completed guide");
            click(window, "homeCreateField");
            settle();
            check(!visibleTour(window), "Reentering 2D does not restart its completed guide");
            click(window, "workspaceHomeButton");
            settle();

            click(window, "homeSchematicEditor");
            check(waitFor([&] { return visibleTour(window); }), "The schematic editor has an independent first visit");
            click(*visibleTour(window), "guidedTourDisable");
            settle();
            check(!visibleTour(window) && !QSettings().value("onboarding/enabled", true).toBool(),
                  "Disabling from a step turns off the feature globally");
        }

        {
            studio::MainWindow window;
            window.show();
            settle();
            check(!visibleTour(window), "Global disable survives opening a new application window");
            click(window, "homeSchematicEditor");
            settle();
            check(!visibleTour(window), "Global disable suppresses guides in other modes");
            click(window, "workspaceHomeButton");
            settle();

            resetInSettings(window, false);
            check(!visibleTour(window) && !QSettings().value("onboarding/enabled", true).toBool() &&
                  completedModes().contains("2d"), "Cancel leaves the saved tutorial settings intact");
            resetInSettings(window, true);
            check(waitFor([&] { return visibleTour(window); }) &&
                  QSettings().value("onboarding/enabled", false).toBool() && completedModes().isEmpty(),
                  "Saving a reset re-enables all tours and starts the current one again");
            check(tourTitle(*visibleTour(window)) == firstHeading, "The reset starts at the first home step again");
            finishTour(window, "home");
            click(window, "homeCreateField");
            check(waitFor([&] { return visibleTour(window); }), "Reset also resets progress in previously visited modes");
            finishTour(window, "2d");

            QFile program(temporary.filePath("example.cpp"));
            check(program.open(QIODevice::WriteOnly), "A source file is available for the code guide");
            program.write("int main() { return 0; }\n");
            program.close();
            window.openProject(program.fileName());
            check(waitFor([&] { return visibleTour(window); }), "Opening a source file starts the code guide");
            finishTour(window, "code");

            if (studio::InstalledComponents::available(studio::InstalledComponents::Component::Arduino)) {
                window.showArduinoCircuits();
                check(waitFor([&] { return visibleTour(window); }), "Arduino has its own guide");
                finishTour(window, "arduino");
            }
        }
        std::cout << checks << " guided tour UI checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
