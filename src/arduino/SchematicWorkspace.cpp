#include "SchematicWorkspace.h"
#include "../app/Localization.h"

#include "ComponentCards.h"
#include "ComponentCatalog.h"
#include "ComponentReference.h"
#include "SchematicDrawing.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSplitter>
#include <QTextBrowser>
#include <QTimer>
#include <QToolTip>
#include <QUndoStack>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <functional>
#include <algorithm>
#include <cmath>
#include <utility>
#include <QContextMenuEvent>

namespace studio::arduino {
namespace {
class Edit final : public QUndoCommand {
public:
    Edit(SchematicDocument before, SchematicDocument after,
         std::function<void(const SchematicDocument &)> apply, const QString &label)
        : QUndoCommand(label), before(std::move(before)), after(std::move(after)), apply(std::move(apply)) {}
    void undo() override { apply(before); }
    void redo() override { apply(after); }
private:
    SchematicDocument before, after;
    std::function<void(const SchematicDocument &)> apply;
};

class Paper final : public QGraphicsView {
public:
    using QGraphicsView::QGraphicsView;
    std::function<void(QPainter &)> content;
    std::function<void(QPointF, QPoint)> press, context;
    std::function<void(QPointF)> move, release, doubleClick;
    std::function<void(QPointF)> zoomed;
    std::function<QString(QPointF)> tooltip;
    std::function<void()> remove;
    std::function<bool(const QString &, QPointF)> componentPreview, componentDrop;
    std::function<void()> componentLeave;
    bool panning = false, light = false;
    void drawBackground(QPainter *p, const QRectF &rect) override {
        p->fillRect(rect, QColor(light ? "#f7f9f5" : "#1b1b1f"));
        const double step = 20.;
        if (transform().m11() > .32) {
            p->setPen(QPen(QColor(light ? "#dbe1db" : "#44444e"), 0));
            for (double x = std::floor(rect.left() / step) * step; x < rect.right(); x += step)
                for (double y = std::floor(rect.top() / step) * step; y < rect.bottom(); y += step)
                    p->drawPoint(QPointF(x,y));
        }
    }
    void drawForeground(QPainter *p, const QRectF &) override { if (content) content(*p); }
    void wheelEvent(QWheelEvent *event) override {
        const auto pixel = event->pixelDelta();
        const auto angle = event->angleDelta();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const auto cursor = event->position().toPoint();
#else
        const auto cursor = event->pos();
#endif
        if (event->modifiers() & Qt::ControlModifier) {
            zoom(std::pow(1.15, angle.y() ? angle.y() / 120. : pixel.y() / 40.), cursor);
        } else if (!pixel.isNull() || event->phase() != Qt::NoScrollPhase || angle.x()) {
            pan(pixel.isNull() ? angle / 4 : pixel);
        } else {
            zoom(std::pow(1.15, angle.y() / 120.), cursor);
        }
        event->accept();
    }
    bool viewportEvent(QEvent *event) override {
        if (event->type() == QEvent::NativeGesture) {
            const auto *gesture = static_cast<QNativeGestureEvent *>(event);
            if (gesture->gestureType() == Qt::ZoomNativeGesture) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                const auto cursor = gesture->position().toPoint();
#else
                const auto cursor = gesture->localPos().toPoint();
#endif
                zoom(std::exp(gesture->value()), cursor);
                event->accept();
                return true;
            }
        }
        if (event->type() == QEvent::ToolTip && tooltip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            const auto text = tooltip(mapToScene(help->pos()));
            if (text.isEmpty()) QToolTip::hideText();
            else QToolTip::showText(help->globalPos(), text, viewport());
            return true;
        }
        return QGraphicsView::viewportEvent(event);
    }
    bool event(QEvent *event) override {
        if (event->type() == QEvent::ShortcutOverride && removalKey(static_cast<QKeyEvent *>(event))) {
            event->accept();
            return true;
        }
        return QGraphicsView::event(event);
    }
    void keyPressEvent(QKeyEvent *event) override {
        if (removalKey(event)) {
            remove();
            event->accept();
            return;
        }
        QGraphicsView::keyPressEvent(event);
    }
    void mousePressEvent(QMouseEvent *e) override {
        last = e->pos();
        if (e->button() == Qt::MiddleButton) { panning = true; viewport()->setCursor(Qt::ClosedHandCursor); }
        else if (e->button() == Qt::LeftButton && press) press(mapToScene(e->pos()), e->pos());
        e->accept();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (panning) {
            pan(e->pos() - last);
            last = e->pos();
        } else if (move) move(mapToScene(e->pos()));
        e->accept();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() == Qt::MiddleButton) { panning = false; viewport()->unsetCursor(); }
        if (e->button() == Qt::LeftButton && release) release(mapToScene(e->pos()));
        e->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && doubleClick) doubleClick(mapToScene(event->pos()));
        event->accept();
    }
    void contextMenuEvent(QContextMenuEvent *e) override {
        if (context) context(mapToScene(e->pos()), e->globalPos());
        e->accept();
    }
    void dragEnterEvent(QDragEnterEvent *event) override { handleDrag(event, componentPreview); }
    void dragMoveEvent(QDragMoveEvent *event) override { handleDrag(event, componentPreview); }
    void dragLeaveEvent(QDragLeaveEvent *event) override {
        if (componentLeave) componentLeave();
        event->accept();
    }
    void dropEvent(QDropEvent *event) override {
        handleDrag(event, componentDrop);
        if (componentLeave) componentLeave();
    }
