#include "arduino/CircuitWorkspace.h"
#include "arduino/CircuitConnectivity.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/ComponentCatalog.h"
#include "editor/CodeEditor.h"
#include "ui/Theme.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QImage>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUndoStack>
#include <QtMath>

using namespace studio::arduino;

namespace {
int checks = 0;
QString context;
constexpr const char *componentMime = "application/x-robomost-circuit-component";

void check(bool condition, const char *message) {
    ++checks;
    if (!condition) qFatal("Arduino usability [%s]: %s", qPrintable(context), message);
}

void settle() {
    QApplication::processEvents();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
}

QByteArray documentData(const CircuitWorkspace &workspace) {
    return QJsonDocument(workspace.document().toJson()).toJson(QJsonDocument::Compact);
}

QGraphicsItem *findItem(QGraphicsView *view, const QString &kind, const QString &id = {}) {
    for (auto *item : view->scene()->items())
        if (item->data(0).toString() == kind && (id.isEmpty() || item->data(1).toString() == id)) return item;
    return nullptr;
}

int itemCount(QGraphicsView *view, const QString &kind) {
    int count = 0;
    for (auto *item : view->scene()->items()) if (item->data(0).toString() == kind) ++count;
    return count;
}

QAction *action(CircuitWorkspace &workspace, const char *name) {
    auto *result = workspace.findChild<QAction *>(name);
    check(result, "named workspace action exists");
    return result;
}

void escape(QGraphicsView *view) {
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &event);
    settle();
}

void beginDrag(QGraphicsView *view, QMimeData *mime, const QPoint &point) {
    QDragEnterEvent enter(point - QPoint(37, 29), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &enter);
    check(enter.isAccepted(), "real viewport drag-enter accepts a catalogue component");
    auto *preview = findItem(view, "circuitDragPreview");
    check(preview, "drag-enter immediately creates the physical ghost");
    const auto enteredPosition = preview->scenePos();
    QDragMoveEvent move(point, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &move);
    check(move.isAccepted(), "real viewport drag-move accepts a catalogue component");
    settle();
    preview = findItem(view, "circuitDragPreview");
    check(preview && preview->scenePos() != enteredPosition, "the existing ghost follows a changed drag pointer before drop");
}

struct Geometry {
    QRectF bounds;
    QPainterPath shape;
    QTransform transform;
    QPolygon pixels;
    QList<QPointF> pins;
};

Geometry geometry(QGraphicsView *view, QGraphicsItem *item, const ComponentDefinition &definition) {
    Geometry result;
    result.bounds = item->boundingRect();
    result.shape = item->shape();
    result.transform = item->sceneTransform();
    result.pixels = view->mapFromScene(item->mapToScene(item->boundingRect()));
    for (const auto &pin : definition.pins) result.pins.append(item->mapToScene(pin.position));
    return result;
}

void sameGeometry(const Geometry &preview, const Geometry &placed) {
    check(preview.bounds == placed.bounds, "ghost and placed part have the same local drawable bounds");
    check(preview.shape == placed.shape, "ghost and placed part have the same physical body and hit shape");
    check(preview.transform == placed.transform, "ghost and placed part have the same final scene position and scale");
    check(preview.pixels == placed.pixels, "ghost and placed part occupy the same viewport pixels at the current zoom");
    check(preview.pins == placed.pins, "all ghost contacts stay at the final electrical contact positions");
}

QString dropAndCompare(CircuitWorkspace &workspace, QGraphicsView *view,
                       const ComponentDefinition &definition, const QPoint &point) {
    const auto before = documentData(workspace);
    const auto beforeIndex = workspace.undoStack()->index();
    const auto beforeCount = workspace.document().components.size();
    const auto transform = view->transform();
    QMimeData mime;
    mime.setData(componentMime, definition.id.toUtf8());
    beginDrag(view, &mime, point);
    auto *preview = findItem(view, "circuitDragPreview");
    check(preview && itemCount(view, "circuitDragPreview") == 1, "one real component ghost follows the drag");
    check(itemCount(view, "circuitPart") == beforeCount, "a ghost is never committed as an electrical part");
    check(documentData(workspace) == before && workspace.undoStack()->index() == beforeIndex,
          "dragging leaves the document and undo history unchanged before drop");
    const auto expected = geometry(view, preview, definition);
    QDropEvent drop(QPointF(point), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &drop);
    settle();
    check(drop.isAccepted(), "real viewport drop commits the component");
    check(!findItem(view, "circuitDragPreview"), "drop removes the temporary ghost");
    check(workspace.document().components.size() == beforeCount + 1, "drop adds exactly one component");
    check(workspace.undoStack()->index() == beforeIndex + 1, "the complete drop is one undo operation");
    const auto id = workspace.document().components.last().id;
    auto *placed = findItem(view, "circuitPart", id);
    check(placed, "committed drop has a physical scene item");
    sameGeometry(expected, geometry(view, placed, definition));
    check(view->transform() == transform, "dropping preserves the user's zoom");
    return id;
}

