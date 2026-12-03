#include <QtWidgets>
#include <QtNetwork>
#include <iostream>
#include <cmath>
#include <stdexcept>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/RussianTranslation.h"
#include "sim/World.h"
#include "ui/WelcomeWidgets.h"

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
void paint() {
    QApplication::processEvents(QEventLoop::AllEvents, 30);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents(QEventLoop::AllEvents, 30);
}
}

int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QCoreApplication::setApplicationVersion("0.2.1");
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("WelcomeUI");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    studio::RussianTranslation::install();
    const auto path = temporary.filePath("Урок & пример с длинным названием.robomost");
    QFile file(path); file.open(QIODevice::WriteOnly); file.write("{}"); file.close();
    const auto codePath = temporary.filePath("Программа.py");
    QFile code(codePath); code.open(QIODevice::WriteOnly); code.write("pass\n"); code.close();
    const auto missingPath = temporary.filePath("Удалённый урок.robomost");
    QSettings().setValue("projects/recent", QStringList{missingPath, codePath, path});
    QSettings().setValue("projects/recentControllers", QVariantMap{{QFileInfo(path).absoluteFilePath(), "E6"}});
    QSettings().setValue("ui/theme", "dark");
    try {
        studio::MainWindow window;
        window.resize(1460, 900); window.show(); paint();
        auto *home = window.findChild<QWidget *>("welcomePage");
        auto *body = window.findChild<QWidget *>("homeContent");
        auto *modes = window.findChild<QWidget *>("homeModes");
        check(home && home->isVisible() && body && modes, "Home is the active page");
        check(body->width() <= 1200 && body->width() >= 1062,
              "Wide home has a bounded content width for three mode cards");
        const auto horizontalCentre = body->mapTo(home, body->rect().center()).x();
        check(std::abs(horizontalCentre - home->rect().center().x()) <= 10,
              "Home content is horizontally balanced in a wide window");
        auto *version = window.findChild<QLabel *>("homeVersion");
        check(version && version->text() == "0.2.1", "Home version follows the application version");
        for (const auto &name : {"homeNewProject", "homeOpenProject", "homeOpenProgram"}) {
            auto *button = window.findChild<QPushButton *>(name);
            check(button && button->isVisible() && !button->accessibleName().isEmpty(),
                  "The three file actions are visible and accessible");
            check(button->height() >= 50 && !button->icon().isNull() &&
                  button->mapTo(home, QPoint()).y() < modes->mapTo(home, QPoint()).y(),
                  "File actions have icons and appear above the modes");
        }
        const auto modeNames = {"homeCreateProject", "homeZMROBO", "homeArduinoCircuits",
                                "homeCreateField", "homeOpen3D", "homeSchematicEditor"};
        QList<QPoint> positions;
        QSet<QByteArray> symbols;
        for (const auto &name : modeNames) {
            auto *button = modes->findChild<QPushButton *>(name);
            check(button && button->isVisible() && !button->accessibleName().isEmpty(),
                  "Every mode is visible and accessible");
            positions.append(button->pos());
            QLabel *art = nullptr;
            for (auto *label : button->findChildren<QLabel *>())
                if (label->property("role").toString() == "modeIcon") art = label;
            check(art, "Each mode card has a dedicated icon");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const auto pixmap = art->pixmap();
#else
            const auto pixmap = art->pixmap(Qt::ReturnByValue);
#endif
            QByteArray pixels;
            QBuffer buffer(&pixels);
            buffer.open(QIODevice::WriteOnly);
            check(pixmap.save(&buffer, "PNG"), "Each mode icon has visible graphics");
            symbols.insert(pixels);
        }
        check(symbols.size() == 6, "The six mode icons have distinct shapes");
        check(positions[0].y() == positions[2].y() && positions[3].y() > positions[0].y(),
              "The wide home arranges mode cards three per row");
        bool recent = false, controller = false, fullPath = false;
        for (auto *button : window.findChildren<QPushButton *>()) if (button->property("recentProject").toBool()) {
            recent = true;
            check(button->property("projectPath").toString() == path && button->height() < 100 &&
                      button->contextMenuPolicy() == Qt::CustomContextMenu,
                  "A recent project keeps its file identity and offers a context menu in a compact row");
            for (auto *label : button->findChildren<QLabel *>()) {
                controller |= label->text() == "E6";
                fullPath |= label->toolTip() == QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
            }
        }
        check(recent && controller && fullPath, "Recent projects expose their controller and full path");
        auto *recentMenu = window.findChild<QMenu *>("recentProjectsMenu");
        check(recentMenu && QMetaObject::invokeMethod(recentMenu, "aboutToShow"),
              "The Projects menu opens the recent projects submenu");
        check(recentMenu->actions().size() == 1 && recentMenu->actions().first()->isEnabled() &&
                  recentMenu->actions().first()->text() == "Урок && пример с длинным названием" &&
                  recentMenu->actions().first()->toolTip() == QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()),
              "The recent menu shares the home history, omits stale paths and shows the full project path");
        bool confirmedScope = false;
        QTimer::singleShot(0, &window, [&] {
            auto *confirm = window.findChild<QMessageBox *>("deleteRecentProjectConfirm");
            if (!confirm) return;
            auto *cancel = confirm->button(QMessageBox::Cancel);
            confirmedScope = confirm->text().contains(QDir::toNativeSeparators(path)) &&
                             confirm->defaultButton() == cancel;
            if (cancel) cancel->click();
        });
        window.deleteRecentProject(path);
        check(confirmedScope && QFileInfo(path).isFile() && QSettings().value("projects/recent").toStringList().contains(path),
              "Canceling trash confirmation preserves the file and recent entry");

        const auto dedicated = temporary.filePath("Dedicated");
        check(QDir().mkpath(dedicated), "Create a dedicated project folder");
        const auto save = [&dedicated](const QString &name, const QByteArray &contents) {
            QFile file(QDir(dedicated).filePath(name));
            return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
        };
        check(save("Dedicated.robomost", R"({"format":"robomost-folder-project","version":1,"field2D":"field-2d.ev3field"})") &&
                  save("field-2d.ev3field", "{}") && save("Dedicated.py", "pass\n"), "Write the project files");
        const auto dedicatedManifest = QDir(dedicated).filePath("Dedicated.robomost");
        const auto checkScope = [&window, &dedicatedManifest](const QString &expected) {
            bool matches = false;
            QTimer::singleShot(0, &window, [&] {
                if (auto *confirm = window.findChild<QMessageBox *>("deleteRecentProjectConfirm")) {
                    matches = confirm->text().endsWith(QDir::toNativeSeparators(expected));
                    confirm->button(QMessageBox::Cancel)->click();
                } else if (auto *dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
                    dialog->reject();
                }
            });
            window.deleteRecentProject(dedicatedManifest);
            return matches;
        };
        check(checkScope(dedicated), "Deletion offers the whole dedicated project folder");
        check(save("Another.robomost", "{}") && checkScope(dedicatedManifest),
              "Another project in the folder limits the deletion to the selected manifest");
        check(QFileInfo(dedicatedManifest).isFile() && QFileInfo(QDir(dedicated).filePath("Dedicated.py")).isFile(),
              "Canceling both scope confirmations preserves the project files");
        check(!window.findChild<QPushButton *>("homeExampleProject"),
              "Home with projects has no example button");
        for (auto *menu : window.menuBar()->findChildren<QMenu *>())
            check(menu->title() != "Открыть пример", "Ready-made examples have no menu entry");
        int portActions = 0;
        for (auto *action : window.findChildren<QAction *>()) {
            portActions += action->objectName() == "devicesPortsAction" && action->text() == "Настроить порты…";
            check(action->text() != "Добавить проект в общий 2D…", "The obsolete special-common-2D action is absent");
        }
        check(portActions == 1, "The program port-names action exists once in the robot program menu");
        const auto screenshots = QString::fromLocal8Bit(qgetenv("STUDIO_TEST_SCREENSHOTS"));
        if (!screenshots.isEmpty()) {
            QDir().mkpath(screenshots);
            check(window.grab().save(QDir(screenshots).filePath("welcome-dark-021.png")), "Actual dark welcome screenshot saves");
        }
        window.findChild<QPushButton *>("homeTheme")->click(); paint();
        check(window.findChild<QPushButton *>("homeTheme")->text() == "Тёмная тема",
              "Theme switching rebuilds the welcome page with its new palette");
        if (!screenshots.isEmpty())
            check(window.grab().save(QDir(screenshots).filePath("welcome-light-021.png")), "Actual light welcome screenshot saves");
        window.resize(1120, 900); paint();
        auto *compactModes = window.findChild<QWidget *>("homeModes");
        auto *firstMode = compactModes->findChild<QPushButton *>("homeCreateProject");
        auto *secondMode = compactModes->findChild<QPushButton *>("homeZMROBO");
        auto *thirdMode = compactModes->findChild<QPushButton *>("homeArduinoCircuits");
        check(firstMode->y() == secondMode->y() && thirdMode->y() > firstMode->y(),
              "The home fits two mode cards per row at the minimum window width");
        window.setMinimumWidth(0);
        window.resize(740, 900); paint();
        check(firstMode->y() < secondMode->y() && secondMode->y() < thirdMode->y(),
              "The compact home stacks all mode cards in a single column");
        auto *scroll = window.findChild<QScrollArea *>("homeScroll");
        check(scroll && scroll->horizontalScrollBar()->maximum() == 0,
              "The compact home fits horizontally without sideways scrolling");
        if (!screenshots.isEmpty())
            check(window.grab().save(QDir(screenshots).filePath("welcome-compact-021.png")), "Actual compact welcome screenshot saves");
        window.resize(1460, 900); paint();
        check(firstMode->y() == thirdMode->y(),
              "Expanding the window restores three mode cards per row");
        QSettings().setValue("projects/recent", QStringList{missingPath, codePath});
        window.refreshWelcome(); paint();
        check(!window.findChild<QPushButton *>("homeExampleProject") && !window.findChild<QWidget *>("homeRecentPane"),
              "Home with no recent projects has no example button or empty recent-projects section");
        QMetaObject::invokeMethod(recentMenu, "aboutToShow");
        check(recentMenu->actions().size() == 1 && !recentMenu->actions().first()->isEnabled() &&
                  recentMenu->actions().first()->text() == "Нет недавних проектов",
              "The recent menu refreshes when opened after the history changes");
        bool hardwareNoticeWorks = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = window.findChild<QDialog *>("projectLanguageDialog");
            if (!dialog) return;
            const auto *notice = dialog->findChild<QLabel *>("projectHardwareTestNotice");
            auto *controllerChoice = dialog->findChild<QComboBox *>("projectController");
            if (notice && controllerChoice) {
                hardwareNoticeWorks = notice->isHidden();
                for (const auto &id : QStringList{"NXT", "SPIKE", "EV3", "E6"}) {
                    controllerChoice->setCurrentIndex(controllerChoice->findData(id));
                    const bool requiresNotice = id == "NXT" || id == "SPIKE";
                    hardwareNoticeWorks &= notice->isVisible() == requiresNotice;
                }
            }
            dialog->reject();
        });
        window.findChild<QPushButton *>("homeNewProject")->click();
        check(hardwareNoticeWorks, "Real robot test status is visible when choosing NXT or SPIKE");
        auto *openProgram = window.findChild<QPushButton *>("workspaceOpenProgram");
        auto *homeButton = window.findChild<QPushButton *>("workspaceHomeButton");
        auto *newProject = window.findChild<QPushButton *>("workspaceNewProject");
        auto *openProject = window.findChild<QPushButton *>("workspaceOpenProject");
        check(openProgram && homeButton && newProject && openProject, "Workspace navigation actions exist");
        for (const auto &[card, index] : {qMakePair("homeOpen3D", 2), qMakePair("homeCreateField", 1)}) {
            window.findChild<QPushButton *>(card)->click(); paint();
            check(window.m_stack->currentIndex() == 1 && window.m_workspace->currentIndex() == index,
                  "Home opens the chosen model directly");
            check(!window.m_workspace->isTabVisible(0) && window.m_workspace->isTabVisible(1) &&
                      window.m_workspace->isTabVisible(2),
                  "A model opened from Home shows only the two model tabs");
            check(!openProgram->isVisible() && newProject->isVisible() && openProject->isVisible(),
                  "Models keep the project actions in the top bar and hide the global program action");
            homeButton->click(); paint();
            check(window.m_stack->currentIndex() == 0, "The model returns directly to Home");
        }
        auto scene = studio::World::defaultScene("empty");
        scene["description"] = "Keep the current common field";
        scene["items"] = QJsonArray{QJsonObject{{"type", "line"}, {"x", 100}, {"y", 100}, {"x2", 400}, {"y2", 100}, {"width", 10}}};
        QString error;
        check(window.m_world->loadScene(scene, &error), qPrintable(error));
        const auto before = window.m_world->scene();
        window.findChild<QPushButton *>("homeCreateField")->click(); paint();
        check(window.m_stack->currentIndex() == 1 && window.m_workspace->currentIndex() == 1,
              "Home opens the current 2D workspace");
        check(window.m_world->scene() == before, "Opening 2D from home preserves the current field and robots");
        std::cout << checks << " welcome UI checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