private:
    bool removalKey(const QKeyEvent *event) const {
        return remove && !(event->modifiers() & ~Qt::KeypadModifier) &&
            (event->key() == Qt::Key_Backspace || event->key() == Qt::Key_Delete);
    }
    void zoom(double factor, QPoint cursor) {
        const double now = transform().m11();
        const double next = std::clamp(now * factor, .02, 5.);
        if (next == now) return;
        const auto target = mapToScene(cursor);
        const QSizeF size = QSizeF(viewport()->size()) / next;
        const QRectF needed(target - QPointF(cursor) / next, size);
        // Leave enough scroll range to keep the anchored point fixed at every zoom level.
        const double margin = 2. / next;
        const auto required = needed.adjusted(-margin, -margin, margin, margin);
        if (!sceneRect().contains(required)) scene()->setSceneRect(sceneRect().united(required));
        scale(next / now, next / now);
        const auto shift = mapFromScene(target) - cursor;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() + shift.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() + shift.y());
        if (zoomed) zoomed(mapToScene(cursor));
    }
    void pan(QPoint delta) {
        if (delta.isNull()) return;
        const auto visible = mapToScene(viewport()->rect()).boundingRect();
        const auto needed = visible.translated(-QPointF(delta) / transform().m11()).adjusted(-2., -2., 2., 2.);
        if (!sceneRect().contains(needed)) {
            scene()->setSceneRect(sceneRect().united(needed));
            centerOn(visible.center());
        }
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
    }
    void handleDrag(QDropEvent *event, const std::function<bool(const QString &, QPointF)> &action) {
        if (action && event->possibleActions().testFlag(Qt::CopyAction) && event->mimeData()->hasFormat(componentMime)) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const auto position = event->position().toPoint();
#else
            const auto position = event->pos();
#endif
            const auto type = QString::fromUtf8(event->mimeData()->data(componentMime));
            if (action(type, mapToScene(position))) {
                event->setDropAction(Qt::CopyAction);
                event->accept();
                return;
            }
        }
        event->ignore();
    }
    QPoint last;
};

QString chooseSave(QWidget *parent, const QString &title, const QString &file,
                   const QString &type, const QString &suffix) {
    QFileDialog dialog(parent, title, file, type);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(suffix);
    return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
}
}

