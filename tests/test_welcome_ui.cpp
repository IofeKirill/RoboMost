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
#include "ui/Theme.h"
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

QPixmap labelPixmap(const QLabel *label) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return label->pixmap();
#else
    return label->pixmap(Qt::ReturnByValue);
#endif
}

QByteArray pngPixels(const QPixmap &pixmap) {
    QByteArray pixels;
    QBuffer buffer(&pixels);
    buffer.open(QIODevice::WriteOnly);
    check(pixmap.save(&buffer, "PNG"), "The mode icon has visible graphics");
    return pixels;
}

const QLabel *modeIcon(const QPushButton *button) {
    for (auto *label : button->findChildren<QLabel *>())
        if (label->property("role").toString() == "modeIcon") return label;
    return nullptr;
}

bool hasArtwork(QPushButton *button) {
    const auto pixels = button->grab().toImage();
    QSet<QRgb> tones;
    for (int y = pixels.height() / 4; y < 3 * pixels.height() / 4; y += 3)
        for (int x = 7 * pixels.width() / 10; x < 9 * pixels.width() / 10; x += 3)
            tones.insert(pixels.pixel(x, y) & 0x00f0f0f0);
    return tones.size() >= 8;
}

void chooseAppearance(studio::MainWindow &window, const char *property, int value) {
    auto *appearance = window.findChild<QPushButton *>("homeTheme");
    check(appearance && appearance->menu(), "The home Appearance menu exists");
    for (auto *action : appearance->menu()->findChildren<QAction *>()) {
        const auto choice = action->property(property);
        if (!choice.isValid() || choice.toInt() != value) continue;
        if (!action->isChecked()) action->trigger();
        paint();
        return;
    }
    check(false, "The requested setting exists in the Appearance menu");
}

QPushButton *recentCard(studio::MainWindow &window, const QString &path) {
    for (auto *button : window.findChildren<QPushButton *>())
        if (button->property("recentProject").toBool() && button->property("projectPath").toString() == path)
            return button;
    return nullptr;
}