void cancelledDragChecks(CircuitWorkspace &workspace, QGraphicsView *view) {
    const auto before = documentData(workspace);
    const auto index = workspace.undoStack()->index();
    QMimeData mime;
    mime.setData(componentMime, "resistor");
    const auto point = view->viewport()->rect().center();
    beginDrag(view, &mime, point);
    check(findItem(view, "circuitDragPreview"), "drag-enter displays a ghost before cancellation");
    QDragLeaveEvent leave;
    QApplication::sendEvent(view->viewport(), &leave);
    settle();
    check(!findItem(view, "circuitDragPreview"), "leaving the viewport removes the ghost");
    beginDrag(view, &mime, point);
    escape(view);
    check(!findItem(view, "circuitDragPreview"), "Escape cancels a component ghost without requiring a drop");
    // End the synthetic drag just as QDrag would after Escape.
    QApplication::sendEvent(view->viewport(), &leave);
    check(documentData(workspace) == before && workspace.undoStack()->index() == index,
          "leaving and Escape never change the document or undo history");
}

void catalogueDragChecks(CircuitWorkspace &workspace, QGraphicsView *view, QListWidget *catalogue) {
    QList<const ComponentDefinition *> definitions;
    for (const auto &definition : ComponentCatalog::all())
        if (definition.implemented && definition.catalogVisible) definitions.append(&definition);
    check(definitions.size() >= 102 && catalogue->count() == definitions.size(),
          "the complete implemented catalogue, including all 102 supplied components, is exercised");
    const auto empty = documentData(workspace);
    check(workspace.document().components.isEmpty(), "catalogue geometry starts with an empty circuit");
    for (double zoom : { .35, 1., 2.2 }) {
        view->resetTransform();
        view->scale(zoom, zoom);
        view->centerOn(0, 0);
        settle();
        context = QStringLiteral("drag cancellation at zoom %1").arg(zoom);
        cancelledDragChecks(workspace, view);
        int number = 0;
        for (const auto *definition : definitions) {
            context = QStringLiteral("%1 at zoom %2").arg(definition->id).arg(zoom);
            const auto point = view->viewport()->rect().center() + QPoint((number % 7) * 3 - 9, (number % 5) * 3 - 6);
            dropAndCompare(workspace, view, *definition, point);
            workspace.undoStack()->undo();
            settle();
            check(documentData(workspace) == empty && !findItem(view, "circuitPart"),
                  "one undo restores the exact empty circuit after every component drop");
            ++number;
        }
    }
    qInfo("Verified drag/drop body, contacts and viewport geometry for %d components at three zoom levels", definitions.size());
}

void breadboardDragChecks(CircuitWorkspace &workspace, QGraphicsView *view) {
    context = "breadboard insertion";
    const auto empty = documentData(workspace);
    const auto board = workspace.addComponent("breadboard-mini", {});
    check(!board.isEmpty(), "real catalogue breadboard is added");
    const auto before = documentData(workspace);
    const auto *regulator = ComponentCatalog::find("regulator-5v");
    check(regulator, "three-lead component exists for insertion testing");
    QPointF firstPin;
    bool foundPin = false;
    for (const auto &pin : regulator->pins) if (pin.id == "IN") { firstPin = pin.position; foundPin = true; }
    check(foundPin, "the insertion target uses an actual electrical lead");
    view->resetTransform();
    view->scale(2.2, 2.2);
    view->centerOn(80, -50);
    settle();
    const auto pointer = workspace.document().pinPosition({board, "A5"}) - firstPin + ComponentAppearance::bounds(regulator->id).center();
    const auto id = dropAndCompare(workspace, view, *regulator, view->mapFromScene(pointer));
    const auto links = CircuitConnectivity::physicalContacts(workspace.document());
    const QStringList leads { "IN", "GND", "OUT" };
    for (int i = 0; i < leads.size(); ++i) {
        const PinRef lead { id, leads.at(i) }, socket { board, QStringLiteral("A%1").arg(5 + i) };
        bool inserted = false;
        for (const auto &link : links) inserted |= (link.first == lead && link.second == socket) || (link.second == lead && link.first == socket);
        check(inserted, "a previewed lead snaps into the same physical breadboard socket on drop");
    }
    workspace.undoStack()->undo();
    settle();
    check(documentData(workspace) == before, "one undo removes the complete snapped component and preserves the breadboard");
    workspace.undoStack()->undo();
    settle();
    check(documentData(workspace) == empty, "breadboard fixture is removed through undo without rebuilding source editors");
}

