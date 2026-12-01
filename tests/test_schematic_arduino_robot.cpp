#include "arduino/CircuitConnectivity.h"
#include "arduino/ComponentCards.h"
#include "arduino/ComponentCatalog.h"
#include "arduino/SchematicDocument.h"
#include "arduino/SchematicDrawing.h"
#include "arduino/SchematicWorkspace.h"
#include "arduino/SketchFiles.h"
#include "arduino/UnoRobotWiring.h"
#include "sim/UnoRobotGeometry.h"
#include "sim/World.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDebug>
#include <QDir>
#include <algorithm>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsView>
#include <QImage>
#include <QJsonDocument>
#include <QLineF>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimer>
#include <QXmlStreamReader>
#include <cmath>
#include <functional>

using namespace studio;
using namespace studio::arduino;

namespace {
void checkSchematicPlacement(const std::function<void(bool, const char *)> &check) {
    SchematicWorkspace workspace(false);
    workspace.resize(900, 600);
    workspace.show();
    QApplication::processEvents();
    auto *catalog = workspace.findChild<QListWidget *>("schematicCatalog");
    auto *paper = workspace.findChild<QGraphicsView *>("schematicPaper");
    auto *help = workspace.findChild<QPushButton *>("schematicCatalogHelp");
    auto *reference = workspace.findChild<QTextBrowser *>("schematicComponentReferenceText");
    if (!catalog || !paper || !help || !reference) {
        check(false, "Schematic exposes a catalogue, a drop destination and component help");
        return;
    }
    QListWidgetItem *card = nullptr;
    for (int row = 0; row < catalog->count(); ++row)
        if (catalog->item(row)->data(Qt::UserRole) == "resistor") card = catalog->item(row);
    if (!card) {
        check(false, "Schematic catalogue contains a resistor");
        return;
    }
    catalog->setCurrentItem(card);
    auto *viewport = paper->viewport();
    const auto center = viewport->rect().center();
    const auto centerGlobal = viewport->mapToGlobal(center);
    QMouseEvent click(QEvent::MouseButtonPress, center, centerGlobal, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &click);
    QMouseEvent clickUp(QEvent::MouseButtonRelease, center, centerGlobal, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &clickUp);
    check(workspace.document().parts.isEmpty(), "Catalogue selection and a canvas click do not place a component");
    help->click();
    check(reference->isVisible() && reference->toPlainText().contains("Ограничивает ток")
          && reference->toPlainText().contains("Подключение"), "Selected component opens its own reference card");
    check(workspace.document().parts.isEmpty(), "Opening component reference leaves the document unchanged");
    paper->scale(1.6, 1.6);
    const auto dropAt = viewport->rect().center() + QPoint(58, 25);
    const auto world = paper->mapToScene(dropAt);
    QMimeData mime;
    mime.setData(componentMime, card->data(Qt::UserRole).toString().toUtf8());
    QDragEnterEvent hover(dropAt, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &hover);
    check(hover.isAccepted() && workspace.document().parts.isEmpty(), "Drag preview accepts a catalogue component without adding it");
    QDragLeaveEvent leave;
    QApplication::sendEvent(viewport, &leave);
    check(workspace.document().parts.isEmpty(), "Cancelled drag adds no component");
    QMimeData unknown;
    unknown.setData(componentMime, "not-a-component");
    QDragEnterEvent unknownDrag(dropAt, Qt::CopyAction, &unknown, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &unknownDrag);
    check(!unknownDrag.isAccepted() && workspace.document().parts.isEmpty(), "Unknown catalogue payload is rejected");
    QDragEnterEvent enter(dropAt, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &enter);
    QDropEvent drop(dropAt, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &drop);
    const auto added = workspace.document();
    check(drop.isAccepted() && added.parts.size() == 1, "Dropping a palette item creates one schematic part");
    if (added.parts.size() == 1) {
        const auto &part = added.parts.first();
        const auto extent = schematicPartSize(part);
        const auto snap = [](double value) { return std::round(value / 10.) * 10.; };
        check(part.type == "resistor" && part.position == QPointF(snap(world.x() - extent.width() / 2),
              snap(world.y() - extent.height() / 2)), "Schematic drop maps position through zoom and centers the symbol on the grid");
    }
    auto *undo = workspace.findChild<QPushButton *>("schematicUndo");
    auto *redo = workspace.findChild<QPushButton *>("schematicRedo");
    undo->click();
    check(workspace.document().parts.isEmpty() && !undo->isEnabled(), "Undo removes exactly one drop");
    redo->click();
    check(workspace.document().toJson() == added.toJson(), "Redo restores the dropped part and its position");

    SchematicWorkspace linked(true);
    linked.resize(850, 600);
    linked.setLinkedDocument(added);
    linked.show();
    QApplication::processEvents();
    auto *linkedPaper = linked.findChild<QGraphicsView *>("schematicPaper");
    auto *linkedReference = linked.findChild<QTextBrowser *>("schematicComponentReferenceText");
    check(!linkedPaper->acceptDrops() && !linkedPaper->viewport()->acceptDrops(), "Linked read-only schematic cannot accept drops");
    if (added.parts.size() == 1) {
        const auto &part = added.parts.first();
        const auto size = schematicPartSize(part);
        const auto point = linkedPaper->mapFromScene(part.position + QPointF(size.width() / 2, size.height() / 2));
        QTimer::singleShot(0, &linked, [&linked] {
            if (auto *menu = linked.findChild<QMenu *>()) {
                if (auto *action = menu->findChild<QAction *>("schematicComponentInfo")) action->trigger();
                menu->close();
            }
        });
        QContextMenuEvent context(QContextMenuEvent::Mouse, point, linkedPaper->viewport()->mapToGlobal(point));
        QApplication::sendEvent(linkedPaper->viewport(), &context);
        check(linkedReference->isVisible() && linkedReference->toPlainText().contains("Ограничивает ток"),
              "An existing component on a read-only schematic offers the same help");
        check(linked.document().toJson() == added.toJson(), "Read-only component help leaves the linked schematic intact");
    }
}

void addCircuitPart(CircuitDocument &circuit, const QString &id, const QString &type, const QPointF &position) {
    const auto *definition = ComponentCatalog::find(type);
    if (!definition) qFatal("Test fixture catalog changed");
    circuit.components.append({id, type, definition->version, position, 0., definition->defaults});
}

bool showsContinuousWire(const SchematicDocument &schematic, const SchematicDrawing &drawing,
                         const SchematicNet &net) {
    if (net.pins.size() < 2) return false;
    const QRectF bounds = drawing.bounds();
    QImage image(bounds.size().toSize() + QSize(2, 2), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    const QColor wire("#740020"), highlight = wire.lighter(138);
    {
        QPainter painter(&image);
        painter.translate(-bounds.topLeft());
        drawing.paint(painter, Qt::transparent, wire, net.id);
    }
    const auto position = [&](const PinRef &pin) { return (drawing.anchor(pin) - bounds.topLeft()).toPoint(); };
    const auto isHighlightedWire = [&](QPoint point) {
        if (!image.rect().contains(point)) return false;
        const auto color = image.pixelColor(point);
        return color.alpha() > 130 && color.red() >= highlight.red() - 7;
    };
    QList<QPoint> pending;
    QSet<QPoint> reached;
    const auto visit = [&](QPoint point) {
        if (!reached.contains(point) && isHighlightedWire(point)) {
            reached.insert(point);
            pending.append(point);
        }
    };
    const auto start = position(net.pins.first());
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y) visit(start + QPoint(x, y));
    for (qsizetype i = 0; i < pending.size(); ++i) {
        const auto point = pending.at(i);
        for (const auto offset : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)})
            visit(point + offset);
    }
    for (const auto &pin : net.pins) {
        const auto target = position(pin);
        bool found = false;
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y) found |= reached.contains(target + QPoint(x, y));
        if (!found || drawing.netFor(pin) != net.id) return false;
    }
    for (const auto &part : schematic.parts) {
        // A routed wire must clear the symbol and the adjacent pin stubs.
        const auto inner = QRectF(part.position, schematicPartSize(part)).adjusted(-14., 5., 14., -5.);
        for (const auto point : reached)
            if (inner.contains(QPointF(point) + bounds.topLeft())) return false;
    }
    return true;
}

