#include "MainWindow.h"
#include "Localization.h"
#include "Simulation3DPage.h"
#include "arduino/CircuitWorkspace.h"
#include "arduino/SchematicWorkspace.h"
#include "blocks/BlocksEditor.h"
#include "ui/GuidedTour.h"

#include <QApplication>
#include <QEvent>
#include <QScreen>
#include <QSettings>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QWindow>
#include <utility>

namespace studio {
namespace {
constexpr auto Enabled = "onboarding/enabled";
constexpr auto CompletedModes = "onboarding/completedModes";
constexpr int SceneToolbarHeight = 66; // Matches the header in the 3D simulator's stylesheet.
}

void MainWindow::showEvent(QShowEvent *event) {
    QMainWindow::showEvent(event);
    if (windowHandle())
        connect(windowHandle(), &QWindow::screenChanged, this, &MainWindow::fitToScreen, Qt::UniqueConnection);
    fitToScreen();
    scheduleGuidedTour();
}

void MainWindow::fitToScreen() {
    auto *display = screen();
    if (!m_stack || !display) return;
    connect(display, &QScreen::availableGeometryChanged, this, &MainWindow::fitToScreen, Qt::UniqueConnection);
    const auto frame = frameGeometry().size() - size();
    const auto available = display->availableGeometry();
    const QSize room(qMax(1, available.width() - qMax(0, frame.width())),
                     qMax(1, available.height() - qMax(0, frame.height())));
    const auto *page = m_stack->currentWidget();
    const QSize preferred = page == m_workspace || page == m_arduino ? QSize(1120, 720)
        : m_stack->currentIndex() == 0 ? QSize(560, 350) : QSize(680, 540);
    setMinimumSize(preferred.boundedTo(room));
    if (!isFullScreen() && !isMaximized() && size() != size().boundedTo(room))
        resize(size().boundedTo(room));
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange || event->type() == QEvent::WindowStateChange)
        scheduleGuidedTour();
}

bool MainWindow::guidedToursEnabled() const {
    return QSettings().value(Enabled, true).toBool();
}

void MainWindow::saveGuidedTourSettings(bool enabled, bool reset) {
    QSettings settings;
    settings.setValue(Enabled, enabled);
    if (reset) settings.remove(CompletedModes);
    if (reset || !enabled) stopGuidedTour();
    scheduleGuidedTour();
}

void MainWindow::scheduleGuidedTour() {
    if (!m_autoGuidedTours || m_guidedTourRefreshQueued || !isVisible()) return;
    // Several page switches update the stack and tabs in the same event.
    m_guidedTourRefreshQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_guidedTourRefreshQueued = false;
        refreshGuidedTour();
    });
}

void MainWindow::stopGuidedTour() {
    m_guidedTourMode.clear();
    if (m_guidedTour) m_guidedTour->stop();
}