void checkRecentCard(const QPushButton *button, const QString &path, const QString &type, const QString &icon) {
    check(button && button->isVisible() && button->height() < 100,
          "A recent project is visible in a compact row");
    const auto fullPath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    check(button->toolTip().contains(type) && button->toolTip().contains(fullPath) &&
          button->accessibleDescription().contains(type) && button->accessibleDescription().contains(fullPath),
          "Recent projects expose the exact type and full path");
    check(button->findChildren<QLabel *>().size() == 3,
          "The recent row contains a leading icon, name and path");
    const auto *label = button->findChild<QLabel *>("homeRecentIcon");
    const auto artwork = QIcon(QStringLiteral(":/home/project-icons/%1.png").arg(icon)).pixmap(32, 32);
    check(label && !artwork.isNull() && labelPixmap(label).toImage() == artwork.toImage(),
          "The displayed project icon matches the project type");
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
    const auto codePath = temporary.filePath("Программа.py");
    const auto write = [](const QString &path, const QByteArray &contents) {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
    };
    const auto missingPath = temporary.filePath("Удалённый урок.robomost");
    QSettings().setValue("projects/recent", QStringList{missingPath, codePath, path});
    QSettings().setValue("projects/recentControllers", QVariantMap{{QFileInfo(path).absoluteFilePath(), "E6"}});
    QSettings().setValue("ui/theme", "dark");
    try {
        check(write(path, R"({"format":"robomost-folder-project","version":1,"controller":"E6","field2D":"lesson.ev3field","files":["Программа.py"],"activeProgram":"Программа.py"})") &&
              write(temporary.filePath("lesson.ev3field"), QJsonDocument(studio::World::defaultScene("empty")).toJson()) &&
              write(codePath, "pass\n"), "Write a project that the home can reopen");
        studio::MainWindow window;
        window.resize(1600, 930); window.show(); paint();
        auto *home = window.findChild<QWidget *>("welcomePage");
        auto *body = window.findChild<QWidget *>("homeContent");
        auto *modes = window.findChild<QWidget *>("homeModes");
        check(home && home->isVisible() && body && modes, "Home is the active page");
        check(body->width() <= 1364 && body->width() >= 1250,
              "Wide home has a bounded content width for three mode cards");
        const auto horizontalCentre = body->mapTo(home, body->rect().center()).x();
        check(std::abs(horizontalCentre - home->rect().center().x()) <= 10,
              "Home content is horizontally balanced in a wide window");
        auto *version = window.findChild<QLabel *>("homeVersion");
        check(version && version->text() == "0.2.1", "Home version follows the application version");
        auto *overview = window.findChild<QPushButton *>("homeRoboMostOverview");
        check(overview && overview->isVisible() && !overview->accessibleName().isEmpty(),
              "Home exposes the RoboMost overview");
        overview->click(); paint();
        auto *viewer = window.findChild<QDialog *>("presentationViewer");
        check(viewer && viewer->isVisible() && viewer->property("deck") == "overview",
              "The overview opens in the built-in viewer");
        auto *number = viewer->findChild<QLabel *>("presentationPageNumber");
        auto *previous = viewer->findChild<QPushButton *>("presentationPrevious");
        auto *next = viewer->findChild<QPushButton *>("presentationNext");
        check(number && previous && next && number->text() == "1 / 6" && !previous->isEnabled(),
              "The overview starts on its first page and omits the original last slide");
        for (int page = 2; page <= 6; ++page) {
            next->click();
            check(number->text() == QStringLiteral("%1 / 6").arg(page), "The next slide advances one page");
        }
        check(!next->isEnabled(), "Next is disabled on the last page");
        previous->click();
        check(number->text() == "5 / 6" && next->isEnabled(), "Previous restores the preceding slide");
        viewer->close(); paint();
        check(!window.findChild<QDialog *>("presentationViewer"), "Closing the viewer leaves the home active");
        const QDir decks(window.dataDirectory("presentations"));
        for (const auto &[name, count] : {qMakePair("overview", 6), qMakePair("lego", 9),
                                         qMakePair("zmrobo", 8), qMakePair("arduino", 8), qMakePair("water", 7)}) {
            const QDir deck(decks.filePath(name));
            const auto slides = deck.entryList({"slide-*.jpg"}, QDir::Files, QDir::Name);
            check(slides.size() == count, "The correct number of slides is bundled for every deck");
            for (const auto &slide : slides)
                check(QImage(deck.filePath(slide)).size() == QSize(1920, 1080),
                      "Every bundled slide opens as a full-size image");
        }
        for (const auto &name : {"homeNewProject", "homeOpenProject", "homeOpenProgram"}) {
            auto *button = window.findChild<QPushButton *>(name);
            check(button && button->isVisible() && !button->accessibleName().isEmpty(),
                  "The three file actions are visible and accessible");
            check(button->height() >= 50 && !button->icon().isNull() &&
                  button->mapTo(home, QPoint()).y() < modes->mapTo(home, QPoint()).y(),
                  "File actions have icons and appear above the modes");
        }
        const auto modeNames = {"homeCreateProject", "homeZMROBO", "homeArduinoCircuits",
                                "homeCreateField", "homeOpen3D", "homeWaterPolygons", "homeSchematicEditor"};
        QList<QPoint> positions;
        QSet<QByteArray> symbols;
        for (const auto &name : modeNames) {
            auto *button = modes->findChild<QPushButton *>(name);
            check(button && button->isVisible() && !button->accessibleName().isEmpty(),
                  "Every mode is visible and accessible");
            positions.append(button->pos());
            const auto *art = modeIcon(button);
            check(art && hasArtwork(button), "Each wide mode card has an icon and visible artwork");
            symbols.insert(pngPixels(labelPixmap(art)));
        }
        check(symbols.size() == 7, "The seven mode icons have distinct shapes");
        check(positions[0].y() == positions[2].y() && positions[3].y() > positions[0].y(),
              "The wide home arranges mode cards three per row");
        check(QImage(":/home/logo.png").size() == QSize(512, 512), "The application bundles the new 512px home logo");
        for (const auto &name : {"lego-ev3", "zmrobo-mecanum", "arduino-uno", "model-2d-dark", "model-2d-light",
                                 "model-3d-big-journey", "aqua-pool", "schematic-editor"}) {
            const QImage layer(QStringLiteral(":/home/card-layers-2x/%1.png").arg(name));
            check(layer.size() == QSize(888, 234) && layer.hasAlphaChannel() &&
                  qAlpha(layer.pixel(0, layer.height() / 2)) == 0,
                  "Every handoff layer has a transparent lead-in at its intended density");
        }
        for (const auto &name : {"left-dark", "left-light", "right-dark", "right-light"})
            check(QFile::exists(QStringLiteral(":/home/side-pattern/%1.svg").arg(name)),
                  "Both side tracks are bundled for light and dark mode");
        for (const auto &name : {"ev3", "nxt", "spike", "e6", "m6", "e7", "arduino", "schematic", "water"})
            check(QImage(QStringLiteral(":/home/project-icons/%1.png").arg(name)).size() == QSize(128, 128),
                  "All nine controller and project icons are bundled");
        auto *recent = recentCard(window, path);
        checkRecentCard(recent, path, "ZMROBO E6", "e6");
        check(recent->contextMenuPolicy() == Qt::CustomContextMenu,
              "A recent project keeps its context menu");
        auto *recentMenu = window.findChild<QMenu *>("recentProjectsMenu");
        check(recentMenu && QMetaObject::invokeMethod(recentMenu, "aboutToShow"),
              "The Projects menu opens the recent projects submenu");
        check(recentMenu->actions().size() == 1 && recentMenu->actions().first()->isEnabled() &&
                  recentMenu->actions().first()->text() == "Урок && пример с длинным названием" &&
                  recentMenu->actions().first()->toolTip().contains(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath())),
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
        recentCard(window, path)->click(); paint();
        check(window.m_projectPath == path && window.activeProgramPath() == codePath,
              "Clicking the recent project reopens its saved code");
        auto *projectPresentation = window.findChild<QAction *>("workspacePresentationAction");
        check(projectPresentation && QMetaObject::invokeMethod(projectPresentation->parent(), "aboutToShow") &&
                  projectPresentation->isVisible() && projectPresentation->text() == "Презентация ZMROBO",
              "The ZMROBO workspace exposes its presentation in Help");
        projectPresentation->trigger(); paint();
        viewer = window.findChild<QDialog *>("presentationViewer");
        check(viewer && viewer->property("deck") == "zmrobo", "Help opens the corresponding project presentation");
        viewer->close(); paint();
        auto *workspaceHome = window.findChild<QPushButton *>("workspaceHomeButton");
        check(workspaceHome && workspaceHome->isVisible(), "The opened project has a Home button");
        workspaceHome->click(); paint();
        check(window.m_stack->currentIndex() == 0, "Home is reachable from a reopened recent project");

        const auto waterPath = temporary.filePath("Morning.robomost");
        const auto schematicPath = temporary.filePath("Wiring.rmschematic");
        const auto circuitPath = temporary.filePath("Blink.rmcircuit");
        check(write(waterPath, R"({"format":"robomost-folder-project","version":1,"controller":"EV3","scene3D":{"options":{"aqua":{"active":true}}}})") &&
              write(schematicPath, "{}") && write(circuitPath, "{}"), "Write recent type metadata fixtures");
        QSettings().setValue("projects/recent", QStringList{path, waterPath, schematicPath, circuitPath});
        window.refreshWelcome(); paint();
        checkRecentCard(recentCard(window, waterPath), waterPath, "Водный проект", "water");
        checkRecentCard(recentCard(window, schematicPath), schematicPath, "Принципиальная электросхема", "schematic");
        checkRecentCard(recentCard(window, circuitPath), circuitPath, "Схема Arduino", "arduino");

        const auto screenshots = QString::fromLocal8Bit(qgetenv("STUDIO_TEST_SCREENSHOTS"));
        if (!screenshots.isEmpty()) QDir().mkpath(screenshots);
        QSet<QByteArray> themeIcons;
        using studio::Theme::Accent;
        using studio::Theme::Mode;
        for (const auto mode : {Mode::Dark, Mode::Light}) {
            chooseAppearance(window, "appearanceMode", int(mode));
            for (const auto accent : {Accent::Green, Accent::Blue}) {
                chooseAppearance(window, "appearanceAccent", int(accent));
                const bool light = mode == Mode::Light, blue = accent == Accent::Blue;
                check(studio::Theme::isLight() == light && studio::Theme::isBlue() == blue,
                      "The home Appearance menu applies the selected theme and accent");
                auto *lego = window.findChild<QPushButton *>("homeCreateProject");
                auto *field = window.findChild<QPushButton *>("homeCreateField");
                check(lego && field && modeIcon(lego) && hasArtwork(lego) && hasArtwork(field),
                      "LEGO and 2D illustrations are visible in every theme and accent");
                themeIcons.insert(pngPixels(labelPixmap(modeIcon(lego))));
                if (!screenshots.isEmpty()) {
                    const auto name = QStringLiteral("welcome-%1-%2.png").arg(light ? "light" : "dark", blue ? "blue" : "green");
                    check(window.grab().save(QDir(screenshots).filePath(name)), "The themed home screenshot saves");
                }
            }
        }
        check(themeIcons.size() == 4, "The four theme and accent combinations render their own icon colors");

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
            check(window.grab().save(QDir(screenshots).filePath("welcome-compact.png")), "The compact home screenshot saves");
        const auto scale = window.devicePixelRatioF();
        window.resize(qRound(1366 / scale), qRound(768 / scale)); paint();
        auto *projectButton = window.findChild<QPushButton *>("homeNewProject");
        check(scroll && scroll->horizontalScrollBar()->maximum() == 0 && projectButton &&
              scroll->viewport()->rect().contains(projectButton->mapTo(scroll->viewport(), QPoint())),
              "The primary action fits at a laptop resolution with the active display scale");
        if (!screenshots.isEmpty())
            check(window.grab().save(QDir(screenshots).filePath("welcome-laptop.png")), "The laptop home screenshot saves");
        window.resize(1600, 930); paint();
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
        bool platformNoticeWorks = false;
        QTimer::singleShot(0, &window, [&] {
            auto *dialog = window.findChild<QDialog *>("projectLanguageDialog");
            if (!dialog) return;
            const auto *notice = dialog->findChild<QLabel *>("projectPlatformNotice");
            auto *controllerChoice = dialog->findChild<QComboBox *>("projectController");
            if (notice && controllerChoice) {
                platformNoticeWorks = notice->isHidden();
                for (const auto &id : QStringList{"NXT", "SPIKE", "EV3", "E6"}) {
                    controllerChoice->setCurrentIndex(controllerChoice->findData(id));
                    platformNoticeWorks &= notice->isHidden();
                }
                controllerChoice->setCurrentIndex(-1);
                platformNoticeWorks &= notice->isVisible();
            }
            dialog->reject();
        });
        window.findChild<QPushButton *>("homeNewProject")->click();
        check(platformNoticeWorks, "The installation hint is shown only when there is no available selected controller");
        for (const auto &[card, deck] : {qMakePair("homeCreateProject", "lego"), qMakePair("homeZMROBO", "zmrobo")}) {
            bool opensDeck = false;
            QTimer::singleShot(0, &window, [&] {
                auto *dialog = window.findChild<QDialog *>("projectLanguageDialog");
                if (!dialog) return;
                if (auto *button = dialog->findChild<QPushButton *>("projectPresentationButton")) {
                    button->click(); paint();
                    if (auto *deckViewer = dialog->findChild<QDialog *>("presentationViewer")) {
                        opensDeck = deckViewer->isVisible() && deckViewer->property("deck") == QString::fromLatin1(deck);
                        deckViewer->close(); paint();
                    }
                }
                dialog->reject();
            });
            window.findChild<QPushButton *>(card)->click();
            check(opensDeck, "Each platform section offers a presentation before project creation");
        }
        auto *openProgram = window.findChild<QPushButton *>("workspaceOpenProgram");
        auto *homeButton = window.findChild<QPushButton *>("workspaceHomeButton");
        auto *newProject = window.findChild<QPushButton *>("workspaceNewProject");
        auto *openProject = window.findChild<QPushButton *>("workspaceOpenProject");
        check(openProgram && homeButton && newProject && openProject, "Workspace navigation actions exist");
        window.findChild<QPushButton *>("homeArduinoCircuits")->click(); paint();
        auto *arduinoPresentation = window.findChild<QAction *>("arduinoPresentationAction");
        check(arduinoPresentation && arduinoPresentation->isVisible() && arduinoPresentation->isEnabled(),
              "Arduino exposes its presentation in its own Help menu");
        arduinoPresentation->trigger(); paint();
        viewer = window.findChild<QDialog *>("presentationViewer");
        check(viewer && viewer->property("deck") == "arduino", "Arduino Help opens its own deck");
        viewer->close(); paint();
        homeButton->click(); paint();
        window.findChild<QPushButton *>("homeWaterPolygons")->click(); paint();
        check(QMetaObject::invokeMethod(projectPresentation->parent(), "aboutToShow") &&
                  projectPresentation->isVisible() && projectPresentation->text() == "Презентация «Аквароботы»",
              "Aquarobots exposes the water presentation in Help");
        projectPresentation->trigger(); paint();
        viewer = window.findChild<QDialog *>("presentationViewer");
        check(viewer && viewer->property("deck") == "water", "Aquarobots Help opens the water deck");
        viewer->close(); paint();
        homeButton->click(); paint();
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