class SchematicWorkspace::Impl {
public:
    Impl(SchematicWorkspace *owner, bool linked) : q(owner), readOnly(linked) {
        undo.setUndoLimit(80);
        auto *layout = new QVBoxLayout(q);
        layout->setContentsMargins(10,8,10,8);
        auto *bar = new QHBoxLayout;
        layout->addLayout(bar);
        const auto button = [&](const QString &text, const QString &name, const std::function<void()> &run) {
            auto *b = new QPushButton(Localization::text(text), q);
            b->setObjectName(name);
            QObject::connect(b, &QPushButton::clicked, q, run);
            bar->addWidget(b);
            return b;
        };
        if (readOnly) {
            button("Редактировать копию", "schematicEditCopy", [this] { emit q->copyRequested(); });
        } else {
            returnButton = button("Назад к схеме", "schematicReturnToSource", [this] {
                if (!confirmChanges(true)) return;
                auto returnToSource = std::move(returnToLinked);
                putDocument(SchematicDocument{});
                if (returnToSource) returnToSource();
            });
            returnButton->hide();
            button("Новая", "schematicNew", [this] { q->startCopy(SchematicDocument{}); });
            button("Открыть…", "schematicOpen", [this] {
                const auto file = QFileDialog::getOpenFileName(q, studio::Localization::text("Открыть принципиальную схему"), path,
                                                                Localization::text("Схема RoboMost (*.rmschematic)"));
                if (!file.isEmpty()) q->openPath(file);
            });
            button("Сохранить", "schematicSave", [this] { save(false); });
            button("Сохранить как…", "schematicSaveAs", [this] { save(true); });
            const auto undoButton = button("Отменить", "schematicUndo", [this] { undo.undo(); });
            const auto redoButton = button("Повторить", "schematicRedo", [this] { undo.redo(); });
            undoButton->setEnabled(false);
            redoButton->setEnabled(false);
            QObject::connect(&undo, &QUndoStack::canUndoChanged, undoButton, &QPushButton::setEnabled);
            QObject::connect(&undo, &QUndoStack::canRedoChanged, redoButton, &QPushButton::setEnabled);
        }
        bar->addStretch(1);
        button("Вписать", "schematicFit", [this] { fit(); });
        auto *arrangeButton = button("Автокомпоновка", "schematicArrange", [this] { arrange(); });
        arrangeButton->setToolTip(Localization::text("Перестроить расположение элементов и проводов"));
        button("Скачать SVG…", "schematicSvg", [this] { exportDrawing(false); });
        button("Скачать PDF…", "schematicPdf", [this] { exportDrawing(true); });

        auto *splitter = new QSplitter(q);
        layout->addWidget(splitter, 1);
        if (!readOnly) {
            auto *palette = new QWidget(splitter);
            palette->setMinimumWidth(196);
            palette->setMaximumWidth(320);
            auto *paletteLayout = new QVBoxLayout(palette);
            paletteLayout->setContentsMargins(0,4,7,3);
            paletteLayout->addWidget(new QLabel(studio::Localization::text("Компоненты"), palette));
            search = new QLineEdit(palette);
            search->setObjectName("schematicSearch");
            search->setPlaceholderText(studio::Localization::text("Найти компонент…"));
            paletteLayout->addWidget(search);
            categories = new QComboBox(palette);
            categories->addItem(studio::Localization::text("Все категории"), QString());
            QSet<QString> known;
            for (const auto &d : ComponentCatalog::all()) if (d.catalogVisible && !known.contains(d.category)) {
                known.insert(d.category);
                categories->addItem(Localization::text(d.category), d.category);
            }
            paletteLayout->addWidget(categories);
            list = new ComponentCards(palette);
            list->setObjectName("schematicCatalog");
            list->dragFinished = [this] { clearPreview(); };
            paletteLayout->addWidget(list, 1);
            auto *help = new QPushButton(studio::Localization::text("Справка о компоненте"), palette);
            help->setObjectName("schematicCatalogHelp");
            help->setEnabled(false);
            paletteLayout->addWidget(help);
            auto *hint = new QLabel(studio::Localization::text("Перетащи компонент на лист. Щёлкни по выводам для соединения. Двойной щелчок по компоненту открывает свойства."), palette);
            hint->setObjectName("schematicCatalogHint");
            hint->setWordWrap(true);
            paletteLayout->addWidget(hint);
            splitter->addWidget(palette);
            QObject::connect(search, &QLineEdit::textChanged, q, [this] { fillList(); });
            QObject::connect(categories, qOverload<int>(&QComboBox::currentIndexChanged), q, [this] { fillList(); });
            QObject::connect(list, &QListWidget::currentItemChanged, help, [help](QListWidgetItem *item) { help->setEnabled(item != nullptr); });
            QObject::connect(help, &QPushButton::clicked, q, [this] {
                if (const auto *item = list->currentItem()) showReference(item->data(Qt::UserRole).toString());
            });
            QObject::connect(list, &QListWidget::itemActivated, q, [this](QListWidgetItem *item) { showReference(item->data(Qt::UserRole).toString()); });
            fillList();
        }

        scene = new QGraphicsScene(q);
        paper = new Paper(scene, splitter);
        paper->setObjectName("schematicPaper");
        paper->setFocusPolicy(Qt::StrongFocus);
        paper->setMouseTracking(true);
        paper->setTransformationAnchor(QGraphicsView::NoAnchor);
        paper->setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
        paper->content = [this](QPainter &p) { paint(p); };
        paper->press = [this](QPointF point, QPoint local) { press(point, local); };
        paper->move = [this](QPointF point) { move(point); };
        paper->release = [this](QPointF point) { release(point); };
        paper->context = [this](QPointF point, QPoint global) { menu(point, global); };
        paper->tooltip = [this](QPointF point) {
            if (!drawing || !firstPin.componentId.isEmpty() || hasDrag) return QString();
            const auto *current = part(drawing->partAt(point));
            if (!current) return QString();
            QStringList lines{Localization::text(current->label)};
            if (current->symbol != "module") {
                for (const auto &pin : current->pins) {
                    if (current->symbol == "led" && pin.id == "p") lines.append(Localization::text("Анод (+)"));
                    else if (current->symbol == "led" && pin.id == "n") lines.append(Localization::text("Катод (−)"));
                    else if (!pin.label.isEmpty()) lines.append(Localization::text(pin.label));
                }
            }
            lines.removeAll(QString());
            return lines.join('\n');
        };
        paper->zoomed = [this](QPointF point) {
            if (!firstPin.componentId.isEmpty()) pointer = point;
            paper->viewport()->update();
        };
        if (!readOnly) {
            paper->doubleClick = [this](QPointF point) { doubleClick(point); };
            paper->remove = [this] { removeSelection(); };
            paper->setAcceptDrops(true);
            paper->viewport()->setAcceptDrops(true);
            paper->componentPreview = [this](const QString &type, QPointF point) { return updatePreview(type, point); };
            paper->componentDrop = [this](const QString &type, QPointF point) { return dropPart(type, point); };
            paper->componentLeave = [this] { clearPreview(); };
        } else {
            paper->setAcceptDrops(false);
            paper->viewport()->setAcceptDrops(false);
        }
        splitter->addWidget(paper);
        splitter->setStretchFactor(splitter->indexOf(paper), 1);
        if (!readOnly) splitter->setSizes({232, 920});
        referencePanel = new QWidget(splitter);
        referencePanel->setObjectName("schematicComponentReference");
        referencePanel->setMinimumWidth(235);
        auto *referenceLayout = new QVBoxLayout(referencePanel);
        referenceLayout->setContentsMargins(5, 4, 0, 0);
        auto *closeReference = new QPushButton(studio::Localization::text("Закрыть справку"), referencePanel);
        referenceLayout->addWidget(closeReference);
        reference = new QTextBrowser(referencePanel);
        reference->setObjectName("schematicComponentReferenceText");
        reference->setOpenExternalLinks(true);
        referenceLayout->addWidget(reference, 1);
        splitter->addWidget(referencePanel);
        splitter->setStretchFactor(splitter->indexOf(referencePanel), 0);
        referencePanel->hide();
        QObject::connect(closeReference, &QPushButton::clicked, referencePanel, &QWidget::hide);
        status = new QLabel(q);
        status->setObjectName("schematicStatus");
        layout->addWidget(status);

        if (!readOnly) {
            shortcut(QKeySequence::Undo, [this] { undo.undo(); });
            shortcut(QKeySequence::Redo, [this] { undo.redo(); });
            shortcut(QKeySequence(Qt::Key_Escape), [this] { cancel(); });
            QObject::connect(&undo, &QUndoStack::cleanChanged, q, [this] { caption(); });
        }
        redraw();
    }