void MainWindow::refreshGuidedTour() {
    if (!m_stack || !m_workspace || !isVisible() || isMinimized() || m_loading) return;
    QWidget *page = m_stack->currentWidget();
    BlocksEditor *visual = nullptr;
    QString mode;
    if (m_stack->currentIndex() == 0) {
        mode = QStringLiteral("home");
    } else if (page == m_arduino) {
        mode = QStringLiteral("arduino");
    } else if (page == m_schematic) {
        mode = QStringLiteral("schematic");
    } else if (page == m_workspace) {
        if (m_workspace->currentIndex() == 1) {
            mode = QStringLiteral("2d");
        } else if (m_workspace->currentWidget() == m_simulation3D) {
            mode = waterWorkspaceActive() ? QStringLiteral("water") : QStringLiteral("3d");
        } else if (m_workspace->currentWidget() == m_codeWorkspace) {
            visual = robotBlocksPageActive() ? m_blocks : qobject_cast<BlocksEditor *>(m_editors->currentWidget());
            if (visual)
                mode = activeDiagramEditor() ? QStringLiteral("diagram") : QStringLiteral("blocks");
            else if (m_editors->currentWidget())
                mode = QStringLiteral("code");
        }
    }

    if (m_guidedTourMode != mode) stopGuidedTour();
    if (mode.isEmpty() || m_guidedTourMode == mode || !guidedToursEnabled()) return;
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget()) return;
    if (auto *active = QApplication::activeWindow(); active && active != this) return;
    if (QSettings().value(CompletedModes).toStringList().contains(mode)) return;
    if ((mode == QLatin1String("3d") || mode == QLatin1String("water")) && !m_simulation3D->isFrontendReady()) return;

    QList<GuidedTour::Step> steps;
    const auto tip = [&steps](QWidget *target, const char *title, const char *text, int targetHeight = 0) {
        if (target && target->isVisible())
            steps.append({target, Localization::text(title), Localization::text(text), targetHeight});
    };
    const auto named = [this](const char *name) { return findChild<QWidget *>(QLatin1String(name)); };
    if (mode == QLatin1String("home")) {
        tip(named("homeNewProject"), "Начните с проекта",
            "Создайте проект и выберите контроллер. Здесь же можно открыть готовый проект или отдельную программу.");
        tip(named("homeModes"), "Выберите режим работы",
            "Выберите LEGO или ZMROBO для программирования робота, Arduino для сборки цепей или модель для работы на полигоне.");
        tip(named("homeSettings"), "Настройки обучения",
            "В настройках можно сбросить прохождение и снова открыть подсказки для всех режимов.");
    } else if (mode == QLatin1String("code")) {
        tip(m_editors->currentWidget(), "Редактор программы",
            "Пишите программу в открытой вкладке. Ctrl+S сохраняет изменения, а Ctrl+F открывает поиск по коду.");
        tip(named("commandsTree"), "Команды контроллера",
            "В списке доступны команды выбранного контроллера. Выберите команду, чтобы посмотреть её параметры и пример.");
        tip(named("workspaceModeControls"), "Проверка на модели",
            "Кнопки 2D и 3D передают открытую программу на выбранную модель, если этот режим доступен.");
    } else if (visual) {
        if (mode == QLatin1String("diagram")) {
            tip(visual, "Блок-схема программы",
                "Перетащите команды из палитры на поле и соедините их стрелками. Выделите блок, чтобы изменить его параметры.");
        } else {
            tip(visual, "Программа из блоков",
                "Выберите команды в палитре, перетащите их на поле и соедините в нужном порядке.");
        }
        tip(named("workspaceModeControls"), "Проверка программы",
            "Откройте модель, чтобы проверить поведение робота, или вернитесь к своей программе кнопкой «Код».");
    } else if (mode == QLatin1String("2d")) {
        tip(named("fieldsMode"), "Полигон 2D",
            "Выберите тип полигона. Можно открыть готовую трассу или собрать своё поле.");
        tip(named("addFieldRobot"), "Добавьте робота",
            "Выберите контроллер и конструкцию, затем назначьте роботу программу.");
        tip(named("simulationRunControls"), "Управление запуском",
            "Запустите программу, поставьте её на паузу или верните робота в начальное положение.");
    } else if (mode == QLatin1String("3d")) {
        tip(m_simulation3D, "Полигон 3D",
            "Откройте «Полигоны» над полем и добавьте робота на боковой панели. Кнопки над полем меняют вид камеры.",
            SceneToolbarHeight);
        tip(named("workspaceHomeButton"), "Возврат на главную",
            "С главного экрана можно открыть другой режим, в том числе водный полигон.");
    } else if (mode == QLatin1String("water")) {
        tip(m_simulation3D, "Водный полигон",
            "Подготовьте бассейн, добавьте акваробота и назначьте программу. «Новый вариант» меняет расположение ворот и портов.",
            SceneToolbarHeight);
        tip(named("workspaceHomeButton"), "Возврат на главную",
            "Чтобы перейти к наземной модели, сначала вернитесь на главный экран.");
    } else if (mode == QLatin1String("arduino")) {
        auto *tabs = m_arduino->findChild<QTabWidget *>("arduinoSectionTabs");
        tip(tabs ? tabs->tabBar() : nullptr, "Код и схема Arduino",
            "Во вкладке «Код» редактируйте скетч, а во вкладке «Схема» собирайте цепь и подключайте компоненты.");
        if (m_arduino->isCodePage()) {
            tip(m_arduino->findChild<QWidget *>("arduinoRunControls"), "Проверка скетча",
                "Загрузите скетч на виртуальную модель, чтобы проверить работу цепи, или на подключённую плату.");
        } else {
            tip(m_arduino->findChild<QWidget *>("componentCards"), "Компоненты цепи",
                "Перетащите нужные компоненты на поле и соедините выводы проводами.");
        }
    } else if (mode == QLatin1String("schematic")) {
        tip(m_schematic->findChild<QWidget *>("schematicCatalog"), "Компоненты схемы",
            "Выберите компонент из каталога и разместите его на листе.");
        tip(m_schematic->findChild<QWidget *>("schematicPaper"), "Лист схемы",
            "Расположите элементы на листе и соедините их выводы.");
    }
    if (steps.isEmpty()) return;

    if (!m_guidedTour) {
        m_guidedTour = new GuidedTour(this);
        connect(m_guidedTour, &GuidedTour::finished, this, [this] {
            if (m_guidedTourMode.isEmpty()) return;
            QSettings settings;
            auto completed = settings.value(CompletedModes).toStringList();
            if (!completed.contains(m_guidedTourMode)) {
                completed.append(m_guidedTourMode);
                settings.setValue(CompletedModes, completed);
            }
            m_guidedTourMode.clear();
        });
        connect(m_guidedTour, &GuidedTour::disabled, this, [this] {
            saveGuidedTourSettings(false, false);
        });
    }
    m_guidedTourMode = mode;
    m_guidedTour->start(std::move(steps));
}
} // namespace studio