bool hasOrthogonalSvgWires(const QString &fileName, const SchematicDrawing &drawing,
                           const QSet<QString> &expectedNets, const QSet<QString> &expectedJunctionNets,
                           bool requireCrossing = false) {
    if (!drawing.exportSvg(fileName)) return false;
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) return false;
    QXmlStreamReader svg(&file);
    QSet<QString> renderedNets, junctionNets;
    QList<QPair<QString, QPointF>> junctions;
    QList<QPair<QString, QLineF>> wires;
    while (!svg.atEnd()) {
        svg.readNext();
        if (!svg.isStartElement() || svg.name() != QLatin1String("path")) continue;
        const auto attributes = svg.attributes();
        const QString net = attributes.value("data-net").toString();
        if (net.isEmpty()) continue;
        const auto tokens = attributes.value("d").toString().split(' ', Qt::SkipEmptyParts);
        if (attributes.value("data-junction") == QLatin1String("true")) {
            if (attributes.value("fill") == QLatin1String("none") || tokens.size() < 3) return false;
            QRectF dot(QPointF(tokens[1].toDouble(), tokens[2].toDouble()), QSizeF());
            for (qsizetype i = 3; i + 1 < tokens.size(); ++i) {
                bool coordinate = false;
                const auto x = tokens[i].toDouble(&coordinate);
                if (!coordinate) continue;
                const auto y = tokens[++i].toDouble();
                dot.setCoords(qMin(dot.left(), x), qMin(dot.top(), y), qMax(dot.right(), x), qMax(dot.bottom(), y));
            }
            junctionNets.insert(net);
            junctions.append({net, dot.center()});
            continue;
        }
        if (tokens.size() % 3 != 0) return false;
        QPointF previous;
        for (qsizetype index = 0; index + 2 < tokens.size(); index += 3) {
            const auto action = tokens[index];
            const QPointF point(tokens[index + 1].toDouble(), tokens[index + 2].toDouble());
            if (action == "L") {
                if (index == 0 || (point.x() != previous.x() && point.y() != previous.y())) return false;
                renderedNets.insert(net);
                wires.append({net, QLineF(previous, point)});
            } else if (action != "M") return false;
            previous = point;
        }
    }
    for (const auto &[net, center] : junctions) {
        for (const auto &[wireNet, line] : wires) {
            const auto bounds = QRectF(line.p1(), line.p2()).normalized().adjusted(-.01, -.01, .01, .01);
            if (wireNet != net && bounds.contains(center)) return false;
        }
    }
    if (svg.hasError() || renderedNets != expectedNets || junctionNets != expectedJunctionNets) return false;
    bool crossing = false;
    for (qsizetype i = 0; i < wires.size(); ++i) {
        const auto &[net, first] = wires[i];
        const auto a = QRectF(first.p1(), first.p2()).normalized();
        for (qsizetype j = i + 1; j < wires.size(); ++j) {
            const auto &[otherNet, second] = wires[j];
            if (net == otherNet) continue;
            const auto b = QRectF(second.p1(), second.p2()).normalized();
            const bool horizontalOverlap = a.height() == 0. && b.height() == 0. && a.y() == b.y() &&
                qMin(a.right(), b.right()) > qMax(a.left(), b.left());
            const bool verticalOverlap = a.width() == 0. && b.width() == 0. && a.x() == b.x() &&
                qMin(a.bottom(), b.bottom()) > qMax(a.top(), b.top());
            if (horizontalOverlap || verticalOverlap) return false;
            crossing |= first.intersects(second) == QLineF::BoundedIntersection;
        }
    }
    return !requireCrossing || crossing;
}
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    int failures = 0;
    const auto check = [&](bool condition, const char *message) {
        if (!condition) { ++failures; qCritical() << message; }
    };
    checkSchematicPlacement(check);
    CircuitDocument circuit;
    for (const auto &entry : QList<QPair<QString,QString>>{{"bb","breadboard-full"}, {"R","resistor"}, {"D","led"}}) {
        const auto *definition = ComponentCatalog::find(entry.second);
        if (!definition) qFatal("Test fixture catalog changed");
        circuit.components.append({entry.first, entry.second, definition->version,
                                  QPointF(0, entry.first == "bb" ? 0. : 1000.), 0., definition->defaults});
    }
    circuit.wires.append({"w1",{"R","a"},{"bb","B2"}, QColor(Qt::red), {}});
    circuit.wires.append({"w2",{"D","p"},{"bb","E2"}, QColor(Qt::red), {}});
    circuit.wires.append({"w3",{"bb","A7"},{"bb","D8"}, QColor(Qt::red), {}});
    const auto schematic = SchematicDocument::fromCircuit(circuit);
    check(schematic.nets.size() == 2, "Breadboard strip and independent jumper both visible");
    check(schematic.nets.size() > 0 && schematic.nets.first().pins.contains({"R","a"}) &&
          schematic.nets.first().pins.contains({"D","p"}), "Internal breadboard strip joins both components");
    const auto *led = ComponentCatalog::find("led");
    if (led && !led->pins.isEmpty()) {
        circuit.components[2].position = circuit.pinPosition({"bb","A2"}) - led->pins.first().position;
        circuit.wires.removeAt(1);
        const auto inserted = SchematicDocument::fromCircuit(circuit);
        check(std::any_of(inserted.nets.cbegin(), inserted.nets.cend(), [](const auto &net) {
            return net.pins.contains({"R","a"}) && net.pins.contains({"D","p"});
        }), "Automatic schematic includes a physically inserted lead");
    }

    CircuitDocument ledCircuit;
    addCircuitPart(ledCircuit, "uno", "arduino-uno", {200., 420.});
    addCircuitPart(ledCircuit, "R", "resistor", {245., 75.});
    addCircuitPart(ledCircuit, "D", "led", {360., 75.});
    ledCircuit.components[1].parameters["resistance"] = 220.;
    ledCircuit.wires = {{"w1", {"uno", "5V"}, {"R", "a"}, Qt::red, {}},
                        {"w2", {"R", "b"}, {"D", "p"}, Qt::red, {}},
                        {"w3", {"D", "n"}, {"uno", "GND"}, Qt::red, {}}};
    const auto ledSchematic = SchematicDocument::fromCircuit(ledCircuit);
    const SchematicDrawing ledDrawing(ledSchematic);
    QTemporaryDir temp;
    check(ledSchematic.nets.size() == 3, "Uno, resistor and LED are on three distinct nets");
    QSet<QString> ledNets;
    for (const auto &net : ledSchematic.nets) {
        ledNets.insert(net.id);
        check(showsContinuousWire(ledSchematic, ledDrawing, net), "Each LED circuit net has a continuous wire around the symbols");
    }
    check(hasOrthogonalSvgWires(temp.filePath("led.svg"), ledDrawing, ledNets, {}),
          "Exported LED circuit has right-angle wires without branch dots");

    addCircuitPart(ledCircuit, "R2", "resistor", {245., 230.});
    ledCircuit.wires.append({"w4", {"uno", "5V"}, {"R2", "a"}, Qt::red, {}});
    ledCircuit.wires.append({"w5", {"R2", "b"}, {"uno", "GND"}, Qt::red, {}});
    const auto branchedSchematic = SchematicDocument::fromCircuit(ledCircuit);
    const auto branches = std::count_if(branchedSchematic.nets.cbegin(), branchedSchematic.nets.cend(),
                                       [](const auto &net) { return net.pins.size() == 3; });
    check(branches == 2, "Power and ground each have a three-terminal branch");
    const SchematicDrawing branchedDrawing(branchedSchematic);
    QSet<QString> branchedNets, junctionNets;
    for (const auto &net : branchedSchematic.nets) {
        branchedNets.insert(net.id);
        if (net.pins.size() == 3) junctionNets.insert(net.id);
        check(showsContinuousWire(branchedSchematic, branchedDrawing, net), "Branches visibly connect every terminal on the same net");
    }
    check(hasOrthogonalSvgWires(temp.filePath("branches.svg"), branchedDrawing, branchedNets, junctionNets),
          "SVG draws dots only at branches of the power and ground wires");

    SchematicDocument crossed;
    const QList<QPointF> resistorPositions{{80., 300.}, {520., 300.}, {200., 140.}, {420., 470.}};
    for (qsizetype i = 0; i < resistorPositions.size(); ++i) {
        const auto id = QString("R%1").arg(i + 1);
        auto part = SchematicDocument::catalogPart("resistor", id);
        part.reference = id;
        part.position = resistorPositions[i];
        crossed.parts.append(part);
    }
    crossed.nets = {{"N1", {}, {{"R1", "b"}, {"R2", "a"}}},
                    {"N2", {}, {{"R3", "b"}, {"R4", "a"}}}};
    const SchematicDrawing crossedDrawing(crossed);
    check(hasOrthogonalSvgWires(temp.filePath("crossed.svg"), crossedDrawing, {"N1", "N2"}, {}, true),
          "Crossing wires from separate nets have no junction dot");

    SchematicDocument manual;
    check(manual.addPart("resistor",{0,0}) && manual.addPart("led",{300,0}), "Manual catalogue parts");
    if (manual.parts.size() == 2) {
        check(manual.connectPins({manual.parts[0].id,"b"},{manual.parts[1].id,"p"}), "Manual wire");
        check(manual.connectPins({manual.parts[0].id,"a"},{manual.parts[1].id,"p"}), "Manual branch uses one net");
        check(manual.nets.size() == 1 && manual.nets[0].pins.size() == 3, "One net with three leads");
        manual.removePart(manual.parts[1].id);
        check(manual.nets.size() == 1 && manual.nets[0].pins.size() == 2, "Deleting a symbol drops only its terminals");
    }

    QString error;
    auto pins = QJsonObject{{"line4","A5"}};
    const auto wiring = SchematicDocument::fromUno(pins);
    check(wiring.nets.size() == 15 && wiring.parts.first().pins.last().id == "A5", "Actual Uno mapping, five channels");
    check(unoPinsHeader(pins).contains("LINE_5 = A5"), "Generated header follows remap");
    check(!normalizeUnoPins(QJsonObject{{"leftEnable","D2"}}, nullptr), "Non-PWM or duplicate rejected");
    const auto file = temp.filePath("wiring.rmschematic");
    SchematicDocument loaded;
    check(wiring.save(file,&error) && SchematicDocument::load(file,&loaded,&error) &&
          wiring.toJson() == loaded.toJson(), "Schematic document round-trip");
    const SchematicDrawing drawing(wiring);
    const auto svg = temp.filePath("wiring.svg"), pdf = temp.filePath("wiring.pdf");
    QSet<QString> robotNets;
    for (const auto &net : wiring.nets) {
        robotNets.insert(net.id);
        check(showsContinuousWire(wiring, drawing, net),
              qPrintable(QString("Robot's %1 wire connects its terminals and clears other pin leads").arg(net.name)));
    }
    check(hasOrthogonalSvgWires(svg, drawing, robotNets, {}),
          "All robot wires export without overlapping separate circuits");
    check(drawing.exportPdf(pdf,&error), "PDF export");
    QFile graphic(svg), page(pdf);
    check(graphic.open(QIODevice::ReadOnly) && graphic.readAll().contains("LINE_5"), "SVG includes pin labels");
    check(page.open(QIODevice::ReadOnly) && page.read(5) == "%PDF-", "Real PDF output");

    circuit.sources = {{"main.ino","void setup() {}\nvoid loop() {}\n"},{"next.ino","int additional() {return 2;}"},
                       {"constants.h","#pragma once\n"}};
    const auto sketch = exportSketch(circuit,temp.path(),&error);
    const QFileInfo output(sketch);
    check(output.isFile() && output.absoluteDir().dirName() == output.completeBaseName() &&
          QFileInfo(output.absoluteDir().filePath("next.ino")).isFile() &&
          QFileInfo(output.absoluteDir().filePath("constants.h")).isFile(), "Export includes all code tabs");
    check(!stageSketch(circuit,temp.filePath("cache"),&error).isEmpty(), "Resolve stored circuit to compiler input");

    World world;
    auto field = World::defaultScene("empty");
    field["robots"] = QJsonArray{};
    check(world.loadScene(field), "Initial empty 2D scene");
    auto cfg = UnoRobotGeometry::configuration(0);
    cfg["arduinoPins"] = pins;
    const int robot = world.addRobot(cfg);
    check(robot >= 0 && world.robotConfig(robot)["arduinoPins"].toObject().value("line4") == "A5", "2D Uno placement");
    const auto sensors = world.arduinoSensors(robot);
    check(sensors["line"].toArray().size() == 5 && sensors["distance"].toDouble() > 0, "2D light and ultrasonic readings");
    const auto start = world.snapshot(robot);
    world.applyArduinoFrame(robot, {45.,45.}, {.8,.7});
    for (int i=0; i<100; ++i) world.step(.005);
    const auto moved = world.snapshot(robot);
    check(moved["x"].toDouble() > start["x"].toDouble() + 30., "AVR motor frame moves the 2D robot");
    check(moved["mechanismAngle"].toDouble() > 10. && moved["unoLiftAngle"].toDouble() > 15., "Both servos move in 2D");
    check(world.loadScene(world.scene()) && world.robotConfig(robot)["arduinoPins"].toObject()["line4"] == "A5",
          "2D field round-trip preserves pin mapping");
    return failures != 0;
}