    SchematicWorkspace *q;
    bool readOnly;
    Paper *paper = nullptr;
    QGraphicsScene *scene = nullptr;
    QLabel *status = nullptr;
    QPushButton *returnButton = nullptr;
    ComponentCards *list = nullptr;
    QLineEdit *search = nullptr;
    QComboBox *categories = nullptr;
    QWidget *referencePanel = nullptr;
    QTextBrowser *reference = nullptr;
    QUndoStack undo;
    std::function<void()> returnToLinked;
    SchematicDocument document;
    QString path;
    std::unique_ptr<SchematicDrawing> drawing;
    QString referenceType, previewType, selectedPart, selectedNet, dragPart;
    SchematicDrawing::RouteHit dragRoutePoint, dragRouteSegment;
    SchematicRoute routeBeforeDrag;
    int selectedRoutePoint = -1;
    std::unique_ptr<SchematicDrawing> preview;
    QPointF previewPosition;
    QSizeF previewSize;
    PinRef firstPin, pressedPin;
    QList<QPointF> pendingPoints;
    QPointF pointer, dragOrigin;
    QPoint pressPosition;
    SchematicDocument beforeDrag;
    bool hasDrag = false;

    void shortcut(const QKeySequence &sequence, const std::function<void()> &action) {
        auto *cmd = new QAction(q);
        cmd->setShortcut(sequence);
        cmd->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        q->addAction(cmd);
        QObject::connect(cmd, &QAction::triggered, q, action);
    }

    void redraw(bool updateRect = true) {
        drawing = std::make_unique<SchematicDrawing>(document);
        if (updateRect) scene->setSceneRect(drawing->bounds().adjusted(-90,-90,90,90));
        paper->viewport()->update();
        caption();
    }

    void fit() {
        paper->resetTransform();
        if (!drawing) return;
        paper->fitInView(drawing->bounds(), Qt::KeepAspectRatio);
        if (paper->transform().m11() > 1.4) paper->scale(1.4 / paper->transform().m11(), 1.4 / paper->transform().m11());
    }

    void arrange() {
        if (document.parts.isEmpty()) return;
        cancel();
        const auto before = document;
        document.arrange();
        for (auto &net : document.nets) net.route = {};
        if (document.toJson() != before.toJson()) {
            if (readOnly) redraw();
            else edit(before, Localization::text("Автокомпоновка"));
        }
        fit();
    }

    void caption() {
        if (!status) return;
        const auto summary = Localization::text("Компоненты: %1 · Цепи: %2").arg(document.parts.size()).arg(document.nets.size());
        const auto modified = !readOnly && !undo.isClean() ? Localization::text(" · Есть изменения") : QString();
        status->setText(summary + modified + studio::Localization::text(" · Колесо — масштаб, средняя кнопка — перемещение"));
    }

    void putDocument(const SchematicDocument &next) {
        document = next;
        path.clear();
        returnToLinked = {};
        if (returnButton) returnButton->hide();
        undo.clear();
        cancel();
        referenceType.clear();
        referencePanel->hide();
        redraw();
        QTimer::singleShot(0, q, [this] { fit(); });
    }

    SchematicPart *part(const QString &id) {
        for (auto &part : document.parts) if (part.id == id) return &part;
        return nullptr;
    }

    SchematicNet *net(const QString &id) {
        for (auto &net : document.nets) if (net.id == id) return &net;
        return nullptr;
    }