void outputChecks(CircuitWorkspace &workspace, QGraphicsView *view) {
    context = "output panel";
    auto *output = workspace.findChild<QTabWidget *>("circuitOutput");
    auto *sections = workspace.findChild<QTabWidget *>("arduinoSectionTabs");
    auto *editor = workspace.findChild<studio::CodeEditor *>("arduinoEditor_sketch.ino");
    auto *log = workspace.findChild<QPlainTextEdit *>("arduinoLog");
    auto *monitor = workspace.findChild<QPlainTextEdit *>("arduinoMonitor");
    check(output && sections && editor && log && monitor, "output pages and the live source editor exist");
    auto *toggle = action(workspace, "circuitToggleOutput");
    check(!output->isVisible() && !toggle->isChecked(), "output starts collapsed and gives space to the work area");
    workspace.appendLog("Message retained while output is hidden.\n");
    settle();
    check(!output->isVisible() && log->toPlainText().contains("Message retained"), "routine log output is retained without opening the panel");
    monitor->setPlainText("A retained board message");
    const auto before = documentData(workspace);
    const auto source = editor->source();
    auto cursor = editor->textCursor();
    cursor.setPosition(qMin(3, source.size()));
    cursor.setPosition(qMin(12, source.size()), QTextCursor::KeepAnchor);
    editor->setTextCursor(cursor);
    const auto selection = editor->textCursor().selectedText();
    const auto transform = view->transform();
    const auto retainedLog = log->toPlainText();
    const QStringList pages { "circuitOutputLog", "circuitOutputReadings", "circuitOutputScope", "circuitOutputSerial" };
    for (int i = 0; i < pages.size(); ++i) {
        toggle->setChecked(false);
        action(workspace, qPrintable(pages.at(i)))->trigger();
        settle();
        check(output->isVisible() && toggle->isChecked() && output->currentIndex() == i,
              "each explicit output action opens and selects its requested page");
        toggle->trigger();
        settle();
        check(!output->isVisible(), "the output action collapses the panel again");
        toggle->trigger();
        settle();
        check(output->isVisible() && output->currentIndex() == i, "reopening preserves the selected output page");
    }
    for (bool light : { true, false }) {
        studio::Theme::apply(light);
        workspace.setLightTheme(light);
        sections->setCurrentIndex(0);
        sections->setCurrentIndex(1);
        settle();
        check(output->isVisible() && toggle->isChecked() && output->currentIndex() == 3,
              "theme and workspace page switches preserve output visibility and selected page");
        check(documentData(workspace) == before && editor->source() == source && editor->textCursor().selectedText() == selection,
              "output and theme operations preserve the exact source buffer, selection and circuit");
        check(view->transform() == transform && log->toPlainText() == retainedLog && monitor->toPlainText() == "A retained board message",
              "output state changes preserve view zoom and both message histories");
    }
    toggle->setChecked(false);
    auto *ports = workspace.findChild<QComboBox *>("arduinoPort");
    check(ports, "the board action has a port selector");
    ports->setCurrentIndex(-1);
    ports->setEditText({});
    action(workspace, "arduinoOpenMessages")->trigger();
    settle();
    check(output->isVisible() && toggle->isChecked() && output->currentIndex() == 0,
          "a real action error explicitly opens the readable message page");
    check(log->toPlainText().contains(QString::fromUtf8("Выбери COM-порт")), "the action explains the missing port without opening a serial device");
    check(documentData(workspace) == before, "an invalid hardware action never changes the circuit or source");
    toggle->setChecked(false);
}