    void paint(QPainter &p) {
        if (!drawing) return;
        const auto ink = QColor(paper->light ? "#14262b" : "#ececf0");
        const auto colors = paper->palette();
        const auto accent = (colors.color(QPalette::Base).lightness() >= 128) == paper->light
                                ? colors.color(QPalette::Link)
                                : QColor(paper->light ? "#21685e" : "#c1e86b");
        drawing->paint(p, ink, accent, selectedNet);
        if (auto *current = part(selectedPart)) {
            p.setPen(QPen(accent, 0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(current->position, schematicPartSize(*current)).adjusted(-6,-6,6,6), 5, 5);
        }
        if (!readOnly && firstPin.componentId.isEmpty() && !selectedNet.isEmpty()) {
            const auto route = drawing->routeFor(selectedNet);
            const double radius = 3. / paper->transform().m11();
            p.setPen(QPen(accent, 0));
            for (int i = 0; i < route.points.size(); ++i) {
                const auto &point = route.points[i];
                if (!point.terminal.componentId.isEmpty()) continue;
                p.setBrush(i == selectedRoutePoint ? QBrush(accent) : QBrush(colors.color(QPalette::Base)));
                p.drawEllipse(point.position, radius, radius);
            }
        }
        if (!firstPin.componentId.isEmpty()) {
            const auto start = drawing->anchor(firstPin);
            p.setPen(QPen(accent, 0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            auto from = start;
            auto points = pendingPoints;
            points.append(pointer);
            for (const auto &to : points) {
                const QPointF turn(to.x(), from.y());
                p.drawLine(from, turn);
                p.drawLine(turn, to);
                from = to;
            }
            p.setPen(QPen(accent, 0));
            p.drawEllipse(start, 5, 5);
            for (const auto &waypoint : pendingPoints) p.drawEllipse(waypoint, 3, 3);
        }
        if (preview) {
            p.save();
            p.translate(previewPosition);
            p.setOpacity(.7);
            preview->paint(p, accent, accent);
            p.restore();
        }
    }

    void fillList() {
        list->clear();
        const auto term = search->text().trimmed();
        const auto category = categories->currentData().toString();
        for (const auto &def : ComponentCatalog::all()) {
            if (!def.catalogVisible || def.pins.isEmpty() || (!category.isEmpty() && category != def.category)) continue;
            const auto name = Localization::text(def.name);
            if (!term.isEmpty() && !name.contains(term, Qt::CaseInsensitive) &&
                !def.name.contains(term, Qt::CaseInsensitive) && !def.id.contains(term, Qt::CaseInsensitive)) continue;
            auto *item = new QListWidgetItem(name, list);
            item->setData(Qt::UserRole, def.id);
        }
    }

    void renderReference() {
        if (!referenceType.isEmpty()) reference->setHtml(Localization::html(ComponentReference::helpHtml(referenceType, paper->light)));
    }

    void showReference(const QString &type) {
        if (!ComponentCatalog::find(type)) return;
        referenceType = type;
        renderReference();
        referencePanel->show();
    }

    void clearPreview() {
        if (!preview) return;
        preview.reset();
        previewType.clear();
        paper->viewport()->update();
    }

    bool updatePreview(const QString &type, QPointF point) {
        if (type.isEmpty() || type != previewType) {
            clearPreview();
            const auto *definition = ComponentCatalog::find(type);
            if (!definition || !definition->catalogVisible || definition->pins.isEmpty()) return false;
            SchematicDocument temporary;
            if (!temporary.addPart(type, {})) return false;
            previewSize = schematicPartSize(temporary.parts.first());
            preview = std::make_unique<SchematicDrawing>(temporary);
            previewType = type;
        }
        const auto snap = [](double n) { return std::round(n / 10.) * 10.; };
        previewPosition = {snap(point.x() - previewSize.width() / 2), snap(point.y() - previewSize.height() / 2)};
        paper->viewport()->update();
        return true;
    }

    bool dropPart(const QString &type, QPointF point) {
        if (!updatePreview(type, point)) return false;
        const auto before = document;
        if (!document.addPart(type, previewPosition)) return false;
        const auto chosen = document.parts.last().id;
        edit(before, "Добавление компонента");
        selectedPart = chosen;
        paper->setFocus();
        paper->viewport()->update();
        return true;
    }

    void edit(const SchematicDocument &before, const QString &label) {
        undo.push(new Edit(before, document, [this](const auto &state) {
            document = state;
            cancel();
            redraw();
        }, label));
    }

    double hitRadius(double pixels) const { return pixels / paper->transform().m11(); }

    void clearWirePreview() {
        firstPin = {};
        pressedPin = {};
        pendingPoints.clear();
    }

    bool connectWire(const PinRef &a, const PinRef &b) {
        const auto before = document;
        if (!pendingPoints.isEmpty()) {
            for (const auto &pin : {a, b}) {
                const auto id = drawing->netFor(pin);
                if (auto *current = net(id); current && current->route.isEmpty())
                    current->route = drawing->routeFor(id);
            }
        }
        if (!document.connectPins(a, b)) {
            document = before;
            return false;
        }
        if (!pendingPoints.isEmpty()) {
            for (auto &current : document.nets) {
                if (!current.pins.contains(a)) continue;
                auto &route = current.route;
                if (route.isEmpty()) {
                    route.points.append({drawing->anchor(a), a});
                    for (const auto &pin : current.pins) {
                        if (pin == a) continue;
                        route.segments.append({0, int(route.points.size())});
                        route.points.append({drawing->anchor(pin), pin});
                    }
                }
                const int start = route.terminalIndex(a), end = route.terminalIndex(b);
                auto edge = std::find_if(route.segments.begin(), route.segments.end(), [&](const auto &segment) {
                    return (segment.first == start && segment.second == end) ||
                           (segment.second == start && segment.first == end);
                });
                if (edge != route.segments.end()) {
                    route.segments.erase(edge);
                    int previous = start;
                    for (const auto &point : std::as_const(pendingPoints)) {
                        const int next = int(route.points.size());
                        route.points.append({point, {}});
                        route.segments.append({previous, next});
                        previous = next;
                    }
                    route.segments.append({previous, end});
                }
                break;
            }
        }
        edit(before, "Соединение выводов");
        selectedNet = drawing->netFor(b);
        paper->viewport()->update();
        return true;
    }

    void press(QPointF point, QPoint local) {
        paper->setFocus();
        pressPosition = local;
        const auto hit = drawing->pinAt(point, hitRadius(9.));
        if (!hit.pin.componentId.isEmpty()) {
            selectedPart.clear();
            selectedRoutePoint = -1;
            if (readOnly) selectedNet = drawing->netFor(hit.pin);
            else if (firstPin.componentId.isEmpty()) {
                firstPin = pressedPin = hit.pin;
                pointer = point;
                selectedNet = drawing->netFor(hit.pin);
                status->setText(Localization::text("Щёлкни по второму выводу или добавь угол щелчком по листу. Esc — отмена."));
            } else {
                const auto start = firstPin;
                connectWire(start, hit.pin);
                clearWirePreview();
                caption();
            }
            paper->viewport()->update();
            return;
        }
        const auto pickedPart = drawing->partAt(point);
        if (!firstPin.componentId.isEmpty() && pickedPart.isEmpty()) {
            if (validRoutePoint(point) && pendingPoints.size() < 2048) pendingPoints.append(point);
            pointer = point;
            paper->viewport()->update();
            return;
        }
        clearWirePreview();
        const auto waypoint = drawing->routePointAt(point, hitRadius(6.), selectedNet);
        selectedRoutePoint = -1;
        selectedPart = pickedPart;
        if (!readOnly && selectedPart.isEmpty()) {
            dragRoutePoint = waypoint;
            if (waypoint.index >= 0) selectedRoutePoint = waypoint.index;
            else dragRouteSegment = drawing->routeSegmentAt(point, hitRadius(6.), selectedNet);
            const auto routeNet = waypoint.index >= 0 ? waypoint.net : dragRouteSegment.net;
            if (!routeNet.isEmpty()) {
                selectedNet = routeNet;
                routeBeforeDrag = drawing->routeFor(routeNet);
                dragOrigin = point;
            } else {
                selectedNet = drawing->netAt(point, hitRadius(6.));
            }
        } else {
            selectedNet = selectedPart.isEmpty() ? drawing->netAt(point, hitRadius(6.)) : QString();
        }
        dragPart = readOnly ? QString() : selectedPart;
        if (!dragPart.isEmpty()) dragOrigin = point - part(dragPart)->position;
        paper->viewport()->update();
        caption();
    }

    static bool validRoutePoint(QPointF point) {
        return std::abs(point.x()) < 100000000. && std::abs(point.y()) < 100000000.;
    }

    bool dragged(QPointF point) const {
        return (paper->mapFromScene(point) - pressPosition).manhattanLength() >= QApplication::startDragDistance();
    }

    void beginDrag() {
        if (hasDrag) return;
        beforeDrag = document;
        hasDrag = true;
    }

    void moveRoute(QPointF point) {
        if (!hasDrag && !dragged(point)) return;
        const auto delta = point - dragOrigin;
        auto route = routeBeforeDrag;
        if (dragRoutePoint.index >= 0) {
            const auto moved = dragRoutePoint.point + delta;
            if (!validRoutePoint(moved)) return;
            route.points[dragRoutePoint.index].position = moved;
        } else {
            const int index = dragRouteSegment.index;
            const auto edge = route.segments[index];
            const auto a = route.points[edge.first].position, b = route.points[edge.second].position;
            const bool horizontal = qFuzzyCompare(a.y(), b.y());
            const auto shift = horizontal ? QPointF(0., delta.y()) : QPointF(delta.x(), 0.);
            if (!validRoutePoint(a + shift) || !validRoutePoint(b + shift)) return;
            if (!shift.isNull()) {
                const int start = int(route.points.size());
                route.points.append({a + shift, {}});
                route.points.append({b + shift, {}});
                route.segments[index] = {start, start + 1};
                route.segments.append({edge.first, start});
                route.segments.append({start + 1, edge.second});
            } else if (!hasDrag) return;
        }
        beginDrag();
        if (auto *current = net(selectedNet)) current->route = route;
        redraw(false);
    }

    void move(QPointF point) {
        if (!dragPart.isEmpty()) {
            if (!hasDrag && !dragged(point)) return;
            const auto next = point - dragOrigin;
            if (!validRoutePoint(next)) return;
            beginDrag();
            part(dragPart)->position = next;
            redraw(false);
        } else if (dragRoutePoint.index >= 0 || dragRouteSegment.index >= 0) {
            moveRoute(point);
        } else if (!firstPin.componentId.isEmpty()) {
            const auto hit = drawing->pinAt(point, hitRadius(9.));
            pointer = hit.pin.componentId.isEmpty() ? point : hit.point;
            paper->viewport()->update();
        } else {
            const auto hit = drawing->pinAt(point, hitRadius(6.));
            const auto cursor = hit.pin.componentId.isEmpty() ? Qt::ArrowCursor : Qt::CrossCursor;
            if (paper->viewport()->cursor().shape() != cursor) paper->viewport()->setCursor(cursor);
        }
    }

    void release(QPointF point) {
        const auto pressed = pressedPin;
        pressedPin = {};
        if (!pressed.componentId.isEmpty() && dragged(point)) {
            const auto target = drawing->pinAt(point, hitRadius(10.)).pin;
            const auto sourceNet = drawing->netFor(pressed);
            if (!sourceNet.isEmpty()) {
                const auto before = document;
                if (auto *current = net(sourceNet); current && !current->route.isEmpty())
                    current->route = drawing->routeFor(sourceNet);
                if (document.reconnectPin(pressed, target)) {
                    edit(before, "Переподключение провода");
                    selectedNet = drawing->netFor(target);
                } else {
                    document = before;
                }
                clearWirePreview();
            } else if (!target.componentId.isEmpty() && connectWire(pressed, target)) {
                clearWirePreview();
            }
            caption();
            paper->viewport()->update();
        }
        const bool movingPart = !dragPart.isEmpty();
        const auto wire = selectedNet;
        dragPart.clear();
        dragRoutePoint = {};
        dragRouteSegment = {};
        routeBeforeDrag = {};
        if (hasDrag) {
            hasDrag = false;
            const auto before = std::exchange(beforeDrag, SchematicDocument{});
            if (document.toJson() == before.toJson()) return;
            edit(before, movingPart ? "Перемещение компонента" : "Маршрут провода");
            if (!movingPart) selectedNet = wire;
            paper->viewport()->update();
        }
    }

    void doubleClick(QPointF point) {
        const auto id = drawing->partAt(point);
        if (!id.isEmpty()) {
            cancel();
            selectedPart = id;
            editPart();
            paper->viewport()->update();
        } else if (firstPin.componentId.isEmpty()) {
            addRoutePoint(drawing->routeSegmentAt(point, hitRadius(6.), selectedNet));
        }
    }

    void addRoutePoint(const SchematicDrawing::RouteHit &hit) {
        auto *current = net(hit.net);
        if (!current || hit.index < 0 || !validRoutePoint(hit.point)) return;
        auto route = drawing->routeFor(hit.net);
        const auto edge = route.segments[hit.index];
        if (QLineF(route.points[edge.first].position, hit.point).length() < hitRadius(2.) ||
            QLineF(route.points[edge.second].position, hit.point).length() < hitRadius(2.)) return;
        const auto before = document;
        const int point = int(route.points.size());
        route.points.append({hit.point, {}});
        route.segments[hit.index] = {edge.first, point};
        route.segments.append({point, edge.second});
        current->route = route;
        edit(before, "Маршрут провода");
        selectedNet = hit.net;
        selectedRoutePoint = point;
        paper->viewport()->update();
    }

    bool removableRoutePoint(const SchematicRoute &route, int point) const {
        if (point < 0 || point >= route.points.size() || !route.points[point].terminal.componentId.isEmpty()) return false;
        return std::count_if(route.segments.cbegin(), route.segments.cend(), [point](const auto &segment) {
            return segment.first == point || segment.second == point;
        }) == 2;
    }

    void removeRoutePoint() {
        auto *current = net(selectedNet);
        if (!current) return;
        auto route = drawing->routeFor(selectedNet);
        if (!removableRoutePoint(route, selectedRoutePoint)) return;
        const auto before = document;
        const auto id = selectedNet;
        route.removePoint(selectedRoutePoint);
        current->route = route;
        edit(before, "Маршрут провода");
        selectedNet = id;
        paper->viewport()->update();
    }

    void cancel() {
        if (hasDrag) { document = beforeDrag; hasDrag = false; redraw(); }
        clearPreview();
        clearWirePreview();
        dragPart.clear();
        dragRoutePoint = {};
        dragRouteSegment = {};
        routeBeforeDrag = {};
        selectedPart.clear();
        selectedNet.clear();
        selectedRoutePoint = -1;
        if (paper) { paper->viewport()->unsetCursor(); paper->viewport()->update(); }
        caption();
    }

    void removeSelection() {
        if (!firstPin.componentId.isEmpty()) {
            if (pendingPoints.isEmpty()) cancel();
            else {
                pendingPoints.removeLast();
                paper->viewport()->update();
            }
            return;
        }
        if (selectedRoutePoint >= 0) { removeRoutePoint(); return; }
        const auto before = document;
        if (!selectedPart.isEmpty()) document.removePart(selectedPart);
        else if (!selectedNet.isEmpty()) {
            for (int i = int(document.nets.size()) - 1; i >= 0; --i)
                if (document.nets[i].id == selectedNet) document.nets.removeAt(i);
        } else return;
        edit(before, "Удаление со схемы");
    }

    void menu(QPointF point, QPoint global) {
        if (!firstPin.componentId.isEmpty()) { cancel(); return; }
        const auto hit = drawing->pinAt(point, 9. / paper->transform().m11());
        const auto pickedPart = drawing->partAt(point);
        const auto *picked = part(hit.pin.componentId.isEmpty() ? pickedPart : hit.pin.componentId);
        QMenu menu(q);
        if (picked && ComponentCatalog::find(picked->type)) {
            const auto type = picked->type;
            menu.addAction(studio::Localization::text("Справка о компоненте…"), [this, type] { showReference(type); })->setObjectName("schematicComponentInfo");
        }
        if (readOnly) {
            if (!menu.isEmpty()) menu.exec(global);
            return;
        }
        if (!menu.isEmpty()) menu.addSeparator();
        selectedRoutePoint = -1;
        selectedPart = pickedPart;
        selectedNet = hit.pin.componentId.isEmpty() ? drawing->netAt(point, 5. / paper->transform().m11()) : drawing->netFor(hit.pin);
        if (!selectedNet.isEmpty()) selectedPart.clear();
        if (!selectedNet.isEmpty()) {
            menu.addAction(studio::Localization::text("Название цепи…"), [this] { renameNet(); });
            if (!hit.pin.componentId.isEmpty()) menu.addAction(studio::Localization::text("Отсоединить вывод"), [this, hit] {
                const auto before = document;
                document.disconnectPin(hit.pin);
                edit(before, "Отключение вывода");
            });
            if (hit.pin.componentId.isEmpty()) {
                const auto pointHit = drawing->routePointAt(point, hitRadius(6.), selectedNet);
                selectedRoutePoint = pointHit.index;
                const auto segment = drawing->routeSegmentAt(point, hitRadius(6.), selectedNet);
                if (removableRoutePoint(drawing->routeFor(selectedNet), selectedRoutePoint))
                    menu.addAction(Localization::text("Удалить точку маршрута"), [this] { removeRoutePoint(); });
                else if (segment.net == selectedNet)
                    menu.addAction(Localization::text("Добавить точку маршрута"), [this, segment] { addRoutePoint(segment); });
            }
            if (const auto *current = net(selectedNet); current && !current->route.isEmpty()) {
                menu.addAction(Localization::text("Вернуть автоматическую прокладку"), [this] {
                    auto *current = net(selectedNet);
                    if (!current) return;
                    const auto before = document;
                    current->route = {};
                    edit(before, "Маршрут провода");
                });
            }
            menu.addAction(studio::Localization::text("Удалить цепь"), [this] {
                selectedRoutePoint = -1;
                removeSelection();
            });
        } else if (!selectedPart.isEmpty()) {
            menu.addAction(studio::Localization::text("Обозначение и номинал…"), [this] { editPart(); });
            menu.addAction(studio::Localization::text("Удалить компонент"), [this] { removeSelection(); });
        } else menu.addAction(studio::Localization::text("Название схемы…"), [this] {
            bool ok = false;
            const auto text = QInputDialog::getText(q, studio::Localization::text("Название схемы"), studio::Localization::text("Название"),
                                                    QLineEdit::Normal, document.title, &ok).trimmed().left(160);
            if (ok && !text.isEmpty() && document.title != text) {
                const auto before = document;
                document.title = text;
                edit(before, "Название схемы");
            }
        });
        paper->viewport()->update();
        menu.exec(global);
    }

    void renameNet() {
        for (auto &net : document.nets) if (net.id == selectedNet) {
            bool ok = false;
            const auto name = QInputDialog::getText(q, studio::Localization::text("Название цепи"), studio::Localization::text("Имя цепи"), QLineEdit::Normal,
                                                     net.name.isEmpty() ? net.id : net.name, &ok).trimmed().left(40);
            if (!ok) return;
            const auto caption = name.isEmpty() ? net.id : name;
            for (const auto &other : document.nets) if (other.id != net.id &&
                (other.name.isEmpty() ? other.id : other.name) == caption) {
                QMessageBox::warning(q, studio::Localization::text("Название цепи"), studio::Localization::text("Такое имя уже есть. Для объединения соедини два вывода."));
                return;
            }
            const auto before = document;
            net.name = name == net.id ? QString() : name;
            edit(before, "Название цепи");
            return;
        }
    }

    void editPart() {
        const auto id = selectedPart;
        const auto *current = part(id);
        if (!current) return;
        QDialog dialog(q);
        dialog.setObjectName("schematicComponentProperties");
        dialog.setWindowTitle(studio::Localization::text("Обозначение и номинал"));
        auto *form = new QFormLayout(&dialog);
        auto *reference = new QLineEdit(current->reference, &dialog);
        auto *label = new QLineEdit(current->label, &dialog);
        auto *value = new QLineEdit(current->value, &dialog);
        reference->setMaxLength(18);
        label->setMaxLength(100);
        value->setMaxLength(80);
        form->addRow(studio::Localization::text("Обозначение"), reference);
        form->addRow(studio::Localization::text("Название"), label);
        form->addRow(studio::Localization::text("Номинал или примечание"), value);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec() != QDialog::Accepted) return;
        auto *target = part(id);
        if (!target || (target->reference == reference->text() && target->label == label->text() && target->value == value->text())) return;
        const auto before = document;
        target->reference = reference->text();
        target->label = label->text();
        target->value = value->text();
        edit(before, "Параметры компонента");
    }

    bool save(bool saveAs) {
        const auto destination = saveAs || path.isEmpty() ? chooseSave(q, Localization::text("Сохранить принципиальную схему"),
            path.isEmpty() ? QString("Схема.rmschematic") : path, Localization::text("Схема RoboMost (*.rmschematic)"), "rmschematic") : path;
        if (destination.isEmpty()) return false;
        QString error;
        if (!document.save(destination, &error)) { QMessageBox::warning(q, studio::Localization::text("Сохранение схемы"), error); return false; }
        path = destination;
        undo.setClean();
        return true;
    }

    bool confirmChanges(bool returningToSource = false) {
        if (readOnly || undo.isClean()) return true;
        QMessageBox dialog(QMessageBox::Question, Localization::text("Принципиальная схема"),
            Localization::text(returningToSource ? "Сохранить изменения копии схемы?" : "Сохранить изменения схемы?"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, q);
        dialog.button(QMessageBox::Save)->setText(Localization::text(returningToSource ? "Сохранить копию" : "Сохранить"));
        dialog.button(QMessageBox::Discard)->setText(Localization::text(returningToSource ? "Назад без сохранения" : "Без сохранения"));
        dialog.button(QMessageBox::Cancel)->setText(Localization::text(returningToSource ? "Остаться в редакторе" : "Отмена"));
        const auto result = dialog.exec();
        return result == QMessageBox::Discard || (result == QMessageBox::Save && save(false));
    }

    void exportDrawing(bool pdf) {
        const auto suffix = pdf ? QString("pdf") : QString("svg");
        const auto name = chooseSave(q, Localization::text("Скачать принципиальную схему"), "Схема." + suffix,
            pdf ? QStringLiteral("PDF (*.pdf)") : Localization::text("Векторное изображение SVG (*.svg)"), suffix);
        if (name.isEmpty()) return;
        QString error;
        const bool ok = pdf ? drawing->exportPdf(name, &error) : drawing->exportSvg(name, &error);
        if (!ok) QMessageBox::warning(q, studio::Localization::text("Экспорт схемы"), error);
        else status->setText(studio::Localization::text("Сохранено: ") + name);
    }
};

SchematicWorkspace::SchematicWorkspace(bool readOnly, QWidget *parent)
    : QWidget(parent), d(std::make_unique<Impl>(this, readOnly)) {}
SchematicWorkspace::~SchematicWorkspace() = default;
SchematicDocument SchematicWorkspace::document() const { return d->document; }
void SchematicWorkspace::setLightTheme(bool light) {
    d->paper->viewport()->update();
    if (d->paper->light == light) return;
    d->paper->light = light;
    d->renderReference();
}
void SchematicWorkspace::setLinkedDocument(const SchematicDocument &document) {
    if (!d->readOnly) return;
    const bool first = d->document.parts.isEmpty();
    d->document = document;
    d->redraw();
    if (first) QTimer::singleShot(0, this, [this] { d->fit(); });
}
bool SchematicWorkspace::startCopy(const SchematicDocument &document, std::function<void()> returnToSource) {
    if (d->readOnly || !confirmChanges()) return false;
    d->putDocument(document);
    d->returnToLinked = std::move(returnToSource);
    d->returnButton->setVisible(bool(d->returnToLinked));
    if (!d->returnToLinked && !document.parts.isEmpty()) d->undo.resetClean();
    return true;
}
bool SchematicWorkspace::openPath(const QString &path) {
    if (d->readOnly || !confirmChanges()) return false;
    SchematicDocument document;
    QString error;
    if (!SchematicDocument::load(path, &document, &error)) {
        QMessageBox::warning(this, studio::Localization::text("Открытие схемы"), error);
        return false;
    }
    d->putDocument(document);
    d->path = path;
    return true;
}
bool SchematicWorkspace::saveInteractive(bool saveAs) { return !d->readOnly && d->save(saveAs); }
bool SchematicWorkspace::confirmChanges() { return d->confirmChanges(); }
}