void chooseComponentHelp(QWidget *viewport, const QPoint &point, const QString &expectedAction) {
    bool menuSeen = false, selected = false;
    QTimer driver, deadline;
    deadline.setSingleShot(true);
    QObject::connect(&driver, &QTimer::timeout, [&] {
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu || selected) return;
        menuSeen = true;
        for (auto *entry : menu->actions()) if (entry->objectName() == expectedAction) {
            check(entry->text() == QString::fromUtf8("Информация о компоненте…"), "context menu exposes the child-facing component information action");
            selected = true;
            QTest::mouseClick(menu, Qt::LeftButton, Qt::NoModifier, menu->actionGeometry(entry).center());
            return;
        }
    });
    QObject::connect(&deadline, &QTimer::timeout, [&] {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) menu->close();
    });
    driver.start(5);
    deadline.start(2000);
    QContextMenuEvent event(QContextMenuEvent::Mouse, point, viewport->mapToGlobal(point));
    QApplication::sendEvent(viewport, &event);
    driver.stop();
    deadline.stop();
    settle();
    check(menuSeen && selected, "a real right-click context event opens a menu and selects its information action");
}

void componentHelpChecks(CircuitWorkspace &workspace, QGraphicsView *view, QListWidget *catalogue) {
    context = "component context help";
    const auto empty = documentData(workspace);
    const auto id = workspace.addComponent("resistor", {});
    auto *part = findItem(view, "circuitPart", id);
    check(part, "context help has a real placed component");
    view->resetTransform();
    view->scale(2.2, 2.2);
    view->centerOn(part);
    escape(view);
    settle();
    const auto before = documentData(workspace);
    const auto undoIndex = workspace.undoStack()->index();
    QSignalSpy help(&workspace, &CircuitWorkspace::componentHelpRequested);
    check(help.isValid(), "component help signal can be observed without emitting it from the test");
    const auto hit = ComponentAppearance::bounds("resistor").center();
    chooseComponentHelp(view->viewport(), view->mapFromScene(part->mapToScene(hit)), "circuitComponentInfo");
    check(help.size() == 1 && help.at(0).at(0).toString() == "resistor", "placed component menu requests help for the exact physical component type");
    QListWidgetItem *card = nullptr;
    for (int i = 0; i < catalogue->count(); ++i)
        if (catalogue->item(i)->data(Qt::UserRole).toString() == "arduino-mega") card = catalogue->item(i);
    check(card, "a distinct catalogue component exists for context help");
    catalogue->setCurrentItem(card);
    catalogue->scrollToItem(card, QAbstractItemView::PositionAtCenter);
    settle();
    chooseComponentHelp(catalogue->viewport(), catalogue->visualItemRect(card).center(), "catalogComponentInfo");
    check(help.size() == 2 && help.at(1).at(0).toString() == "arduino-mega", "catalogue menu requests help for the exact card, independent of the selected scene part");
    auto *helpButton = workspace.findChild<QPushButton *>("circuitCatalogHelp");
    check(helpButton && helpButton->isEnabled(), "the assembly catalogue exposes a visible help action for the selected card");
    helpButton->click();
    check(help.size() == 3 && help.at(2).at(0).toString() == "arduino-mega", "catalogue help button requests the selected card's reference");
    check(documentData(workspace) == before && workspace.undoStack()->index() == undoIndex, "opening either information menu leaves the circuit and undo history unchanged");
    workspace.undoStack()->undo();
    settle();
    check(documentData(workspace) == empty, "context fixture is removed with one undo");
}

QImage paintPart(QGraphicsItem *part, const QRectF &area) {
    const double scale = qMin(3., 650. / qMax(area.width(), area.height()));
    QImage image(qCeil(area.width() * scale), qCeil(area.height() * scale), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(scale, scale);
    painter.translate(-area.topLeft());
    part->paint(&painter, nullptr, nullptr);
    return image;
}

void saveWorkspace(CircuitWorkspace &workspace, const QString &name) {
    const auto path = qEnvironmentVariable("ROBOMOST_TEST_ARTIFACT_DIR");
    if (path.isEmpty()) return;
    check(QDir().mkpath(path), "requested screenshot directory is available");
    settle();
    check(workspace.grab().save(QDir(path).filePath(name)), "the real integrated workspace screenshot is saved");
}

void failureAnimationChecks(CircuitWorkspace &workspace, QGraphicsView *view) {
    context = "paused failure animation";
    const auto id = workspace.addComponent("resistor", {});
    check(!id.isEmpty(), "failure rendering has a real placed part");
    view->resetTransform();
    view->scale(3., 3.);
    view->centerOn(0, -12);
    escape(view);
    auto *part = findItem(view, "circuitPart", id);
    check(part, "failure target is physically present");
    part->setSelected(false);
    settle();
    const auto before = documentData(workspace);
    const auto savedDocument = workspace.document();
    const auto index = workspace.undoStack()->index();
    const auto healthyBounds = part->boundingRect();
    const auto healthyShape = part->shape();
    const auto transform = part->sceneTransform();
    QList<QPointF> pins;
    const auto *definition = ComponentCatalog::find("resistor");
    for (const auto &pin : definition->pins) pins.append(workspace.document().pinPosition({id, pin.id}));
    CircuitResult failed;
    failed.success = true;
    failed.states[id + ":failed"] = 1;
    failed.texts[id + ":failure"] = QString::fromUtf8("Превышена допустимая мощность");
    workspace.applySimulationResult(failed);
    workspace.setSimulationRunning(false);
    settle();
    check(part->data(4).toBool(), "the actual simulation result marks the part as failed");
    check(part->boundingRect().contains(healthyBounds) && part->boundingRect() != healthyBounds,
          "failure expands drawable bounds so flame is not clipped");
    check(part->shape() == healthyShape && part->sceneTransform() == transform,
          "flame keeps the physical hit shape and part transform unchanged");
    const auto area = part->boundingRect().adjusted(-2, -2, 2, 2);
    const auto first = paintPart(part, area);
    QTest::qWait(160);
    const auto second = paintPart(part, area);
    check(first != second, "two actual painted frames differ while the electrical simulation is paused");
    check(part->shape() == healthyShape && documentData(workspace) == before && workspace.undoStack()->index() == index,
          "the independent animation timer never changes hit testing, electrical data or undo history");
    for (int i = 0; i < definition->pins.size(); ++i)
        check(workspace.document().pinPosition({id, definition->pins.at(i).id}) == pins.at(i), "flame animation never moves an electrical terminal");
    for (bool light : { false, true }) {
        studio::Theme::apply(light);
        workspace.setLightTheme(light);
        settle();
        check(documentData(workspace) == before, "both failure themes preserve the exact electrical project");
        saveWorkspace(workspace, light ? "arduino-usability-light.png" : "arduino-usability-dark.png");
    }
    CircuitResult healthy;
    healthy.success = true;
    workspace.applySimulationResult(healthy);
    settle();
    check(!part->data(4).toBool() && part->boundingRect() == healthyBounds && part->shape() == healthyShape,
          "a new healthy simulation result removes the complete flame and restores drawable bounds");
    const auto stopped = paintPart(part, area);
    QTest::qWait(100);
    check(stopped == paintPart(part, area), "the effect stops repainting animated flame after recovery");
    workspace.applySimulationResult(failed);
    QString error;
    check(workspace.setDocument(savedDocument, &error), "resetting the electrical project succeeds");
    settle();
    part = findItem(view, "circuitPart", id);
    check(part && !part->data(4).toBool() && part->boundingRect() == healthyBounds,
          "resetting the project clears the transient failure effect");
    check(documentData(workspace) == before, "failure state never leaks into saved document data");
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    check(temporary.isValid(), "isolated test settings are available");
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("ArduinoUsability");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    studio::Theme::apply(false);
    CircuitWorkspace workspace;
    workspace.resize(1450, 980);
    workspace.show();
    settle();
    auto *view = workspace.findChild<QGraphicsView *>("circuitView");
    auto *catalogue = workspace.findChild<QListWidget *>("componentCards");
    auto *sections = workspace.findChild<QTabWidget *>("arduinoSectionTabs");
    check(view && catalogue && sections, "the live circuit workspace exposes its canvas and catalogue");
    outputChecks(workspace, view);
    sections->setCurrentIndex(1);
    settle();
    catalogueDragChecks(workspace, view, catalogue);
    breadboardDragChecks(workspace, view);
    componentHelpChecks(workspace, view, catalogue);
    failureAnimationChecks(workspace, view);
    qInfo("PASS Arduino usability: %d checks", checks);
    return 0;
}
