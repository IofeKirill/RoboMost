#include "AvrCircuitInputs.h"
#include "../app/Localization.h"
#include "CircuitWorkspace.h"
#include "CircuitScope.h"
#include "../app/InstalledComponents.h"
#include "../app/UserPaths.h"
#include "SketchFiles.h"
#include "ComponentCatalog.h"
#include "ComponentCards.h"
#include "ComponentRenderer.h"
#include "ComponentAppearance.h"
#include "CircuitConnectivity.h"
#include "ArduinoToolchain.h"
#include "AvrSimulator.h"
#include "SimulationClock.h"
#include "ComponentInteraction.h"
#include "ArduinoReference.h"
#include "app/NativeCheck.h"
#include "editor/CodeEditor.h"
#include "ui/Theme.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsPathItem>
#include <QImage>
#include <QGraphicsEllipseItem>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHelpEvent>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLineF>
#include <QListWidget>
#include <QMenu>
#include <QSettings>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QSet>
#include <QSplitter>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QToolTip>
#include <QTreeWidget>
#include <QUndoCommand>
#include <QUndoStack>
#include <QUuid>
#include <QVBoxLayout>
#include <QVector>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <functional>

namespace studio { namespace arduino {
namespace {
constexpr auto circuitClipboardMime = "application/x-robomost-circuit-selection";
constexpr qsizetype circuitClipboardLimit = 32 * 1024 * 1024;
QPointF snapped(const QPointF &p) { return {qRound(p.x()/10.0)*10.0, qRound(p.y()/10.0)*10.0}; }
QByteArray encoded(const CircuitDocument &d) { return QJsonDocument(d.toJson()).toJson(QJsonDocument::Compact); }
QString voltageText(double voltage) { return QString::number(voltage, 'g', 5) + QStringLiteral(" В"); }
bool stepperMotor(const QString &type) { return type == "stepper-28byj48" || type == "stepper-nema17"; }
class CompactNumberSpinBox final : public QDoubleSpinBox {
public:
    using QDoubleSpinBox::QDoubleSpinBox;
protected:
    QString textFromValue(double value) const override {
        QString text=QDoubleSpinBox::textFromValue(value);const auto separator=locale().decimalPoint();
        if(text.contains(separator)){while(text.endsWith('0'))text.chop(1);if(text.endsWith(separator))text.chop(1);}
        return text;
    }
};
QString currentText(double amperes) {
    return QString::number(std::abs(amperes)<1?amperes*1000:amperes,'g',5)+
        (std::abs(amperes)<1?QStringLiteral(" мА"):QStringLiteral(" А"));
}
QString resistanceText(double resistance){
    if(!std::isfinite(resistance)||resistance>1e9)return QStringLiteral("Обрыв");
    const double scale=std::abs(resistance)>=1e6?1e6:std::abs(resistance)>=1000?1000:1;
    return QString::number(resistance/scale,'g',5)+(scale==1e6?QStringLiteral(" МОм"):scale==1000?QStringLiteral(" кОм"):QStringLiteral(" Ом"));
}
QIcon boardUploadIcon(bool light){
    QPixmap image(64,64);image.fill(Qt::transparent);QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);
    const QColor line(light?"#1d5269":"#9bdcf2");p.setPen(QPen(line,3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.setBrush(QColor(light?"#d4e8e7":"#245067"));p.drawRoundedRect(QRectF(10,22,39,30),4,4);
    p.setBrush(Qt::NoBrush);for(int x:{17,28,39}){p.drawLine(QPointF(x,17),QPointF(x,22));p.drawLine(QPointF(x,52),QPointF(x,57));}
    p.setPen(QPen(light?QColor("#168455"):QColor("#62e0a4"),5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p.drawLine(QPointF(46,45),QPointF(46,7));p.drawLine(QPointF(46,7),QPointF(36,17));p.drawLine(QPointF(46,7),QPointF(56,17));
    return QIcon(image);
}
QIcon modelControlIcon(bool stop,bool light){
    QIcon icon;
    for(const auto mode:{QIcon::Normal,QIcon::Disabled}){
        QPixmap image(64,64);image.fill(Qt::transparent);QPainter p(&image);p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
        p.setBrush(mode==QIcon::Disabled?QColor(light?"#8a9894":"#91a4b0"):stop?QColor(light?"#b73e40":"#ff9090"):QColor(light?"#12834d":"#6ce2aa"));
        if(stop)p.drawRoundedRect(QRectF(14,14,36,36),3,3);
        else {QPainterPath path;path.moveTo(19,10);path.lineTo(52,32);path.lineTo(19,54);path.closeSubpath();p.drawPath(path);}
        p.end();icon.addPixmap(image,mode);
    }
    return icon;
}
QString pinDescription(const ComponentDefinition *definition,const PinDefinition &pin) {
    if(!definition||definition->model=="breadboard")return {};
    QString label=pin.label.isEmpty()?pin.id:pin.label;
    if(definition->model=="arduino"){
        if(pin.id.startsWith('D'))label+=QStringLiteral(" — цифровой вход / выход");
        else if(pin.id.size()>1&&pin.id.startsWith('A')&&pin.id.at(1).isDigit()&&pin.id.mid(1).toInt()<16)label+=QStringLiteral(" — аналоговый вход");
        else if(pin.id.startsWith("GND"))label+=QStringLiteral(" — общий провод (−)");
        else if(pin.id=="5V"||pin.id=="3V3"||pin.id=="3.3V")label+=QStringLiteral(" — питание (+)");
        else if(pin.id=="VIN")label+=QStringLiteral(" — вход питания");
        else if(pin.id=="RESET")label+=QStringLiteral(" — сброс платы");
        else if(pin.id=="AREF")label+=QStringLiteral(" — опорное напряжение");
    }else if(definition->model=="led"||definition->model=="diode"||definition->model=="zener"){
        if(pin.id=="p")label=QStringLiteral("Анод (+)");
        else if(pin.id=="n")label=QStringLiteral("Катод (−)");
    }else if(definition->model=="potentiometer"){
        if(pin.id=="w")label=QStringLiteral("Средний вывод — движок");
        else label=pin.id=="a"?QStringLiteral("Крайний вывод 1"):QStringLiteral("Крайний вывод 3");
    }else if(definition->id.startsWith("stepper-driver-")){
        if(pin.id=="STEP")label+=QStringLiteral(" — импульсы шагов");
        else if(pin.id=="DIR")label+=QStringLiteral(" — направление вращения");
        else if(pin.id=="EN"||pin.id=="ENABLE")label+=QStringLiteral(" — разрешение: низкий уровень включает выходы");
        else if(pin.id=="SLEEP")label+=QStringLiteral(" — сон: высокий уровень разрешает работу");
        else if(pin.id=="RESET")label+=QStringLiteral(" — сброс: высокий уровень разрешает работу");
        else if(pin.id.startsWith("GND"))label+=QStringLiteral(" — общий провод (−)");
        else if(pin.id=="VMOT"||pin.id=="VM")label+=QStringLiteral(" — питание двигателя (+)");
        else if(pin.id=="VDD"||pin.id=="VIO")label+=QStringLiteral(" — питание логики (+)");
        else if(pin.id.startsWith("IN"))label+=QStringLiteral(" — вход управления обмоткой");
        else if(pin.id.startsWith("MS")||pin.id.startsWith("MODE"))label+=QStringLiteral(" — выбор микрошага");
    }
    return Localization::text(definition->name) + "\n" + Localization::text(label);
}
class DiagramView final : public QGraphicsView {
public:
    explicit DiagramView(QGraphicsScene *scene, QWidget *parent) : QGraphicsView(scene,parent) {
        setObjectName("circuitView");
        setRenderHint(QPainter::Antialiasing);
        setDragMode(QGraphicsView::RubberBandDrag);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setResizeAnchor(QGraphicsView::AnchorViewCenter);
        setSceneRect(-2500,-1800,5000,3600);
        setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
        setMouseTracking(true); viewport()->setMouseTracking(true);
        setAcceptDrops(true);viewport()->setAcceptDrops(true);
    }
    bool light = false;
    std::function<void(QPointF)> emptyDoubleClick;
    std::function<bool(const QPointF &)> sceneDoubleClick;
    std::function<bool(QPointF,Qt::MouseButton)> scenePress;
    std::function<bool(QPointF,Qt::KeyboardModifiers)> cursorMoved;
    std::function<bool(QPointF,Qt::MouseButton)> sceneRelease;
    std::function<void()> viewChanged;
    std::function<bool(const QString&,QPointF)> componentDropped;
    std::function<void(const QString&,QPointF)> componentDragged;
    std::function<void()> componentDragLeft;
    std::function<bool(QPointF,const QPoint&)> contextRequested;
    std::function<bool(QPointF,QString*)> pinTooltip;
    void cancelPendingFit(){fitPending_=false;}
    void fitContent(const QRectF &bounds){
        if(bounds.isEmpty()||!std::isfinite(bounds.width())||!std::isfinite(bounds.height()))return;
        fitBounds_=bounds;fitPending_=true;applyPendingFit();
    }
protected:
    void showEvent(QShowEvent *event) override {
        QGraphicsView::showEvent(event);
        QTimer::singleShot(0,this,[this]{applyPendingFit();});
    }
    void resizeEvent(QResizeEvent *event) override {
        QGraphicsView::resizeEvent(event);
        if(fitPending_)QTimer::singleShot(0,this,[this]{applyPendingFit();});
    }
    bool viewportEvent(QEvent *event) override {
        if(event->type()==QEvent::ToolTip&&pinTooltip){
            auto *help=static_cast<QHelpEvent*>(event);QString tooltip;
            if(pinTooltip(mapToScene(help->pos()),&tooltip)){
                if(tooltip.isEmpty())QToolTip::hideText();else QToolTip::showText(help->globalPos(),tooltip,viewport());
                event->accept();return true;
            }
        }
        return QGraphicsView::viewportEvent(event);
    }
    void dragEnterEvent(QDragEnterEvent *event) override {
        if(event->mimeData()->hasFormat(componentMime)){if(componentDragged)componentDragged(QString::fromUtf8(event->mimeData()->data(componentMime)),mapToScene(event->pos()));event->setDropAction(Qt::CopyAction);event->accept();return;}
        event->ignore();
    }
    void dragMoveEvent(QDragMoveEvent *event) override {
        if(event->mimeData()->hasFormat(componentMime)){if(componentDragged)componentDragged(QString::fromUtf8(event->mimeData()->data(componentMime)),mapToScene(event->pos()));event->setDropAction(Qt::CopyAction);event->accept();return;}
        event->ignore();
    }
    void dragLeaveEvent(QDragLeaveEvent *event) override {if(componentDragLeft)componentDragLeft();event->accept();}
    void dropEvent(QDropEvent *event) override {
        if(componentDragLeft)componentDragLeft();
        if(event->mimeData()->hasFormat(componentMime)&&componentDropped){
            const auto type=QString::fromUtf8(event->mimeData()->data(componentMime));
            if(componentDropped(type,mapToScene(event->pos()))){event->setDropAction(Qt::CopyAction);event->accept();return;}
        }
        event->ignore();
    }
    void contextMenuEvent(QContextMenuEvent *event) override {
        if(suppressContext_){suppressContext_=false;event->accept();return;}
        if(contextRequested&&contextRequested(mapToScene(event->pos()),event->globalPos())){event->accept();return;}
        QGraphicsView::contextMenuEvent(event);
    }
    void drawBackground(QPainter *p, const QRectF &r) override {
        p->fillRect(r, QColor(light ? "#edf0e9" : "#1b1b1f"));
        p->setPen(QPen(QColor(light ? "#c8d0c5" : "#44444e"),0));
        const int left = int(std::floor(r.left()/10))*10;
        const int top = int(std::floor(r.top()/10))*10;
        if (transform().m11() > .45) {
            for (int x=left; x<r.right(); x+=10)
                for (int y=top; y<r.bottom(); y+=10) p->drawPoint(QPointF(x,y));
        }
    }
    void wheelEvent(QWheelEvent *event) override {
        const int delta = event->angleDelta().y() ? event->angleDelta().y() : event->pixelDelta().y();
        if (!delta) {
            event->ignore();
            return;
        }
        cancelPendingFit();
        const auto previousAnchor = transformationAnchor();
        setTransformationAnchor(QGraphicsView::NoAnchor);
        double current = transform().m11();
        if (!std::isfinite(current) || current <= 0) {
            resetTransform();
            current = 1.;
        }
        const double target = qBound(.15, current * (delta > 0 ? 1.15 : 1. / 1.15), 6.);
        if (target != current) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
            const auto cursor = event->position().toPoint();
#else
            const auto cursor = event->pos();
#endif
            // Routing consumes mouse moves before QGraphicsView can update its zoom anchor.
            const auto anchor = mapToScene(cursor);
            const auto origin = anchor - QPointF(cursor) / target;
            const auto margin = 2. / target;
            const auto visible = QRectF(origin, QSizeF(viewport()->size()) / target)
                                     .adjusted(-margin, -margin, margin, margin);
            if (!sceneRect().contains(visible)) setSceneRect(sceneRect().united(visible));

            scale(target / current, target / current);
            const auto shift = mapFromScene(anchor) - cursor;
            horizontalScrollBar()->setValue(horizontalScrollBar()->value() + shift.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value() + shift.y());
        }
        setTransformationAnchor(previousAnchor);
        if (viewChanged) viewChanged();
        event->accept();
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()==Qt::MiddleButton) {
            panning_=true; pan_=e->pos(); setCursor(Qt::ClosedHandCursor); e->accept(); return;
        }
        if(scenePress&&scenePress(mapToScene(e->pos()),e->button())){consumedPress_=e->button();if(e->button()==Qt::RightButton)suppressContext_=true;e->accept();return;}
        QGraphicsView::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(panning_) {
            const auto delta=e->pos()-pan_; pan_=e->pos();
            horizontalScrollBar()->setValue(horizontalScrollBar()->value()-delta.x());
            verticalScrollBar()->setValue(verticalScrollBar()->value()-delta.y()); if(viewChanged)viewChanged();e->accept(); return;
        }
        // Hover still updates the pin highlight. Only a drag can move
        // the selected item and require repositioning the floating panels.
        const bool dragging=e->buttons()!=Qt::NoButton;
        if(cursorMoved&&cursorMoved(mapToScene(e->pos()),e->modifiers())){if(dragging&&viewChanged)viewChanged();e->accept();return;}
        QGraphicsView::mouseMoveEvent(e);
        if(dragging&&viewChanged)viewChanged();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()==Qt::MiddleButton&&panning_) {panning_=false;unsetCursor();e->accept();return;}
        const bool consumed=consumedPress_==e->button();if(consumed)consumedPress_=Qt::NoButton;
        if((sceneRelease&&sceneRelease(mapToScene(e->pos()),e->button()))||consumed){e->accept();return;}
        QGraphicsView::mouseReleaseEvent(e);
        if(viewChanged)viewChanged();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        const auto position = mapToScene(e->pos());
        if (e->button() == Qt::LeftButton && sceneDoubleClick && sceneDoubleClick(position)) {
            consumedPress_ = e->button(); e->accept(); return;
        }
        if(scenePress&&scenePress(position,e->button())){consumedPress_=e->button();e->accept();return;}
        if(e->button()==Qt::LeftButton&&!itemAt(e->pos())&&emptyDoubleClick) {emptyDoubleClick(position);e->accept();return;}
        QGraphicsView::mouseDoubleClickEvent(e);
    }
private:
    bool suppressContext_=false;
    void applyPendingFit(){
        // A hidden tab has no usable viewport yet. Fit only after its layout
        // is visible, and use the same bounds as wheel zoom so recovery works.
        if(!fitPending_||!isVisible()||viewport()->width()<64||viewport()->height()<64)return;
        const double target=qBound(.15,qMin((viewport()->width()-16.0)/fitBounds_.width(),
                                           (viewport()->height()-16.0)/fitBounds_.height()),6.0);
        fitPending_=false;resetTransform();scale(target,target);centerOn(fitBounds_.center());
        if(viewChanged)viewChanged();
    }
    QRectF fitBounds_;
    bool fitPending_=false;
    bool panning_=false;
    Qt::MouseButton consumedPress_=Qt::NoButton;
    QPoint pan_;
};

class PinItem final : public QGraphicsEllipseItem {
public:
    PinItem(const PinRef &ref,const QString &label,QPointF position,QGraphicsItem *parent,
            std::function<void(PinRef)> clicked)
        :QGraphicsEllipseItem(-3.8,-3.8,7.6,7.6,parent),ref_(ref),label_(label),clicked_(std::move(clicked)) {
        setPos(position);setZValue(8);setCursor(Qt::CrossCursor);setAcceptedMouseButtons(Qt::LeftButton);
        setToolTip(label.isEmpty()?QString():label+studio::Localization::text("\nЩелчок начинает или завершает провод"));
        setData(0,QStringLiteral("circuitPin"));setData(1,ref.key());
    }
    const PinRef &ref() const{return ref_;}
    QString label() const{return label_;}
    void indicate(bool connected,bool highlighted,bool endpoint,bool light){
        if(data(2).isValid() && connected_==connected && highlighted_==highlighted &&
           endpoint_==endpoint && light_==light)return;
        connected_=connected;highlighted_=highlighted;endpoint_=endpoint;light_=light;
        setData(2,highlighted);setData(3,connected);update();
    }
    void paint(QPainter *p,const QStyleOptionGraphicsItem *,QWidget *) override {
        if(!connected_&&!highlighted_&&!endpoint_)return;
        const QColor color=endpoint_?QColor(light_?"#cf7027":"#ffd268"):QColor(light_?"#078954":"#67e7aa");
        p->setPen(QPen(color,highlighted_||endpoint_?1.8:1.2));
        p->setBrush(highlighted_||endpoint_?QColor(color.red(),color.green(),color.blue(),65):Qt::NoBrush);
        p->drawEllipse(QPointF(),highlighted_||endpoint_?3.6:2.5,highlighted_||endpoint_?3.6:2.5);
    }
protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *e) override{clicked_(ref_);e->accept();}
private:
    PinRef ref_;
    QString label_;
    std::function<void(PinRef)> clicked_;
    bool connected_=false,highlighted_=false,endpoint_=false,light_=false;
};

class PartItem final : public QGraphicsItem {
public:
    PartItem(const CircuitComponent &component,const ComponentDefinition *def,
             std::function<void(PinRef)> pinClicked,std::function<void()> begin,
             std::function<void(QString,QPointF)> moved,std::function<void()> end,
             std::function<QPointF(QString,QPointF)> placement)
        :id(component.id),type(component.typeId),definition(def),parameters(component.parameters),
         begin_(std::move(begin)),end_(std::move(end)),moved_(std::move(moved)),placement_(std::move(placement)) {
        setFlags(ItemIsSelectable|ItemIsMovable|ItemSendsGeometryChanges);
        setZValue(definition&&definition->model=="breadboard"?0:3);
        setPos(component.position);setRotation(component.rotation);
        setData(0,QStringLiteral("circuitPart"));setData(1,id);
        if (type == QLatin1String(wireJunctionType)) {
            // Rubber-band selection still carries junctions when duplicating a circuit.
            setFlags(ItemIsSelectable | ItemSendsGeometryChanges); setZValue(12);
            bounds_ = QRectF(-5, -5, 10, 10);
            body_.addEllipse(bounds_);
            const auto &pin = definition->pins.first();
            new PinItem({id, pin.id}, pinDescription(definition, pin), pin.position, this, pinClicked);
            return;
        }
        body_=ComponentAppearance::shape(type);
        if(definition){QPainterPathStroker leadStroke;leadStroke.setWidth(2.4);leadStroke.setCapStyle(Qt::RoundCap);body_=body_.united(leadStroke.createStroke(ComponentAppearance::leadExtensions(type,definition->pins)));}
        bounds_=ComponentAppearance::visualBounds(type);
        if(body_.isEmpty()){
            QRectF pins;
            if(definition)for(const auto &pin:definition->pins)pins=pins.isNull()?QRectF(pin.position,QSizeF(.1,.1)):pins.united(QRectF(pin.position,QSizeF(.1,.1)));
            bounds_=pins.adjusted(-5,-10,5,10);
            body_.addRoundedRect(bounds_,3,3);
        }
        if(definition)controls=ComponentInteraction::controls(*definition,parameters);
        for(const auto &control:controls)if(control.overlay){bounds_=bounds_.united(control.rect);QPainterPath hit;hit.addRect(QRectF(control.rect.left(),control.rect.bottom()-14,control.rect.width(),14));controlShape_=controlShape_.united(hit);}
        bounds_=bounds_.united(body_.boundingRect()).adjusted(-3,-3,3,3);
        if(definition&&definition->model=="led"){const double glow=ComponentAppearance::bounds(type).width()*.55;bounds_=bounds_.adjusted(-glow,-glow,glow,glow);}
        setToolTip(definition ? Localization::text(definition->name) + "\n" + Localization::text(definition->status) : type);
        if(definition)for(const auto &pin:definition->pins)new PinItem({id,pin.id},pinDescription(definition,pin),pin.position,this,pinClicked);
    }
    QRectF boundingRect() const override{return runtimeValues.value("_failed").toBool()?bounds_.united(componentFailureBounds(type)):bounds_;}
    void setRuntimeValues(const QJsonObject &values){
        if(runtimeValues.value("_failed").toBool()!=values.value("_failed").toBool())prepareGeometryChange();
        runtimeValues=values;update();
    }
    double movingPose() const{return runtimeValues.value(stepperMotor(type)?"_shaftAngleDegrees":"_servoAngleDegrees").toDouble(brightness);}
    QPainterPath shape() const override{return body_.united(ComponentAppearance::movingShape(type,movingPose())).united(controlShape_);}
    QPainterPath bodyShape() const{return body_;}
    void paint(QPainter *p,const QStyleOptionGraphicsItem *,QWidget *) override {
        if (type == QLatin1String(wireJunctionType)) {
            p->setPen(QPen(light ? QColor("#ffffff") : QColor("#25282d"), 1.2));
            p->setBrush(light ? QColor("#1b242e") : QColor("#ecf0f4"));
            p->drawEllipse(QPointF(), 3.8, 3.8);
            return;
        }
        QJsonObject displayed=parameters;for(auto it=runtimeValues.begin();it!=runtimeValues.end();++it)displayed.insert(it.key(),it.value());
        drawComponent(p,definition,displayed,ComponentAppearance::bounds(type).isEmpty()?bounds_:ComponentAppearance::bounds(type),light,brightness,false);
        ComponentInteraction::drawControls(p,controls,parameters,light);
        if (scopeIndex >= 0) {
            const QRectF badge(bounds_.left() + 4, bounds_.top() + 4, 17, 13);
            const auto color = scopeProbeColor(scopeIndex, light);
            p->save();
            p->setPen(Qt::NoPen);
            p->setBrush(color);
            p->drawRoundedRect(badge, 3, 3);
            QFont label = p->font();
            label.setPixelSize(9);
            label.setBold(true);
            p->setFont(label);
            p->setPen(color.lightness() > 128 ? Qt::black : Qt::white);
            p->drawText(badge, Qt::AlignCenter, QString::number(scopeIndex + 1));
            p->restore();
        }
        if(isSelected()){
            p->setPen(QPen(Theme::accent(),1.1,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);p->drawPath(body_.united(ComponentAppearance::movingShape(type,movingPose())));
        }
    }
    QString id,type;
    const ComponentDefinition *definition;
    QJsonObject parameters;
    QJsonObject runtimeValues;
    QList<ComponentControl> controls;
    bool light=false;
    double brightness=0;
    int scopeIndex = -1;
protected:
    QVariant itemChange(GraphicsItemChange change,const QVariant &value) override {
        if(change==ItemPositionChange&&scene())return placement_?placement_(id,value.toPointF()):snapped(value.toPointF());
        if(change==ItemPositionHasChanged&&scene()&&moved_)moved_(id,pos());
        return QGraphicsItem::itemChange(change,value);
    }
    void mousePressEvent(QGraphicsSceneMouseEvent *e) override{if(e->button()==Qt::LeftButton)begin_();QGraphicsItem::mousePressEvent(e);}
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *e) override{QGraphicsItem::mouseReleaseEvent(e);end_();}
private:
    QRectF bounds_;
    QPainterPath body_;
    QPainterPath controlShape_;
    std::function<void()> begin_,end_;
    std::function<void(QString,QPointF)> moved_;
    std::function<QPointF(QString,QPointF)> placement_;
};

class WaypointItem final : public QGraphicsEllipseItem {
public:
    WaypointItem(QPointF point,QGraphicsItem *parent,std::function<void()> begin,
                 std::function<void(QPointF)> moved,std::function<void()> end)
        :QGraphicsEllipseItem(-4,-4,8,8,parent),begin_(std::move(begin)),moved_(std::move(moved)),end_(std::move(end)) {
        setPos(point);setBrush(QColor("#64bdf5"));setPen(QPen(QColor("#20312d"),1));
        setFlags(ItemIsMovable|ItemSendsGeometryChanges);setCursor(Qt::SizeAllCursor);setZValue(8);
    }
protected:
    QVariant itemChange(GraphicsItemChange change,const QVariant &v) override {
        if(change==ItemPositionChange&&scene())return snapped(v.toPointF());
        if(change==ItemPositionHasChanged&&scene()&&moved_)moved_(pos());
        return QGraphicsEllipseItem::itemChange(change,v);
    }
    void mousePressEvent(QGraphicsSceneMouseEvent *e) override {begin_();QGraphicsEllipseItem::mousePressEvent(e);}
    void mouseReleaseEvent(QGraphicsSceneMouseEvent *e) override {QGraphicsEllipseItem::mouseReleaseEvent(e);end_();}
private:
    std::function<void()> begin_,end_;
    std::function<void(QPointF)> moved_;
};

class RotationHandle final : public QGraphicsItem {
public:
    explicit RotationHandle(){setZValue(90);setCursor(Qt::CrossCursor);setToolTip(studio::Localization::text("Перетащи стрелку, чтобы повернуть деталь. Ctrl — шаг 45°, Shift — 90°."));setData(0,QStringLiteral("circuitRotationHandle"));}
    QRectF boundingRect() const override{return {-12,-12,24,24};}
    QPainterPath shape() const override{QPainterPath path;path.addEllipse(boundingRect());return path;}
    void paint(QPainter *p,const QStyleOptionGraphicsItem*,QWidget*) override{
        p->setRenderHint(QPainter::Antialiasing);const QColor ink(light?"#125e80":"#a6e9ff");
        p->setPen(QPen(ink,1.3));p->setBrush(QColor(light?"#f2f9fc":"#17344b"));p->drawEllipse(QPointF(),10.5,10.5);
        p->setBrush(Qt::NoBrush);p->setPen(QPen(ink,1.8,Qt::SolidLine,Qt::RoundCap));p->drawArc(QRectF(-6,-6,12,12),30*16,285*16);
        QPainterPath arrow;arrow.moveTo(5.5,-5.4);arrow.lineTo(6.8,-1.2);arrow.lineTo(2.5,-2.2);p->setBrush(ink);p->drawPath(arrow);
    }
    bool light=false;
};

class WireItem final : public QGraphicsItem {
public:
    explicit WireItem(QString wireId):id(std::move(wireId)) {
        setFlags(ItemIsSelectable);setZValue(10);setToolTip(studio::Localization::text("Провод: двойной щелчок добавляет точку маршрута"));
        setData(0,QStringLiteral("circuitWire"));setData(1,id);
    }
    QRectF boundingRect() const override {return path.boundingRect().adjusted(-8,-8,8,8);}
    QPainterPath shape() const override {QPainterPathStroker s;s.setWidth(12);return s.createStroke(path);}
    void setPath(const QPainterPath &p) {prepareGeometryChange();path=p;update();}
    void paint(QPainter *p,const QStyleOptionGraphicsItem *,QWidget *) override {
        p->setBrush(Qt::NoBrush);
        const QColor visibleColor=failed?QColor("#292725"):color;
        p->setPen(QPen(light?QColor("#ffffff"):QColor("#92a0ad"),5.5,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p->drawPath(path);
        p->setPen(QPen(visibleColor,3,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));p->drawPath(path);
        if(path.elementCount()){
            p->save();
            p->setPen(QPen(light?QColor("#ffffff"):QColor("#d2e1ed"),1));p->setBrush(visibleColor);
            const double radius = isSelected() ? 4.5 : 2.6;
            const auto first=path.elementAt(0);p->drawEllipse(QPointF(first.x,first.y),radius,radius);
            p->drawEllipse(path.currentPosition(),radius,radius);
            p->restore();
        }
        if(failed&&!path.isEmpty()){const auto burn=path.pointAtPercent(.5);p->setPen(QPen(QColor("#f19b36"),2,Qt::SolidLine,Qt::RoundCap));p->drawLine(burn+QPointF(-4,-4),burn+QPointF(4,4));p->drawLine(burn+QPointF(-4,4),burn+QPointF(4,-4));}
        if(isSelected()) {p->setBrush(Qt::NoBrush);p->setPen(QPen(Theme::accent(),1,Qt::DashLine));p->drawPath(path);}
    }
    QString id;
    QColor color;
    bool failed=false;
    QString failureReason;
    bool light=false;
    QPainterPath path;
};

struct WireHit {
    QString id;
    int segment = -1;
    QPointF pos;
};

enum class WireDragMode { None, Segment, From, To };

struct WireDrag {
    QString id;
    QPointF start;
    int segment = -1;
    WireDragMode mode = WireDragMode::None;
    bool active = false;
};

QPainterPath wirePath(const QList<QPointF> &points) {
    QPainterPath path;
    if (points.isEmpty()) return path;
    path.moveTo(points.first());
    for (int i = 1; i < points.size(); ++i) path.lineTo(points[i]);
    return path;
}

struct GraphState {QList<CircuitComponent> components;QList<CircuitWire> wires;};
class GraphCommand final : public QUndoCommand {
public:
    GraphCommand(GraphState before,GraphState after,std::function<void(const GraphState &)> apply,const QString &title)
        :QUndoCommand(title),before_(std::move(before)),after_(std::move(after)),apply_(std::move(apply)) {}
    void undo() override {apply_(before_);}
    void redo() override {if(first_){first_=false;return;}apply_(after_);}
private:
    GraphState before_,after_;
    std::function<void(const GraphState &)> apply_;
    bool first_=true;
};
} // namespace

class CircuitWorkspace::Impl {
public:
    explicit Impl(CircuitWorkspace *owner):q(owner),undo(new QUndoStack(owner)),tool(new ArduinoToolchain(owner)),avr(new AvrSimulator(owner)){}
    CircuitWorkspace *q;
    CircuitDocument doc;
    CircuitSolver solver;
    QUndoStack *undo;
    ArduinoToolchain *tool;
    AvrSimulator *avr;
    QGraphicsScene *scene=nullptr;
    DiagramView *view=nullptr;
    QListWidget *catalog=nullptr;
    QComboBox *category=nullptr;
    QTabWidget *workspaceTabs=nullptr;
    QWidget *schemePage=nullptr;
    QWidget *codePage=nullptr,*runControls=nullptr;
    RotationHandle *rotationHandle=nullptr;
    QAction *mountAction=nullptr;
    QLineEdit *search=nullptr;
    QWidget *properties=nullptr;
    QFormLayout *form=nullptr;
    QTabWidget *sources=nullptr,*bottom=nullptr;
    QPlainTextEdit *log=nullptr,*monitor=nullptr;
    QTableWidget *readings=nullptr;
    CircuitScope *scope=nullptr;
    QComboBox *boards=nullptr,*ports=nullptr,*baud=nullptr;
    bool waterProgramAccess = false;
    QLineEdit *sendLine=nullptr;
    QLabel *state=nullptr,*projectLabel=nullptr,*modelTime=nullptr;
    QAction *simulateAction=nullptr,*stopAction=nullptr,*compileAction=nullptr,*uploadAction=nullptr,*monitorAction=nullptr;
    QMap<QString,PartItem*> parts;
    PartItem *dragPreview=nullptr;
    QMap<QString,WireItem*> wireItems;
    QMap<QString,CodeEditor*> editors;
    QTemporaryDir buildRoot;
    QString sketchDir,buildDir,path;
    QByteArray saved,buildFingerprint;
    QString toolOutputBuffer;
    bool light=false,changed=false,rebuilding=false,running=false,waitingStep=false,loadingSources=false;
    bool queuedSim=false,queuedUpload=false,simulationErrorShown=false,simulationArmed=false;
    bool monitorActive=false;
    std::function<void()> afterMonitorStop;
    PinRef pending,hovered;
    QList<QPointF> pendingRoute;
    QGraphicsPathItem *wirePreview=nullptr;
    QPointF pointerPosition;
    QString propertySelection;
    QList<QAction*> graphActions;
    QString draggedPart,draggedWire;
    QMap<QString,QPointF> dragOrigins;
    QPointF dragStart;
    WaypointItem *draggedWaypoint=nullptr;
    WireDrag wireDrag;
    GraphState beforeDrag;
    QTimer timer;
    QTimer effectTimer;
    QElapsedTimer effectClock;
    QAction *toggleOutputAction=nullptr;
    bool applicationMenus=false;
    QElapsedTimer wallClock;
    SimulationClock simulationClock;
    CircuitResult latest;
    QMap<QString,double> drives, weakDrives, ledEmission;
    double simulationTime=0;
    QElapsedTimer lastPaint;
    quint64 operationGeneration=0,buildGeneration=0;
    QString rotatingPart;
    QPointF rotationCenter,rotationLocalCenter;
    double rotationStartAngle=0,rotationPointerAngle=0;
    bool positioningRunControls=false;
    QString controlledPart;
    ComponentControl activeControl;
    GraphState beforeControl;

    GraphState graph() const {return {doc.components,doc.wires};}
    void notify() {
        const bool next=encoded(doc)!=saved;
        if(changed!=next){changed=next;emit q->modifiedChanged(next);}
        projectLabel->setText((path.isEmpty()?studio::Localization::text("Новая схема"):QFileInfo(path).fileName())+(changed?QStringLiteral(" *"):QString()));
    }
    void markSaved(){saved=encoded(doc);undo->setClean();for(auto *e:editors)e->markSaved();notify();}
    void beginDrag(){beforeDrag=graph();QTimer::singleShot(0,q,[this]{updateProperties();});}
    void updateAutomaticWireColors() {
        if (std::none_of(doc.wires.cbegin(), doc.wires.cend(), [](const auto &wire) { return wire.automaticColor; })) return;
        const auto grounded = CircuitConnectivity::groundedPins(doc);
        for (auto &wire : doc.wires) if (wire.automaticColor)
            wire.color = grounded.contains(wire.from.key()) ? QColor(Qt::black) : QColor(QStringLiteral("#dd3c40"));
    }
    void record(const GraphState &before,const QString &title,bool rebuild=true,bool stop=true) {
        updateAutomaticWireColors();
        CircuitDocument a,b;a.components=before.components;a.wires=before.wires;b.components=doc.components;b.wires=doc.wires;
        if(encoded(a)==encoded(b))return;
        if(stop){haltSimulation();latest={};readings->setRowCount(0);for(auto *part:parts){part->brightness=0;part->setRuntimeValues({});}updateComponentReadout();}
        if(!rebuild){
            for(auto *part:parts)if(const auto *c=doc.component(part->id)){part->parameters=c->parameters;part->update();}
            for(auto *item:wireItems)if(const auto *w=wire(item->id)){item->color=w->color;item->update();}
        }
        if(rebuild) rebuildScene();
        undo->push(new GraphCommand(before,graph(),[this](const GraphState &s){haltSimulation();latest={};readings->setRowCount(0);doc.components=s.components;doc.wires=s.wires;rebuildScene();notify();emit q->circuitChanged();},title));
        notify();emit q->circuitChanged();
    }
    void endDrag(){record(beforeDrag,QStringLiteral("Перемещение"),false);positionProperties();indicateContacts();}
    void append(const QString &text) {
        auto cursor=log->textCursor();cursor.movePosition(QTextCursor::End);cursor.insertText(text);log->setTextCursor(cursor);log->ensureCursorVisible();
    }
    void showOutput(QWidget *page=nullptr){
        if(page)bottom->setCurrentWidget(page);
        if(toggleOutputAction)toggleOutputAction->setChecked(true);else bottom->show();
        if(bottom->currentWidget()==readings)updateReadings();
    }
    void error(const QString &message){state->setText(message);append(message+"\n");showOutput(log);}
    void clearDragPreview(){if(dragPreview){scene->removeItem(dragPreview);delete dragPreview;dragPreview=nullptr;}}
    QPointF dropPosition(const QString &type,const QPointF &pointer) const {
        const auto bounds=ComponentAppearance::bounds(type);
        const auto desired=snapped(pointer-(bounds.isEmpty()?QPointF():bounds.center()));
        CircuitDocument probe=doc;CircuitComponent part;part.id=QStringLiteral("__drag_preview__");
        while(probe.component(part.id))part.id+='x';
        part.typeId=type;part.position=desired;probe.components.append(part);
        return CircuitConnectivity::snapPlacement(probe,part.id,desired);
    }
    void updateDragPreview(const QString &type,const QPointF &pointer){
        const auto *definition=ComponentCatalog::find(type);
        if(!definition||!definition->implemented||!definition->catalogVisible){clearDragPreview();return;}
        if(!dragPreview||dragPreview->type!=type){
            clearDragPreview();CircuitComponent component;component.id="__drag_preview__";component.typeId=type;component.parameters=definition->defaults;
            dragPreview=new PartItem(component,definition,[](PinRef){},[]{},[](QString,QPointF){},[]{},[](QString,QPointF p){return p;});
            dragPreview->setFlags({});dragPreview->setAcceptedMouseButtons(Qt::NoButton);
            for(auto *child:dragPreview->childItems())child->setAcceptedMouseButtons(Qt::NoButton);
            dragPreview->setData(0,QStringLiteral("circuitDragPreview"));dragPreview->setZValue(1500);dragPreview->setOpacity(.78);scene->addItem(dragPreview);
        }
        dragPreview->light=light;dragPreview->setPos(dropPosition(type,pointer));dragPreview->update();
    }
    bool contextMenu(const QPointF &position,const QPoint &screen){
        if(!pending.componentId.isEmpty()){cancelWire();return true;}
        PartItem *part=nullptr;
        for(auto *item:scene->items(position)){auto *candidate=item;while(candidate&&!dynamic_cast<PartItem*>(candidate))candidate=candidate->parentItem();
            if(candidate&&candidate!=dragPreview){part=static_cast<PartItem*>(candidate);break;}}
        QMenu menu(q);menu.setObjectName("circuitContextMenu");
        QAction *info=nullptr;
        QString type;
        if(part){type=part->type;if(!part->isSelected()){scene->clearSelection();part->setSelected(true);}info=menu.addAction(studio::Localization::text("Информация о компоненте…"));info->setObjectName("circuitComponentInfo");menu.addSeparator();
            for(const auto &name:{"circuitRotate","circuitCopy","circuitDelete"})if(auto *action=q->findChild<QAction*>(name))menu.addAction(action);
        }else if(auto *fit=q->findChild<QAction*>("circuitFit"))menu.addAction(fit);
        const auto chosen=menu.exec(screen);
        if(info&&chosen==info)emit q->componentHelpRequested(type);
        return true;
    }
    QString selectedComponent() const {
        for (auto *item : scene->selectedItems())
            if (auto *part = dynamic_cast<PartItem *>(item))
                if (part->type != QLatin1String(wireJunctionType)) return part->id;
        return {};
    }
    QString selectedWire() const {for(auto *item:scene->selectedItems())if(auto *wire=dynamic_cast<WireItem*>(item))return wire->id;return {};}
    CircuitWire *wire(const QString &id){for(auto &w:doc.wires)if(w.id==id)return &w;return nullptr;}
    void updateRotationHandle(){
        auto *part=parts.value(selectedComponent());
        if(!part){if(rotationHandle){scene->removeItem(rotationHandle);delete rotationHandle;rotationHandle=nullptr;}return;}
        if(!rotationHandle){rotationHandle=new RotationHandle;scene->addItem(rotationHandle);}
        const auto anchor=part->mapToScene(part->boundingRect().topRight()+QPointF(15,-15));
        if(rotationHandle->data(1).toString()==part->id && rotationHandle->light==light &&
           rotationHandle->pos()==anchor)return;
        rotationHandle->setData(1,part->id);rotationHandle->light=light;
        rotationHandle->setPos(anchor);rotationHandle->update();
    }
    void positionRunControls(){
        if(!runControls||!workspaceTabs||!codePage||!view)return;
        if(positioningRunControls)return;positioningRunControls=true;
        QWidget *host=workspaceTabs->currentIndex()==1?view->viewport():codePage;
        if(runControls->parentWidget()!=host)runControls->setParent(host);
        runControls->ensurePolished();if(auto *layout=runControls->layout())layout->activate();runControls->adjustSize();
        if(auto *layout=codePage->layout()){auto margins=layout->contentsMargins();const int footer=runControls->height()+24;if(margins.bottom()!=footer){margins.setBottom(footer);layout->setContentsMargins(margins);layout->activate();}}
        runControls->move(qMax(6,host->width()-runControls->width()-12),qMax(6,host->height()-runControls->height()-12));runControls->show();runControls->raise();positioningRunControls=false;
    }
    bool boardAvailable(const QString &board) const {
        return (waterProgramAccess && board == "uno") ||
            InstalledComponents::available(InstalledComponents::forArduinoBoard(board));
    }
    static QString boardForPart(const ComponentDefinition &definition) {
        const auto fqbn = definition.defaults.value("fqbn").toString();
        return fqbn.startsWith("arduino:avr:") ? fqbn.section(':', 2, 2) : QString{};
    }
    QString configureBoardChoices() {
        const QSignalBlocker blocker(boards);
        QString first;
        for (int row = 0; row < boards->count(); ++row) {
            const auto id = boards->itemData(row).toString();
            if (InstalledComponents::configureItem(*boards, row, InstalledComponents::forArduinoBoard(id),
                                                   waterProgramAccess && id == "uno") && first.isEmpty())
                first = id;
        }
        return first;
    }
    void updateRunControls(){
        if(!simulateAction||!stopAction||!compileAction||!uploadAction)return;
        const bool work=tool->busy(),canStart=!tool->initializing()&&(!work||tool->monitoring());
        const bool installed = boardAvailable(doc.boardId);
        simulateAction->setEnabled(canStart&&!running&&!simulationArmed&&(installed||boardParts().isEmpty()));
        compileAction->setEnabled(canStart&&installed);uploadAction->setEnabled(canStart&&installed);
        const auto reason = installed ? QString{} : InstalledComponents::unavailableReason(InstalledComponents::forArduinoBoard(doc.boardId));
        compileAction->setToolTip(reason);
        uploadAction->setToolTip(reason);
        stopAction->setEnabled(running||simulationArmed||queuedSim||queuedUpload||bool(afterMonitorStop)||(work&&!tool->initializing()));
    }
    void applyControl(const QString &id,const QJsonObject &delta){
        if(delta.isEmpty())return;if(auto *component=doc.component(id)){
            for(auto it=delta.begin();it!=delta.end();++it)component->parameters.insert(it.key(),it.value());
            if(auto *part=parts.value(id)){
                part->parameters=component->parameters;
                if(!running&&component->typeId=="multimeter"&&delta.contains("mode")){part->runtimeValues["_measurementInvalid"]=1;latest.states[id+"/measurementInvalid"]=1;}
                if(!running&&component->typeId=="voltage-source")for(const auto &key:QStringList{"outputVolts","currentAmperes","currentLimited"}){part->runtimeValues.remove('_'+key);latest.states.remove(id+'/'+key);}
                part->update();
            }
            if(id==selectedComponent())for(auto it=delta.begin();it!=delta.end();++it){
                if(auto *spin=properties->findChild<QDoubleSpinBox*>("parameter_"+it.key())){QSignalBlocker block(spin);auto *unit=properties->findChild<QComboBox*>("unit_"+it.key());spin->setValue(it.value().toDouble()/(unit?unit->currentData().toDouble():1));}
                if(auto *check=properties->findChild<QCheckBox*>("parameter_"+it.key())){QSignalBlocker block(check);check->setChecked(it.value().toBool());}
                if(auto *edit=properties->findChild<QLineEdit*>("parameter_"+it.key())){QSignalBlocker block(edit);edit->setText(it.value().toString());}
                if(auto *choice=properties->findChild<QComboBox*>("parameter_"+it.key())){QSignalBlocker block(choice);const auto index=choice->findData(it.value().toVariant());if(index>=0)choice->setCurrentIndex(index);}
            }
            notify();
            if(bottom&&bottom->isVisible()&&bottom->currentWidget()==readings)updateReadings();
        }
    }
    void finishControl(){
        if(controlledPart.isEmpty())return;const auto id=controlledPart;controlledPart.clear();
        if(auto *part=parts.value(id))applyControl(id,ComponentInteraction::release(activeControl,part->parameters));
        record(beforeControl,QStringLiteral("Управление компонентом"),false,false);updateRotationHandle();
    }
    QString displayPin(const PinRef &ref) const {if(const auto *c=doc.component(ref.componentId))if(const auto *definition=ComponentCatalog::find(c->typeId))for(const auto &pin:definition->pins)if(pin.id==ref.pinId)return pin.label;return ref.pinId;}
    double captureRadius(double pixels) const {
        return qBound(2.0, pixels / view->transform().m11(), 24.0);
    }
    PinItem *pinAt(const QPointF &position) const {
        const double radius = captureRadius(11.0);
        PinItem *nearest=nullptr;double distance=radius;
        QString coveringPart;
        for(auto *item:scene->items(position))if(auto *part=dynamic_cast<PartItem*>(item))if(part->definition&&part->definition->model!="breadboard"){coveringPart=part->id;break;}
        for(auto *item:scene->items(QRectF(position-QPointF(radius,radius),QSizeF(radius*2,radius*2))))
            if(auto *pin=dynamic_cast<PinItem*>(item)){
                if(!coveringPart.isEmpty()&&pin->ref().componentId!=coveringPart)continue;
                const double candidate=QLineF(pin->scenePos(),position).length();
                if(candidate<distance){nearest=pin;distance=candidate;}
            }
        return nearest;
    }
    QList<QPointF> wirePoints(const CircuitWire &wire) const {
        QList<QPointF> points{doc.pinPosition(wire.from)};
        points.append(wire.route);
        points.append(doc.pinPosition(wire.to));
        return points;
    }
    WireHit wireAt(const QPointF &position, const QString &excluded = {}) {
        const double radius = captureRadius(9.0);
        double nearest = radius * radius;
        WireHit result;
        const QRectF search(position - QPointF(radius, radius), QSizeF(radius * 2, radius * 2));
        for (auto *graphics : scene->items(search)) {
            const auto *item = dynamic_cast<WireItem *>(graphics);
            if (!item || item->id == excluded) continue;
            const auto *candidate = wire(item->id);
            if (!candidate) continue;
            const auto points = wirePoints(*candidate);
            for (int i = 0; i + 1 < points.size(); ++i) {
                const auto edge = points[i + 1] - points[i];
                const double length = QPointF::dotProduct(edge, edge);
                if (length <= 0) continue;
                const double ratio = qBound(0.0, QPointF::dotProduct(position - points[i], edge) / length, 1.0);
                const auto projection = ratio <= 0 ? points[i] : ratio >= 1 ? points[i + 1] : points[i] + edge * ratio;
                const auto offset = position - projection;
                const double distance = QPointF::dotProduct(offset, offset);
                if (distance < nearest) {
                    result = {candidate->id, i, projection};
                    nearest = distance;
                }
            }
        }
        return result;
    }
    PinRef attachToWire(const WireHit &hit) {
        auto *source = wire(hit.id);
        if (!source || hit.segment < 0 || hit.segment > source->route.size()) return {};
        if (doc.pinPosition(source->from) == hit.pos) return source->from;
        if (doc.pinPosition(source->to) == hit.pos) return source->to;
        if (doc.components.size() >= 5000 || doc.wires.size() >= 19999) return {};

        CircuitComponent junction;
        junction.id = CircuitDocument::newId();
        junction.typeId = QLatin1String(wireJunctionType);
        junction.position = hit.pos;
        const PinRef target{junction.id, QLatin1String(wireJunctionPin)};

        CircuitWire tail = *source;
        tail.id = CircuitDocument::newId();
        tail.from = target;
        tail.route = source->route.mid(hit.segment);
        if (!tail.route.isEmpty() && tail.route.first() == hit.pos) tail.route.removeFirst();
        source->to = target;
        source->route = source->route.mid(0, hit.segment);
        if (!source->route.isEmpty() && source->route.last() == hit.pos) source->route.removeLast();
        doc.components.append(junction);
        doc.wires.append(tail);
        return target;
    }
    bool hasWire(const PinRef &from, const PinRef &to, const QString &exclude = {}) const {
        for (const auto &wire : doc.wires) if (wire.id != exclude &&
            ((wire.from == from && wire.to == to) || (wire.from == to && wire.to == from))) return true;
        return false;
    }
    void pruneUnusedJunctions() {
        QSet<QString> connected;
        for (const auto &wire : doc.wires) {
            connected.insert(wire.from.componentId);
            connected.insert(wire.to.componentId);
        }
        for (int i = doc.components.size() - 1; i >= 0; --i)
            if (doc.components[i].typeId == QLatin1String(wireJunctionType) && !connected.contains(doc.components[i].id))
                doc.components.removeAt(i);
    }
    void indicateContacts() {
        const auto net=hovered.componentId.isEmpty()?QSet<QString>{}:CircuitConnectivity::connectedPins(doc,hovered);
        QSet<QString> occupied;
        for(const auto &w:doc.wires){occupied.insert(w.from.key());occupied.insert(w.to.key());}
        for(const auto &contact:CircuitConnectivity::physicalContacts(doc)){occupied.insert(contact.first.key());occupied.insert(contact.second.key());}
        for(auto *part:parts)for(auto *child:part->childItems())if(auto *pin=dynamic_cast<PinItem*>(child))
            pin->indicate(occupied.contains(pin->ref().key()),net.contains(pin->ref().key()),
                          pin->ref()==pending||(!pending.componentId.isEmpty()&&pin->ref()==hovered),light);
    }
    void updatePreview() {
        if(!wirePreview||pending.componentId.isEmpty())return;
        QList<QPointF> points{doc.pinPosition(pending)};
        points.append(pendingRoute);
        if (const auto *target = pinAt(pointerPosition)) points.append(target->scenePos());
        else {
            const auto conductor = wireAt(pointerPosition);
            points.append(conductor.id.isEmpty() ? snapped(pointerPosition) : conductor.pos);
        }
        wirePreview->setPath(wirePath(points));
        wirePreview->setPen(QPen(Theme::accent(),2.3,Qt::DashLine,Qt::RoundCap,Qt::RoundJoin));
    }
    void cancelWire(bool message=true) {
        pending={};pendingRoute.clear();
        if(wirePreview){scene->removeItem(wirePreview);delete wirePreview;wirePreview=nullptr;}
        view->setDragMode(QGraphicsView::RubberBandDrag);view->viewport()->unsetCursor();indicateContacts();
        if(message)state->setText(studio::Localization::text("Рисование провода отменено"));
    }
    void pinClicked(PinRef pin) {
        if(pending.componentId.isEmpty()){
            properties->hide();pending=pin;pendingRoute.clear();pointerPosition=doc.pinPosition(pin);
            wirePreview=new QGraphicsPathItem;wirePreview->setData(0,QStringLiteral("wirePreview"));
            wirePreview->setZValue(100);wirePreview->setAcceptedMouseButtons(Qt::NoButton);scene->addItem(wirePreview);
            view->setDragMode(QGraphicsView::NoDrag);view->viewport()->setCursor(Qt::CrossCursor);updatePreview();indicateContacts();
            state->setText(studio::Localization::text("Веди провод мышью. Щелчок — поворот, контакт — завершение, Esc — отмена"));
            return;
        }
        if(pin==pending)return;
        finishWire(pin);
    }
    void finishWire(PinRef pin, WireHit conductor = {}) {
        const auto from=pending;const auto route=pendingRoute;
        cancelWire(false);
        // Retire the graphics mouse handler before rebuilding its scene.
        QTimer::singleShot(0,q,[this,from,pin,route,conductor] {
            if (!doc.component(from.componentId) || doc.wires.size() >= 20000) return;
            const auto before = graph();
            const auto target = conductor.id.isEmpty() ? pin : attachToWire(conductor);
            if (target.componentId.isEmpty() || !doc.component(target.componentId)) return;
            if (target == from || hasWire(from, target)) {
                state->setText(studio::Localization::text("Эти контакты уже соединены проводом"));return;
            }
            CircuitWire wire;
            wire.id = CircuitDocument::newId(); wire.from = from; wire.to = target; wire.route = route;
            wire.automaticColor = true;
            doc.wires.append(wire);
            record(before, QStringLiteral("Провод"));
            state->setText(studio::Localization::text("Провод готов"));
        });
    }
    bool canvasDoubleClick(const QPointF &position) {
        // Scope configuration owns double-clicks on its instrument body.
        if (openScopeAt(position)) {
            if (!pending.componentId.isEmpty()) cancelWire(false);
            return true;
        }
        if (!pending.componentId.isEmpty() || pinAt(position)) return false;
        const auto hit = wireAt(position);
        const auto *conductor = wire(hit.id);
        if (!conductor) return false;
        if (conductor->route.size() >= 1000) return true;
        const auto points = wirePoints(*conductor);
        if (hit.pos == points[hit.segment] || hit.pos == points[hit.segment + 1]) return true;
        const auto before = graph();
        wire(hit.id)->route.insert(hit.segment, hit.pos);
        record(before, QStringLiteral("Маршрут провода"));
        return true;
    }
    bool beginEndpointDrag(const QPointF &position) {
        const auto *selected = wire(selectedWire());
        if (!selected) return false;
        const double radius = captureRadius(11.0);
        const double from = QLineF(position, doc.pinPosition(selected->from)).length();
        const double to = QLineF(position, doc.pinPosition(selected->to)).length();
        if (qMin(from, to) > radius) return false;
        wireDrag = {selected->id, position, -1, from <= to ? WireDragMode::From : WireDragMode::To};
        return true;
    }
    static int segmentAxis(const QPointF &edge) {
        if (qAbs(edge.y()) < .001 && qAbs(edge.x()) >= .001) return 1;
        if (qAbs(edge.x()) < .001 && qAbs(edge.y()) >= .001) return 2;
        return 0;
    }
    void beginSegmentDrag(const WireHit &hit, const QPointF &position) {
        auto *item = wireItems.value(hit.id);
        const auto *selected = wire(hit.id);
        if (!item || !selected) return;
        if (!item->isSelected()) { scene->clearSelection(); item->setSelected(true); }
        const auto points = wirePoints(*selected);
        if (segmentAxis(points[hit.segment + 1] - points[hit.segment]))
            wireDrag = {hit.id, position, hit.segment, WireDragMode::Segment};
        updateProperties();
    }
    QList<QPointF> draggedSegment(const CircuitWire &conductor, const QPointF &position) const {
        auto points = wirePoints(conductor);
        const int index = wireDrag.segment;
        const int axis = segmentAxis(points[index + 1] - points[index]);
        const auto displacement = snapped(position - wireDrag.start);
        const auto shift = axis == 1 ? QPointF(0, displacement.y()) : QPointF(displacement.x(), 0);
        if (shift.isNull()) return points;
        const auto start = points[index];
        const auto end = points[index + 1];
        // Fixed terminals and collinear neighbours need a corner on the old axis.
        const bool keepStart = index == 0 || segmentAxis(start - points[index - 1]) == axis;
        const bool keepEnd = index + 2 == points.size() || segmentAxis(points[index + 2] - end) == axis;
        if (keepEnd) points.insert(index + 1, end + shift); else points[index + 1] = end + shift;
        if (keepStart) points.insert(index + 1, start + shift); else points[index] = start + shift;
        for (int i = points.size() - 1; i > 0; --i) if (points[i] == points[i - 1]) points.removeAt(i);
        return points;
    }
    void moveWireDrag(const QPointF &position) {
        const auto *conductor = wire(wireDrag.id);
        auto *item = wireItems.value(wireDrag.id);
        if (!conductor || !item) return;
        const double distance = QLineF(position, wireDrag.start).length() * view->transform().m11();
        if (!wireDrag.active && distance < QApplication::startDragDistance()) return;
        wireDrag.active = true;
        properties->hide();
        if (wireDrag.mode == WireDragMode::Segment) {
            item->setPath(wirePath(draggedSegment(*conductor, position)));
            return;
        }
        auto points = wirePoints(*conductor);
        const auto *target = pinAt(position);
        const PinRef next = target ? target->ref() : PinRef{};
        if (!(hovered == next)) { hovered = next; indicateContacts(); }
        const auto other = target ? WireHit{} : wireAt(position, wireDrag.id);
        auto &endpoint = wireDrag.mode == WireDragMode::From ? points.first() : points.last();
        endpoint = target ? target->scenePos() : other.id.isEmpty() ? snapped(position) : other.pos;
        item->setPath(wirePath(points));
    }
    void cancelWireDrag() {
        wireDrag = {};
        hovered = {};
        updateWirePaths();
        indicateContacts();
        updateProperties();
    }
    void finishWireDrag(const QPointF &position) {
        moveWireDrag(position);
        const auto previous = wireDrag;
        auto *conductor = wire(previous.id);
        if (!conductor) { cancelWireDrag(); return; }
        const auto before = graph();
        if (previous.mode == WireDragMode::Segment) {
            if (!previous.active) { cancelWireDrag(); return; }
            auto points = draggedSegment(*conductor, position);
            if (points.size() < 2 || points.size() > 1002) { cancelWireDrag(); return; }
            wire(previous.id)->route = points.mid(1, points.size() - 2);
            cancelWireDrag();
            record(before, QStringLiteral("Маршрут провода"));
            return;
        }
        const bool from = previous.mode == WireDragMode::From;
        const auto current = from ? conductor->from : conductor->to;
        const auto fixed = from ? conductor->to : conductor->from;
        if (!previous.active) { cancelWireDrag(); pinClicked(current); return; }
        const auto *pin = pinAt(position);
        const auto target = pin ? pin->ref() : attachToWire(wireAt(position, previous.id));
        if (target.componentId.isEmpty() || target == current || target == fixed || hasWire(fixed, target, previous.id)) {
            cancelWireDrag(); return;
        }
        conductor = wire(previous.id);
        (from ? conductor->from : conductor->to) = target;
        pruneUnusedJunctions();
        cancelWireDrag();
        record(before, QStringLiteral("Переподключение провода"));
    }
    bool canvasPress(const QPointF &position,Qt::MouseButton button) {
        if(button==Qt::RightButton&&!pending.componentId.isEmpty()){cancelWire();return true;}
        if (button == Qt::RightButton && wireDrag.mode != WireDragMode::None) { cancelWireDrag(); return true; }
        if(button!=Qt::LeftButton)return false;
        view->setFocus(Qt::MouseFocusReason);
        if(rotationHandle&&rotationHandle->contains(rotationHandle->mapFromScene(position))){
            rotatingPart=selectedComponent();if(auto *part=parts.value(rotatingPart))if(auto *component=doc.component(rotatingPart)){
                beginDrag();rotationLocalCenter=part->bodyShape().boundingRect().center();rotationCenter=part->mapToScene(rotationLocalCenter);rotationStartAngle=component->rotation;
                rotationPointerAngle=std::atan2(position.y()-rotationCenter.y(),position.x()-rotationCenter.x())*180/3.141592653589793;properties->hide();return true;
            }
        }
        if(pending.componentId.isEmpty())for(auto *item:scene->items(position))if(auto *part=dynamic_cast<PartItem*>(item)){
            const int hit=ComponentInteraction::hitControl(part->controls,part->mapFromScene(position));if(hit<0)continue;
            beforeControl=graph();controlledPart=part->id;activeControl=part->controls[hit];propertySelection.clear();scene->clearSelection();part->setSelected(true);updateRotationHandle();properties->hide();
            applyControl(controlledPart,ComponentInteraction::press(activeControl,part->parameters,part->mapFromScene(position)));return true;
        }
        if (pending.componentId.isEmpty() && beginEndpointDrag(position)) return true;
        if(auto *pin=pinAt(position)){pinClicked(pin->ref());return true;}
        if(!pending.componentId.isEmpty()){
            const auto conductor = wireAt(position);
            if (!conductor.id.isEmpty()) { finishWire({}, conductor); return true; }
            const auto point=snapped(position);if(pendingRoute.isEmpty()||pendingRoute.last()!=point)pendingRoute.append(point);pointerPosition=position;updatePreview();return true;
        }
        const auto underPointer=scene->items(position);
        auto beginPartDrag=[this,position](PartItem *part){
            if(!part->isSelected()){scene->clearSelection();part->setSelected(true);}
            draggedPart=part->id;dragStart=position;dragOrigins.clear();
            for(const auto &id:selectionIds())if(parts.contains(id))dragOrigins[id]=parts[id]->pos();
            beginDrag();updateProperties();
        };
        for(auto *item:underPointer)if(auto *point=dynamic_cast<WaypointItem*>(item)){
            draggedWaypoint=point;draggedWire=point->data(1).toString();beginDrag();return true;
        }
        // A wire must remain visible above a board. A small component body must
        // still be draggable when a crossing wire covers its entire footprint.
        for(auto *item:underPointer)if(auto *part=dynamic_cast<PartItem*>(item)){
            const auto size=part->shape().boundingRect().size();
            if(part->definition&&part->definition->model!="breadboard"&&part->type!=QLatin1String(wireJunctionType)&&size.width()<120&&size.height()<120){beginPartDrag(part);return true;}
        }
        const auto conductor = wireAt(position);
        if (!conductor.id.isEmpty()) { beginSegmentDrag(conductor, position); return true; }
        for(auto *item:underPointer){
            if(auto *part=dynamic_cast<PartItem*>(item)){
                if (part->type == QLatin1String(wireJunctionType)) continue;
                beginPartDrag(part);return true;
            }
        }
        return false;
    }
    bool canvasMove(const QPointF &position,Qt::KeyboardModifiers modifiers=Qt::NoModifier) {
        if(!controlledPart.isEmpty()){if(auto *part=parts.value(controlledPart))applyControl(controlledPart,ComponentInteraction::move(activeControl,part->parameters,part->mapFromScene(position)));return true;}
        if (wireDrag.mode != WireDragMode::None) { moveWireDrag(position); return true; }
        if(!rotatingPart.isEmpty()){
            if(auto *component=doc.component(rotatingPart))if(auto *part=parts.value(rotatingPart)){
                double angle=rotationStartAngle+std::atan2(position.y()-rotationCenter.y(),position.x()-rotationCenter.x())*180/3.141592653589793-rotationPointerAngle;
                const double step=modifiers.testFlag(Qt::ShiftModifier)?90:modifiers.testFlag(Qt::ControlModifier)?45:0;if(step>0)angle=std::round(angle/step)*step;
                angle=std::fmod(angle+720,360);component->rotation=angle;QTransform turn;turn.rotate(angle);component->position=rotationCenter-turn.map(rotationLocalCenter);
                part->setRotation(angle);part->setPos(component->position);updateWirePaths();updateRotationHandle();indicateContacts();
            }
            return true;
        }
        if(draggedWaypoint){draggedWaypoint->setPos(snapped(position));return true;}
        if(!draggedPart.isEmpty()){
            const auto offset=position-dragStart;
            for(auto it=dragOrigins.begin();it!=dragOrigins.end();++it)if(auto *part=parts.value(it.key()))part->setPos(it.value()+offset);
            positionProperties();return true;
        }
        pointerPosition=position;const auto *pin=pinAt(position);const PinRef next=pin?pin->ref():PinRef{};
        if(!(next==hovered)){hovered=next;indicateContacts();}
        updatePreview();return !pending.componentId.isEmpty();
    }
    bool canvasRelease(const QPointF &position,Qt::MouseButton button) {
        if(button!=Qt::LeftButton)return false;
        if(!controlledPart.isEmpty()){finishControl();return true;}
        if (wireDrag.mode != WireDragMode::None) { finishWireDrag(position); return true; }
        if(!rotatingPart.isEmpty()){rotatingPart.clear();record(beforeDrag,QStringLiteral("Поворот"),false);positionProperties();indicateContacts();updateProperties();return true;}
        if(!draggedPart.isEmpty()||draggedWaypoint){draggedPart.clear();draggedWire.clear();dragOrigins.clear();draggedWaypoint=nullptr;endDrag();return true;}
        return !pending.componentId.isEmpty();
    }
    void updateWirePaths() {
        for(const auto &w:doc.wires) {
            auto *item=wireItems.value(w.id);if(!item)continue;
            item->setPath(wirePath(wirePoints(w)));
        }
    }
    void rebuildScene() {
        const QSet<QString> selected=selectionIds();
        clearDragPreview();effectTimer.stop();
        wireDrag = {};
        rebuilding=true;draggedPart.clear();draggedWire.clear();draggedWaypoint=nullptr;rotatingPart.clear();controlledPart.clear();rotationHandle=nullptr;dragOrigins.clear();properties->hide();propertySelection.clear();wirePreview=nullptr;pending={};pendingRoute.clear();hovered={};scene->clear();parts.clear();wireItems.clear();
        for(const auto &c:doc.components) {
            auto *part=new PartItem(c,ComponentCatalog::find(c.typeId),[this](PinRef p){pinClicked(p);},[this]{beginDrag();},
                [this](const QString &id,QPointF p){if(rebuilding)return;if(auto *c=doc.component(id))c->position=p;updateWirePaths();indicateContacts();positionProperties();},[this]{endDrag();},
                [this](const QString &id,QPointF p){return rotatingPart==id?p:CircuitConnectivity::snapPlacement(doc,id,snapped(p));});
            part->light=light;scene->addItem(part);parts.insert(c.id,part);part->setSelected(selected.contains(c.id));
        }
        for(const auto &w:doc.wires) {
            const QString id=w.id;
            auto *item = new WireItem(id);
            item->color=w.color;item->light=light;scene->addItem(item);wireItems.insert(id,item);item->setSelected(selected.contains(id));
        }
        updateWirePaths();rebuilding=false;indicateContacts();QTimer::singleShot(0,q,[this]{updateProperties();});
        if(latest.success)applyResult(latest);
    }
    QSet<QString> selectionIds() const {
        QSet<QString> ids;for(auto *item:scene->selectedItems()){
            if(auto *p=dynamic_cast<PartItem*>(item))ids.insert(p->id);
            if(auto *w=dynamic_cast<WireItem*>(item))ids.insert(w->id);
        }return ids;
    }
    void removeSelection() {
        const auto ids=selectionIds();if(ids.isEmpty())return;
        const auto old=graph();
        for(int i=doc.components.size()-1;i>=0;--i)if(ids.contains(doc.components[i].id))doc.components.removeAt(i);
        for(int i=doc.wires.size()-1;i>=0;--i)if(ids.contains(doc.wires[i].id)||ids.contains(doc.wires[i].from.componentId)||ids.contains(doc.wires[i].to.componentId))doc.wires.removeAt(i);
        pruneUnusedJunctions();
        record(old,QStringLiteral("Удаление"));
    }
    void rotateSelection() {
        const auto old=graph();for(const auto &id:selectionIds())if(auto *c=doc.component(id))c->rotation=std::fmod(c->rotation+90,360);
        record(old,QStringLiteral("Поворот"));
    }
    CircuitDocument selectedFragment() const {
        QSet<QString> selected;
        for (auto *item : scene->selectedItems())
            if (const auto *part = dynamic_cast<PartItem *>(item)) selected.insert(part->id);
        CircuitDocument fragment;
        if (selected.isEmpty()) return fragment;

        // Include intermediate junctions along wires between selected components.
        // Remove branches that lead away from the selection.
        QHash<QString, QList<qsizetype>> links;
        for (const auto &part : doc.components)
            if (selected.contains(part.id) || part.typeId == QLatin1String(wireJunctionType)) links.insert(part.id, {});
        for (qsizetype i = 0; i < doc.wires.size(); ++i) {
            const auto &wire = doc.wires[i];
            if (!links.contains(wire.from.componentId) || !links.contains(wire.to.componentId)) continue;
            links[wire.from.componentId].append(i);
            links[wire.to.componentId].append(i);
        }
        const auto neighbor = [&](qsizetype index, const QString &id) -> const QString & {
            const auto &wire = doc.wires[index];
            return wire.from.componentId == id ? wire.to.componentId : wire.from.componentId;
        };
        QSet<QString> kept = selected;
        auto reachable = selected.values();
        QHash<QString, qsizetype> degree;
        QList<QString> leaves;
        for (qsizetype i = 0; i < reachable.size(); ++i) {
            const auto id = reachable[i];
            const auto incident = links.value(id);
            if (!selected.contains(id)) {
                degree.insert(id, incident.size());
                if (incident.size() < 2) leaves.append(id);
            }
            for (const auto index : incident) {
                const auto &peer = neighbor(index, id);
                if (kept.contains(peer)) continue;
                kept.insert(peer);
                reachable.append(peer);
            }
        }
        while (!leaves.isEmpty()) {
            const auto id = leaves.takeLast();
            kept.remove(id);
            for (const auto index : links.value(id)) {
                const auto &peer = neighbor(index, id);
                if (kept.contains(peer) && !selected.contains(peer) && --degree[peer] == 1) leaves.append(peer);
            }
        }
        for (const auto &part : doc.components)
            if (kept.contains(part.id)) fragment.components.append(part);
        for (const auto &wire : doc.wires)
            if (kept.contains(wire.from.componentId) && kept.contains(wire.to.componentId)) fragment.wires.append(wire);
        return fragment;
    }
    void insertFragment(const CircuitDocument &fragment, const QPointF &offset, const QString &title) {
        if (fragment.components.isEmpty()) return;
        CircuitDocument candidate;
        candidate.components = doc.components;
        candidate.wires = doc.wires;
        QHash<QString, QString> copies;
        for (auto component : fragment.components) {
            const auto id = CircuitDocument::newId();
            copies.insert(component.id, id);
            component.id = id;
            component.position += offset;
            candidate.components.append(std::move(component));
        }
        for (auto wire : fragment.wires) {
            wire.id = CircuitDocument::newId();
            wire.from.componentId = copies.value(wire.from.componentId);
            wire.to.componentId = copies.value(wire.to.componentId);
            for (auto &point : wire.route) point += offset;
            candidate.wires.append(std::move(wire));
        }
        CircuitDocument checked;
        QString reason;
        if (!CircuitDocument::fromJson(candidate.toJson(), &checked, &reason)) {
            state->setText(Localization::text(reason));
            return;
        }
        const auto before = graph();
        doc.components = std::move(checked.components);
        doc.wires = std::move(checked.wires);
        record(before, title);
        scene->clearSelection();
        for (const auto &id : copies)
            if (auto *part = parts.value(id)) part->setSelected(true);
    }
    void duplicateSelection() {
        insertFragment(selectedFragment(), QPointF(30, 30), QStringLiteral("Дублирование"));
    }
    void copySelectionToClipboard() const {
        const auto fragment = selectedFragment();
        if (fragment.components.isEmpty()) return;
        const auto data = encoded(fragment);
        if (data.size() > circuitClipboardLimit) return;
        auto *mime = new QMimeData;
        mime->setData(QLatin1String(circuitClipboardMime), data);
        QApplication::clipboard()->setMimeData(mime);
    }
    void pasteSelectionFromClipboard() {
        const auto *mime = QApplication::clipboard()->mimeData();
        if (!mime || !mime->hasFormat(QLatin1String(circuitClipboardMime))) return;
        const auto data = mime->data(QLatin1String(circuitClipboardMime));
        if (data.size() > circuitClipboardLimit) return;
        const auto json = QJsonDocument::fromJson(data);
        CircuitDocument fragment;
        if (!json.isObject() || !CircuitDocument::fromJson(json.object(), &fragment) || fragment.components.isEmpty()) return;

        const QPointF step(30, 30);
        const auto anchor = fragment.components.first().position;
        const auto visible = view->mapToScene(view->viewport()->rect()).boundingRect();
        QPointF offset = visible.contains(anchor + step) ? step : snapped(visible.center()) - anchor;
        QSet<QPair<qreal, qreal>> existing;
        for (const auto &part : doc.components) existing.insert({part.position.x(), part.position.y()});
        while (existing.contains({anchor.x() + offset.x(), anchor.y() + offset.y()})) offset += step;
        insertFragment(fragment, offset, QStringLiteral("Вставка"));
    }
    void clearForm(){
        for(int i=0;i<form->count();++i)if(auto *widget=form->itemAt(i)->widget()){
            widget->blockSignals(true);for(auto *child:widget->findChildren<QWidget*>())child->blockSignals(true);
        }
        while(form->rowCount())form->removeRow(0);
    }
    void positionProperties() {
        if(!scene||!view||!properties||!workspaceTabs)return;
        positionRunControls();
        updateRotationHandle();
        if(!properties->isVisible()||workspaceTabs->currentIndex()!=1)return;
        QPainterPath protectedBody;
        if(auto *part=parts.value(selectedComponent())){QPainterPath box;box.addRect(part->boundingRect());protectedBody=view->viewportTransform().map(part->mapToScene(box));}
        else if(auto *item=wireItems.value(selectedWire()))protectedBody=view->viewportTransform().map(item->mapToScene(item->shape()));
        else return;
        if(rotationHandle)protectedBody=protectedBody.united(view->viewportTransform().map(rotationHandle->mapToScene(rotationHandle->shape())));
        const auto rectangle=protectedBody.boundingRect();
        const int availableWidth=qMax(180,view->viewport()->width()-12),availableHeight=qMax(100,view->viewport()->height()-12);
        const int width=qMin(availableWidth,qBound(260,form->sizeHint().width()+6,340));
        const int height=qMin(availableHeight,qMax(70,form->sizeHint().height()+6));
        properties->resize(width,height);
        const int maxX=qMax(6,view->viewport()->width()-properties->width()-6),maxY=qMax(6,view->viewport()->height()-properties->height()-6);
        const auto clamped=[&](QPointF point){return QPoint(qBound(6,qRound(point.x()),maxX),qBound(6,qRound(point.y()),maxY));};
        // Prefer the space above the part. Clamping an above-only anchor to
        // the top edge used to hide the selected LED beneath its own palette.
        const QList<QPointF> candidates={
            {rectangle.center().x()-width/2.0,rectangle.top()-height-12},
            {rectangle.right()+12,rectangle.center().y()-height/2.0},
            {rectangle.left()-width-12,rectangle.center().y()-height/2.0},
            {rectangle.center().x()-width/2.0,rectangle.bottom()+12},
            {6,6},{double(maxX),6},{6,double(maxY)},{double(maxX),double(maxY)}};
        QPoint position=clamped(candidates.first());
        for(const auto &candidate:candidates){const auto point=clamped(candidate);const auto occupied=QRectF(point,QSizeF(width,height)).adjusted(-3,-3,3,3);const bool coversControls=runControls&&runControls->parentWidget()==view->viewport()&&runControls->isVisible()&&occupied.intersects(QRectF(runControls->geometry()));if(!protectedBody.intersects(occupied)&&!coversControls){position=point;break;}}
        properties->move(position);properties->raise();if(runControls)runControls->raise();
    }
    void addNumberParameter(const QString &id,const QString &key,double value) {
        QString label=key;QList<QPair<QString,double>> units;
        if(key=="address"){
            auto *spin=new QSpinBox(properties);spin->setObjectName("parameter_address");spin->setRange(0,127);spin->setDisplayIntegerBase(16);spin->setPrefix("0x");spin->setValue(int(value));form->addRow(studio::Localization::text("Адрес устройства"),spin);
            QObject::connect(spin,&QSpinBox::editingFinished,q,[this,spin,id]{const auto before=graph();if(auto *component=doc.component(id)){component->parameters["address"]=spin->value();record(before,QStringLiteral("Адрес устройства"),false,false);}});return;
        }
        if(key=="resistance"){label=QStringLiteral("Сопротивление");units={{QStringLiteral("Ом"),1},{QStringLiteral("кОм"),1000},{QStringLiteral("МОм"),1e6}};}
        else if(key=="capacitance"){label=QStringLiteral("Ёмкость");units={{QStringLiteral("пФ"),1e-12},{QStringLiteral("нФ"),1e-9},{QStringLiteral("мкФ"),1e-6},{QStringLiteral("мФ"),1e-3}};}
        else if(key=="inductance"){label=QStringLiteral("Индуктивность");units={{QStringLiteral("мкГн"),1e-6},{QStringLiteral("мГн"),1e-3},{QStringLiteral("Гн"),1}};}
        else if(key=="frequency"){label=QStringLiteral("Частота");units={{QStringLiteral("Гц"),1},{QStringLiteral("кГц"),1000},{QStringLiteral("МГц"),1e6}};}
        else if(key=="position"){label=QStringLiteral("Положение");const auto *component=doc.component(id);const auto *definition=component?ComponentCatalog::find(component->typeId):nullptr;if(definition&&definition->model=="potentiometer")units={{QStringLiteral("%"),.01}};}
        else if(key=="rmsVoltage")label=Localization::text("Действующее напряжение, В");
        else if(key=="voltage")label=QStringLiteral("Напряжение, В");
        else if(key=="forwardVoltage")label=QStringLiteral("Падение напряжения, В");
        else if(key=="zenerVoltage")label=QStringLiteral("Напряжение стабилизации, В");
        else if(key=="amplitude")label=QStringLiteral("Амплитуда, В");
        else if(key=="offset")label=QStringLiteral("Смещение, В");
        else if(key=="outputResistance")label=QStringLiteral("Выходное сопротивление, Ом");
        else if(key=="initialVoltage")label=QStringLiteral("Начальное напряжение, В");
        else if(key=="initialCurrent")label=QStringLiteral("Начальный ток, А");
        else if(key=="onResistance")label=QStringLiteral("Сопротивление открытого, Ом");
        else if(key=="threshold"||key.startsWith("_"))return;
        static const QMap<QString,QString> labels={
            {"temperature",QStringLiteral("Температура, °C")},{"illuminance",QStringLiteral("Освещённость, лк")},
            {"lightLevel",QStringLiteral("Освещённость, %")},{"gasLevel",QStringLiteral("Уровень газа, %")},{"bendAngle",QStringLiteral("Изгиб, °")},
            {"illumination",QStringLiteral("Освещённость, %")},{"moisture",QStringLiteral("Влажность, %")},
            {"force",QStringLiteral("Сила нажатия, Н")},{"gasResistance",QStringLiteral("Сопротивление датчика, Ом")},
            {"distance",QStringLiteral("Расстояние, см")},{"nominalVoltage",QStringLiteral("Номинальное напряжение, В")},
            {"power",QStringLiteral("Мощность, Вт")},{"powerRating",QStringLiteral("Допустимая мощность, Вт")},
            {"windingResistance",QStringLiteral("Сопротивление обмотки, Ом")},{"noLoadRpm",QStringLiteral("Обороты без нагрузки, об/мин")},
            {"stepsPerRevolution",QStringLiteral("Полных шагов на оборот")},{"stepAngleDegrees",QStringLiteral("Угол полного шага, °")},
            {"timeConstant",QStringLiteral("Время разгона, с")},{"encoderPulses",QStringLiteral("Импульсов на оборот")},
            {"minimumPulse",QStringLiteral("Импульс 0°, мкс")},{"maximumPulse",QStringLiteral("Импульс 180°, мкс")},
            {"address",QStringLiteral("Адрес устройства")},{"command",QStringLiteral("Код кнопки пульта")},
            {"openCircuitVoltage",QStringLiteral("Напряжение без нагрузки, В")},{"internalResistance",QStringLiteral("Внутреннее сопротивление, Ом")},
            {"coilVoltage",QStringLiteral("Напряжение катушки, В")},{"coilResistance",QStringLiteral("Сопротивление катушки, Ом")}};
        if(key=="currentLimit")label=QStringLiteral("Ограничение тока, А");
        if(key=="powerPin")label=QStringLiteral("Вывод питания");
        else if(key=="groundPin")label=QStringLiteral("Вывод земли");
        if(labels.contains(key))label=labels.value(key);
        if(key.size()>6&&key.startsWith("output")&&key.at(6).isDigit()&&key.mid(6).toInt()<=20){
            auto *choice=new QComboBox(properties);choice->setObjectName("parameter_"+key);choice->addItem(studio::Localization::text("Вход"),-1);choice->addItem(studio::Localization::text("Низкий уровень (0)"),0);choice->addItem(studio::Localization::text("Высокий уровень (1)"),1);choice->setCurrentIndex(qMax(0,choice->findData(int(value))));form->addRow(studio::Localization::text("Вывод P")+key.mid(6),choice);
            QObject::connect(choice,QOverload<int>::of(&QComboBox::currentIndexChanged),q,[this,choice,id,key]{const auto before=graph();if(auto *c=doc.component(id)){c->parameters[key]=choice->currentData().toInt();record(before,QStringLiteral("Состояние вывода"),false,false);}});return;
        }
        auto *row=new QWidget(properties);auto *layout=new QHBoxLayout(row);layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
        auto *spin=new CompactNumberSpinBox(row);spin->setObjectName("parameter_"+key);spin->setDecimals(6);spin->setRange(-1e9,1e9);spin->setKeyboardTracking(false);spin->setMinimumWidth(100);layout->addWidget(spin,1);
        QComboBox *unit=nullptr;int selected=0;
        if(!units.isEmpty()){
            for(int i=0;i<units.size();++i)if(std::abs(value)>=units[i].second)selected=i;
            unit=new QComboBox(row);unit->setObjectName("unit_"+key);for(const auto &u:units)unit->addItem(u.first,u.second);unit->setCurrentIndex(selected);unit->setMinimumWidth(58);layout->addWidget(unit);
        }
        if(key=="position")spin->setRange(0,units.isEmpty()?1:100);
        else if(key=="currentLimit")spin->setRange(.001,5);
        else if(key=="rmsVoltage")spin->setRange(0,220);
        else if(key=="voltage"){
            const auto *component=doc.component(id);
            if(component&&component->typeId=="voltage-source")spin->setRange(0,30);
            else if(component&&ComponentCatalog::fixedBattery(component->typeId)){
                value=ComponentCatalog::find(component->typeId)->defaults.value("voltage").toDouble();
                spin->setRange(value,value);
                spin->setReadOnly(true);
                spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
            }
        }
        else if(key=="noLoadRpm"){spin->setDecimals(0);spin->setRange(0,100000);}
        else if(key=="stepsPerRevolution"){spin->setDecimals(0);spin->setRange(1,100000);}
        else if(key=="stepAngleDegrees"){spin->setDecimals(4);spin->setRange(.001,360);}
        else if(key=="illumination"||key=="moisture"||key=="lightLevel"||key=="gasLevel")spin->setRange(0,100);
        else if(key=="bendAngle")spin->setRange(0,180);
        else if(key=="address"||key=="command"||key=="encoderPulses"){spin->setDecimals(0);spin->setRange(0,key=="address"?127:65535);}
        else if(key=="powerPin"||key=="groundPin"){spin->setDecimals(0);spin->setRange(1,8);}
        else if(key=="resistance"||key=="capacitance"||key=="inductance"||key=="frequency"||key=="onResistance"||key=="outputResistance")spin->setMinimum(.000001);
        spin->setValue(value/(unit?unit->currentData().toDouble():1));form->addRow(label,row);
        const auto commitValue = [this,spin,unit,id,key] {
            const auto before=graph();if(auto *c=doc.component(id)){
                c->parameters[key]=spin->value()*(unit?unit->currentData().toDouble():1);record(before,QStringLiteral("Параметр"),false,false);
            }
        };
        QObject::connect(spin, &QDoubleSpinBox::editingFinished, q, commitValue);
        if(unit)QObject::connect(unit,QOverload<int>::of(&QComboBox::currentIndexChanged),q,[spin,commitValue] {
            spin->interpretText();
            commitValue();
        });
    }
    void addColorPalette(const QString &label,const QString &name,const QColor &selected,
                         std::function<void(const QColor&)> changed) {
        auto *palette=new QWidget(properties);palette->setObjectName(name);
        auto *layout=new QGridLayout(palette);layout->setContentsMargins(0,0,0,0);layout->setSpacing(4);
        auto *group=new QButtonGroup(palette);group->setExclusive(true);
        const QList<QPair<QString,QString>> colors={
            {"#202020",QStringLiteral("Чёрный")},{"#e44141",QStringLiteral("Красный")},
            {"#e58a25",QStringLiteral("Оранжевый")},{"#e3c92e",QStringLiteral("Жёлтый")},
            {"#31b968",QStringLiteral("Зелёный")},{"#2687dc",QStringLiteral("Синий")},
            {"#a868d3",QStringLiteral("Фиолетовый")},{"#e9edf1",QStringLiteral("Белый")}};
        int index=0;
        for(const auto &entry:colors){
            auto *button=new QToolButton(palette);button->setObjectName(name+"_"+entry.first.mid(1));
            button->setProperty("color",entry.first);button->setAccessibleName(entry.second);button->setToolTip(entry.second);
            button->setCheckable(true);button->setChecked(selected==QColor(entry.first));button->setFixedSize(30,27);
            button->setStyleSheet(QStringLiteral("QToolButton {background:%1;border:2px solid #80909e;border-radius:4px;} QToolButton:hover {border:2px solid #ffffff;} QToolButton:checked {border:3px solid #4ed8eb;}").arg(entry.first));
            group->addButton(button);layout->addWidget(button,index/4,index%4);++index;
            QObject::connect(button,&QToolButton::clicked,q,[changed,color=QColor(entry.first)]{changed(color);});
        }
        form->addRow(label,palette);
    }
    void updateComponentReadout() {
        const auto id=selectedComponent();const auto *c=doc.component(id);if(!c)return;
        auto *voltage=properties->findChild<QLabel*>("componentVoltageReading");
        auto *current=properties->findChild<QLabel*>("componentCurrentReading");
        auto *position=properties->findChild<QLabel*>("componentPositionReading");
        if(voltage){const auto p=PinRef{id,"p"}.key(),n=PinRef{id,"n"}.key();voltage->setText(latest.success&&latest.voltages.contains(p)&&latest.voltages.contains(n)?voltageText(latest.voltages.value(p)-latest.voltages.value(n)):QStringLiteral("—"));}
        if(current)current->setText(latest.success&&latest.currents.contains(id)?currentText(latest.currents.value(id)):QStringLiteral("—"));
        if(position)position->setText(latest.success&&!latest.texts.value(id).isEmpty()?latest.texts.value(id):QStringLiteral("—"));
    }
    void updateProperties() {
        if(rebuilding)return;
        updateRotationHandle();
        if(!rotatingPart.isEmpty()||!controlledPart.isEmpty()){properties->hide();return;}
        const auto id=selectedComponent();const auto wireId=selectedWire();
        const QString next=!id.isEmpty()?"part:"+id:!wireId.isEmpty()?"wire:"+wireId:QString();
        if(next==propertySelection){if(!next.isEmpty()&&workspaceTabs->currentIndex()==1){properties->show();positionProperties();}return;}
        propertySelection=next;
        for(auto *item:wireItems)for(auto *child:item->childItems())delete child;
        clearForm();
        if(next.isEmpty()){properties->hide();return;}
        auto *head=new QWidget(properties);auto *headLayout=new QHBoxLayout(head);headLayout->setContentsMargins(0,0,0,0);
        auto *title=new QLabel(head);title->setWordWrap(true);auto font=title->font();font.setBold(true);title->setFont(font);headLayout->addWidget(title,1);
        auto *close=new QToolButton(head);close->setText(QStringLiteral("×"));close->setToolTip(studio::Localization::text("Скрыть параметры"));headLayout->addWidget(close);form->addRow(head);
        QObject::connect(close,&QToolButton::clicked,q,[this]{properties->hide();});
        if(auto *c=doc.component(id)){
            const auto *def=ComponentCatalog::find(c->typeId);title->setText(def ? Localization::text(def->name) : c->typeId);
            for(auto it=c->parameters.begin();it!=c->parameters.end();++it){
                const auto key=it.key();const auto value=it.value();
                const bool motor=QStringList{"dc-motor","gearmotor","encoder-motor","vibration-motor"}.contains(c->typeId);
                if(motor&&key!="noLoadRpm")continue;
                if(stepperMotor(c->typeId)&&(c->typeId!="stepper-nema17"||!QStringList{"stepsPerRevolution","stepAngleDegrees"}.contains(key)))continue;
                if(c->typeId.startsWith("stepper-driver-")&&key!="currentLimit")continue;
                if(c->typeId=="micro-servo"&&(key=="minimumPulse"||key=="maximumPulse"))continue;
                if(c->typeId=="ir-remote")continue;
                if(QStringList{"forwardVoltage","powerRating","openCircuitVoltage","onResistance","outputResistance","windingResistance","timeConstant","coilResistance","initialVoltage","initialCurrent","internalResistance","encoderPulses","beta","gain","threshold"}.contains(key))continue;
                if(parts.value(id)&&!parts.value(id)->controls.isEmpty()&&QStringList{"closed","switches","pressedKey"}.contains(key))continue;
                if(c->typeId=="slide-switch"&&key=="position")continue;
                if((c->typeId=="ac-source"||c->typeId=="signal-generator"||c->typeId=="voltage-source")&&key=="enabled")continue;
                if((c->typeId=="photoresistor"||c->typeId=="flex-sensor")&&key=="resistance")continue;
                if(c->typeId=="gas-sensor"&&key=="gasResistance")continue;
                if(def&&(def->model=="breadboard"||(def->model=="arduino"&&key!="usbPowered")))continue;
                if(key.startsWith("_")||key=="sensitivity"||key=="polarized"||key=="model"||key=="mcu"||key=="fqbn"||key=="rows"||key=="rails"||key=="railHoles"||key=="railSplitAt"||key=="frequencyHz")continue;
                if(value.isDouble())addNumberParameter(id,key,value.toDouble());
                else if(value.isBool()){
                    auto *check=new QCheckBox(key=="closed"?studio::Localization::text("Замкнут"):key=="usbPowered"?studio::Localization::text("Питание от USB"):key=="motion"?studio::Localization::text("Обнаружено движение"):key=="active"?studio::Localization::text("Сигнал приёмника активен"):key=="commonAnode"?studio::Localization::text("Общий анод"):key=="transmitting"?studio::Localization::text("Кнопка пульта удерживается"):key,properties);check->setObjectName("parameter_"+key);check->setChecked(value.toBool());form->addRow(check);
                    QObject::connect(check,&QCheckBox::toggled,q,[this,id,key](bool on){const auto before=graph();if(auto *c=doc.component(id)){c->parameters[key]=on;record(before,QStringLiteral("Параметр"),false,key=="usbPowered");}});
                }else if(value.isString()){
                    if(key=="color"){
                        addColorPalette(QStringLiteral("Цвет светодиода"),"ledColor",QColor(value.toString()),[this,id,key](const QColor &color){const auto before=graph();if(auto *c=doc.component(id)){c->parameters[key]=color.name();record(before,QStringLiteral("Цвет светодиода"),false,false);}});
                    }else if(key=="waveform"||key=="mode"){
                        auto *choice=new QComboBox(properties);choice->setObjectName("parameter_"+key);
                        const QList<QPair<QString,QString>> values=key=="waveform"?QList<QPair<QString,QString>>{{QStringLiteral("Синус"),"sine"},{QStringLiteral("Меандр"),"square"},{QStringLiteral("Треугольник"),"triangle"}}:QList<QPair<QString,QString>>{{QStringLiteral("Напряжение"),"voltage"},{QStringLiteral("Ток"),"current"},{QStringLiteral("Сопротивление"),"resistance"},{Localization::text("Действующее напряжение, В"),"rms"}};
                        for(const auto &entry:values)choice->addItem(entry.first,entry.second);choice->setCurrentIndex(qMax(0,choice->findData(value.toString())));form->addRow(key=="waveform"?studio::Localization::text("Форма сигнала"):studio::Localization::text("Измерение"),choice);
                        QObject::connect(choice,QOverload<int>::of(&QComboBox::currentIndexChanged),q,[this,choice,id,key]{const auto before=graph();if(auto *c=doc.component(id)){c->parameters[key]=choice->currentData().toString();record(before,QStringLiteral("Параметр"),false,false);}});
                    }else{
                        static const QMap<QString,QString> labels={{"switches",QStringLiteral("Включённые секции")},{"pressedKey",QStringLiteral("Нажатая клавиша")},{"powerPin",QStringLiteral("Вывод питания")},{"groundPin",QStringLiteral("Вывод земли")},{"text",QStringLiteral("Текст")}};
                        if(!labels.contains(key))continue;
                        auto *edit=new QLineEdit(value.toString(),properties);edit->setObjectName("parameter_"+key);form->addRow(labels.value(key),edit);
                        if(key=="switches")edit->setPlaceholderText(studio::Localization::text("Например: 1,3"));
                        if(key=="pressedKey")edit->setPlaceholderText(studio::Localization::text("0–9, A–D, *, #; пусто — отпущена"));
                        QObject::connect(edit,&QLineEdit::editingFinished,q,[this,edit,id,key]{const auto before=graph();if(auto *c=doc.component(id)){c->parameters[key]=edit->text();record(before,QStringLiteral("Параметр"),false,false);}});
                    }
                }
            }
            if(def&&def->model=="led"){
                auto *voltage=new QLabel(properties);voltage->setObjectName("componentVoltageReading");form->addRow(studio::Localization::text("Напряжение на LED"),voltage);
                auto *current=new QLabel(properties);current->setObjectName("componentCurrentReading");form->addRow(studio::Localization::text("Ток через LED"),current);
                auto *hint=new QLabel(studio::Localization::text("Показания появятся после запуска модели."),properties);hint->setWordWrap(true);form->addRow(hint);updateComponentReadout();
            }
            if(stepperMotor(c->typeId)){
                auto *position=new QLabel(properties);position->setObjectName("componentPositionReading");position->setWordWrap(true);form->addRow(studio::Localization::text("Положение вала"),position);
                auto *hint=new QLabel(studio::Localization::text("Вращение задаётся подключённым драйвером и программой."),properties);hint->setWordWrap(true);form->addRow(hint);updateComponentReadout();
            }
            if(form->rowCount()==1)form->addRow(new QLabel(parts.value(id)&&!parts.value(id)->controls.isEmpty()?studio::Localization::text("Управление — на самой детали."):studio::Localization::text("Параметры не требуются"),properties));
        }else if(auto *w=wire(wireId)){
            title->setText(studio::Localization::text("Провод: %1 → %2").arg(displayPin(w->from),displayPin(w->to)));
            addColorPalette(QStringLiteral("Цвет провода"),"wireColor",w->color,[this,wireId](const QColor &color){const auto before=graph();if(auto *w=wire(wireId)){w->color=color;w->automaticColor=false;record(before,QStringLiteral("Цвет провода"),false,false);}});
            auto *clear=new QPushButton(studio::Localization::text("Сбросить маршрут"),properties);form->addRow(clear);
            QObject::connect(clear,&QPushButton::clicked,q,[this,wireId]{const auto before=graph();if(auto *w=wire(wireId))w->route.clear();record(before,QStringLiteral("Маршрут провода"));});
            auto *hint=new QLabel(studio::Localization::text("Двойной щелчок добавляет поворот. Точки маршрута можно перетаскивать."),properties);hint->setWordWrap(true);form->addRow(hint);
            auto *dragHint = new QLabel(Localization::text("Перетащи участок провода для сдвига, а конец — для переподключения."), properties);
            dragHint->setWordWrap(true); form->addRow(dragHint);
            for(int i=0;i<w->route.size();++i){auto *point=new WaypointItem(w->route[i],wireItems.value(wireId),[this]{beginDrag();},[this,wireId,i](QPointF p){if(auto *w=wire(wireId))if(i<w->route.size())w->route[i]=p;updateWirePaths();},[this]{endDrag();});point->setData(0,QStringLiteral("wireWaypoint"));point->setData(1,wireId);point->setData(2,i);}
        }
        if(workspaceTabs->currentIndex()==1){properties->show();positionProperties();}else properties->hide();
    }
    QIcon catalogueIcon(const ComponentDefinition &definition) const {
        QPixmap art=ComponentAppearance::thumbnail(definition.id,QSize(104,76));
        if(art.isNull()){
            art=QPixmap(104,76);art.fill(Qt::transparent);QPainter painter(&art);painter.setRenderHint(QPainter::Antialiasing);
            QRectF box=ComponentAppearance::bounds(definition.id);if(box.isEmpty())for(const auto &pin:definition.pins)box=box.isNull()?QRectF(pin.position,QSizeF(1,1)):box.united(QRectF(pin.position,QSizeF(1,1)));
            box=box.adjusted(-8,-10,8,10);const double scale=qMin(100/box.width(),70/box.height());painter.translate(52,38);painter.scale(scale,scale);painter.translate(-box.center());drawComponent(&painter,&definition,definition.defaults,box,light,0,false);
        }
        return QIcon(art);
    }
    void fillCatalog(const QString &filter={}) {
        const QString selected=catalog->currentItem()?catalog->currentItem()->data(Qt::UserRole).toString():QString();catalog->clear();
        const auto group=category?category->currentData().toString():QString();
        for(const auto &definition:ComponentCatalog::all()){
            if(!definition.implemented||!definition.catalogVisible)continue;
            if(!group.isEmpty()&&definition.category!=group)continue;
            const auto name = Localization::text(definition.name);
            const auto categoryName = Localization::text(definition.category);
            if (!filter.isEmpty() && !name.contains(filter, Qt::CaseInsensitive) &&
                !definition.name.contains(filter, Qt::CaseInsensitive) && !definition.id.contains(filter, Qt::CaseInsensitive) &&
                !categoryName.contains(filter, Qt::CaseInsensitive) && !definition.category.contains(filter, Qt::CaseInsensitive)) continue;
            auto *item = new QListWidgetItem(catalogueIcon(definition), name, catalog);
            item->setData(Qt::UserRole, definition.id);
            item->setToolTip(name + "\n" + Localization::text(definition.status));
            item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
            const auto board = boardForPart(definition);
            if (!board.isEmpty() && !boardAvailable(board)) {
                item->setFlags(item->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsDragEnabled));
                item->setToolTip(InstalledComponents::unavailableReason(InstalledComponents::forArduinoBoard(board)));
            }
            if(definition.id==selected)catalog->setCurrentItem(item);
        }
    }
    void addEditor(const QString &name,const QString &text) {
        auto *editor=new CodeEditor(sources);editor->setObjectName("arduinoEditor_"+name);editor->setLanguage("cpp");editor->setCppCommands(ArduinoReference::completionCommands());editor->setLightTheme(light);editor->setSource(text);editor->markSaved();
        QObject::connect(editor,&CodeEditor::commandHelpRequested,q,&CircuitWorkspace::commandHelpRequested);
        QObject::connect(editor,&CodeEditor::pythonDiagnosticsRequested,editor,
            [this,editor,name](quint64 revision,const QString &text,const QStringList &){
                studio::NativeCheck::start(editor,revision,QDir(sketchDir).absoluteFilePath(name),text,{},doc.boardId,doc.sources);
            });
        editors[name]=editor;sources->addTab(editor,name);
        QObject::connect(editor,&QPlainTextEdit::textChanged,q,[this,name,editor]{if(loadingSources)return;const auto text=editor->source();if(doc.sources.value(name)==text)return;doc.sources[name]=text;haltSimulation();notify();});
    }
    void rebuildSources() {
        loadingSources=true;editors.clear();while(sources->count()){auto *w=sources->widget(0);sources->removeTab(0);delete w;}
        for(auto it=doc.sources.begin();it!=doc.sources.end();++it)addEditor(it.key(),it.value());loadingSources=false;
    }
    void addSourceDialog() {
        bool ok=false;const QString name=QInputDialog::getText(q,studio::Localization::text("Новый исходный файл"),studio::Localization::text("Имя (.ino, .cpp или .h):"),QLineEdit::Normal,QStringLiteral("module.h"),&ok);
        if(!ok)return;if(!CircuitDocument::validSourceName(name)){error(QStringLiteral("Недопустимое имя исходного файла"));return;}
        if(editors.contains(name)){sources->setCurrentWidget(editors[name]);return;}
        q->setSourceFile(name,QString());sources->setCurrentWidget(editors[name]);
    }
    void removeSource(int index) {
        if(index<0)return;const auto name=sources->tabText(index);
        if(doc.sources.size()<=1){error(QStringLiteral("В проекте должен остаться хотя бы один исходный файл"));return;}
        if(QMessageBox::question(q,studio::Localization::text("Удалить файл"),studio::Localization::text("Удалить %1 из проекта?").arg(name))!=QMessageBox::Yes)return;
        haltSimulation();auto *w=sources->widget(index);sources->removeTab(index);editors.remove(name);doc.sources.remove(name);delete w;notify();
    }
    QByteArray fingerprint() const {
        QJsonObject o{{"board",doc.boardId}};QJsonObject s,l;for(auto it=doc.sources.begin();it!=doc.sources.end();++it)s[it.key()]=it.value();for(auto it=doc.libraries.begin();it!=doc.libraries.end();++it)l[it.key()]=it.value();o["sources"]=s;o["libraries"]=l;
        return QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256);
    }
    bool prepareSketch() {
        QString primary;for(auto it=doc.sources.begin();it!=doc.sources.end();++it)if(it.key().endsWith(".ino",Qt::CaseInsensitive)){primary=it.key();break;}
        if(primary.isEmpty()){error(QStringLiteral("Для Arduino нужен основной файл .ino"));return false;}
        if(!buildRoot.isValid()){error(QStringLiteral("Не удалось создать временную папку сборки"));return false;}
        const QString basename=QFileInfo(primary).completeBaseName();sketchDir=buildRoot.path()+"/source/"+basename;buildDir=buildRoot.path()+"/build";
#ifdef Q_OS_WIN
        // Case-preserving Windows filesystems can leave the old spelling on
        // disk when writing through a path with different capitalization.
        const QDir sourceRoot(buildRoot.path() + "/source");
        for (const auto &name : sourceRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (name != basename && name.compare(basename, Qt::CaseInsensitive) == 0
                && !QDir(sourceRoot.filePath(name)).removeRecursively()) {
                error(QStringLiteral("Не удалось очистить папку исходников сборки")); return false;
            }
        }
#endif
        if(!QDir().mkpath(sketchDir)){error(QStringLiteral("Не удалось создать папку исходников"));return false;}
        QDir staged(sketchDir);
        for (const auto &name : staged.entryList(QDir::Files | QDir::Hidden)) {
            if (!doc.sources.contains(name) && !staged.remove(name)) {
                error(QStringLiteral("Не удалось очистить папку исходников сборки")); return false;
            }
        }
        for (auto it = doc.sources.cbegin(); it != doc.sources.cend(); ++it) {
            if (!CircuitDocument::validSourceName(it.key())) {
                error(QStringLiteral("Недопустимое имя: ") + it.key()); return false;
            }
            const auto path = staged.filePath(it.key());
            const auto bytes = it.value().toUtf8();
            QFile old(path);
            if (old.open(QIODevice::ReadOnly) && old.readAll() == bytes && old.error() == QFile::NoError) continue;
            old.close();
            QSaveFile file(path);
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
                error(QStringLiteral("Не удалось записать ") + it.key()); return false;
            }
        }
        for(auto *e:editors)e->clearDiagnostics();buildFingerprint=fingerprint();buildGeneration=operationGeneration;return true;
    }
    void compile(bool simulate=false,bool upload=false) {
        if (!boardAvailable(doc.boardId)) {
            error(InstalledComponents::unavailableReason(InstalledComponents::forArduinoBoard(doc.boardId)));
            return;
        }
        haltSimulation();queuedSim=simulate;queuedUpload=upload;
        QTimer::singleShot(0,q,[this]{updateRunControls();});
        if(tool->monitoring()){
            const auto generation=operationGeneration;const auto expected=fingerprint();const auto expectedPort=ports->currentText().trimmed();
            afterMonitorStop=[this,simulate,upload,generation,expected,expectedPort]{if(generation==operationGeneration&&expected==fingerprint()&&expectedPort==ports->currentText().trimmed())compile(simulate,upload);};
            state->setText(studio::Localization::text("Закрываем сообщения платы перед загрузкой…"));tool->stop();return;
        }
        if(tool->initializing()){state->setText(studio::Localization::text("Подготовка Arduino… Дождись завершения первого запуска."));queuedSim=queuedUpload=false;return;}
        if(tool->busy()){error(QStringLiteral("Дождись завершения действия или нажми «Остановить модель»"));queuedSim=queuedUpload=false;return;}
        if(!tool->available()){error(QStringLiteral("Инструменты Arduino недоступны. Проверь, что обновление распаковано целиком рядом с программой."));queuedSim=queuedUpload=false;return;}
        if(!prepareSketch()){queuedSim=queuedUpload=false;return;}
        if(simulate&&!avr->available()){error(QStringLiteral("AVR-симулятор недоступен в этой установке"));queuedSim=false;return;}
        state->setText(studio::Localization::text("Компиляция Arduino…"));
        if (!simulate || bottom->currentWidget() != scope) bottom->setCurrentWidget(log);
        QStringList libraries;for(auto it=doc.libraries.begin();it!=doc.libraries.end();++it)libraries.append(it.key()+(it.value().isEmpty()?QString():"@"+it.value()));
        const auto frequency = simulate ? boardFrequency() : SimulationClock::Frequency;
        if (frequency != SimulationClock::Frequency) buildDir += QStringLiteral("-avr-%1").arg(frequency);
        if(!tool->compile(sketchDir,doc.boardId,buildDir,libraries,
                          frequency == SimulationClock::Frequency ? 0 : frequency)){queuedSim=queuedUpload=false;}
        updateRunControls();
    }
    QList<CircuitComponent> boardParts() const {
        QList<CircuitComponent> result;for(const auto &c:doc.components){const auto *d=ComponentCatalog::find(c.typeId);if(d&&(d->model=="avr"||d->model=="arduino"||c.typeId=="arduino.uno"||c.typeId=="arduino.nano"||c.typeId=="arduino.mega"))result.append(c);}return result;
    }
    quint64 boardFrequency() const {
        const auto boards = boardParts();
        if (boards.isEmpty() || doc.boardId == "mega") return SimulationClock::Frequency;
        const auto value = boards.first().parameters.value("frequency").toDouble(SimulationClock::Frequency);
        if (!std::isfinite(value) || value < 1 || value > SimulationClock::MaximumFrequency)
            return SimulationClock::Frequency;
        return quint64(qRound64(value));
    }
    QMap<QString, double> avrInputs(const CircuitComponent &board) const {
        return avrCircuitInputs(doc, board, latest.voltages);
    }
    void updateScopeChannels() {
        QStringList ids;
        for (const auto &component : doc.components) {
            auto *part = parts.value(component.id);
            if (!part || !part->definition || part->definition->model != "oscilloscope") continue;
            part->scopeIndex = ids.size();
            part->setToolTip(scopeProbeLabel(part->scopeIndex) + '\n' +
                             Localization::text("Двойной щелчок открывает график этого осциллографа"));
            part->update();
            ids.append(component.id);
        }
        scope->setProbes(ids);
    }
    bool openScopeAt(const QPointF &position) {
        for (auto *item : scene->items(position)) {
            auto *part = dynamic_cast<PartItem *>(item);
            if (!part) continue;
            if (part->scopeIndex < 0) return false;
            showOutput(scope);
            scope->openProbe(part->id);
            return true;
        }
        return false;
    }
    void advanceCircuit(double dt) {
        // A 10 ms AVR frame can coincide with both zero crossings of a 50 Hz source.
        // Subdivide only AC circuits. Keep every solver sample in the scope.
        const bool ac=std::any_of(doc.components.cbegin(),doc.components.cend(),
                                  [](const auto &c){return c.typeId=="ac-source";});
        const int steps=ac?std::max(1,int(std::ceil(dt/.0005))):1;
        const double step=dt/steps;
        for(int i=0;i<steps&&running;++i){
            simulationTime+=step;
            applyResult(solver.solve(doc,drives,step,weakDrives),step);
        }
    }
    void advanceAvrCircuit(double dt, const QMap<QString, double> &nextDrives,
                           const QMap<QString, double> &nextWeak) {
        // The helper reports a boundary after executing these cycles. Until
        // that instant the circuit was still driven by the previous outputs.
        if (dt > 0) {
            advanceCircuit(dt);
            if (!running) return;
        }
        if (nextDrives == drives && nextWeak == weakDrives) return;
        drives = nextDrives;
        weakDrives = nextWeak;
        applyResult(solver.settle(doc, drives, weakDrives), 0, true);
    }
    void startSimulation() {
        haltSimulation();solver.reset();latest={};simulationErrorShown=false;
        simulationTime=0;ledEmission.clear();lastPaint.invalidate();
        scope->clear();modelTime->setText(circuitModelTime(0));
        const auto b=boardParts();
        if(b.size()>1){error(QStringLiteral("Для AVR-симуляции сейчас поддерживается одна плата в схеме"));return;}
        if(b.isEmpty()) {
            const auto r=solver.solve(doc,{},0);applyResult(r);if(!r.success)return;
            running=true;wallClock.start();simulationClock.start(wallClock.nsecsElapsed());state->setText(studio::Localization::text("Модель схемы работает"));append(state->text()+"\n");timer.start(8);updateRunControls();emit q->simulationRequested(doc);return;
        }
        const auto type=b.first().typeId;
        const bool mega=type.contains("mega"),nano=type.contains("nano");
        if(mega&&!b.first().parameters.value("usbPowered").toBool(true)){error(QStringLiteral("Включи «Питание от USB» в параметрах платы, чтобы запустить модель."));return;}
        if((mega&&doc.boardId!="mega")||(nano&&!doc.boardId.startsWith("nano"))||(!mega&&!nano&&doc.boardId!="uno")){
            error(QStringLiteral("Плата в схеме отличается от выбранного профиля сборки"));return;
        }
        compile(true,false);
    }
    void haltSimulation() {
        ++operationGeneration;
        afterMonitorStop={};
        simulationClock.stop();wallClock.invalidate();
        const bool was=running||timer.isActive()||simulationArmed;queuedSim=queuedUpload=false;simulationArmed=false;timer.stop();avr->stop();running=false;waitingStep=false;drives.clear();weakDrives.clear();
        if(was){
            // Stop the graphical emission while retaining the final measurements and traces.
            ledEmission.clear();
            for (auto *part : parts) {
                const bool rgb = part->type == QLatin1String("led-rgb");
                if (!rgb && (!part->definition || (part->definition->model != QLatin1String("led") && part->type!="lamp"))) continue;
                latest.states.remove(part->id);
                part->brightness = 0;
                if (rgb) for (const auto &channel : {QStringLiteral("r"), QStringLiteral("g"), QStringLiteral("b")}) {
                    latest.states.remove(part->id + '/' + channel);
                    part->runtimeValues.remove('_' + channel);
                }
                part->update();
            }
            scope->refresh();
            modelTime->setText(circuitModelTime(simulationTime));
            state->setText(studio::Localization::text("Симуляция остановлена"));
            emit q->stopSimulationRequested();
        }
        updateRunControls();
    }
    quint64 nextInputCycles() const {
        if(latest.nextInputSeconds<=0)return 0;
        return qBound<quint64>(1,quint64(std::ceil(latest.nextInputSeconds*avr->frequencyHz())),160000);
    }
    void tick() {
        if(!running||waitingStep)return;
        if(!wallClock.isValid()||!simulationClock.active())return;
        const auto cycles=simulationClock.nextStep(wallClock.nsecsElapsed());if(!cycles)return;
        const auto b=boardParts();
        if(b.isEmpty()){const double dt=double(cycles)/SimulationClock::Frequency;simulationClock.completeStep(cycles);advanceCircuit(dt);if(running)QTimer::singleShot(0,q,[this]{tick();});return;}
        const auto inputs = avrInputs(b.first());
        // GPIO transitions are already delivered by the helper. Only request a
        // time boundary for the next pending peripheral event, including any
        // echo scheduled by a trigger that arrives inside the current batch.
        avr->setIoQuantum(nextInputCycles());
        waitingStep=true;avr->advance(cycles,inputs,true);
    }
    void applyResult(const CircuitResult &frame, double dt = 0, bool edge = false) {
        latest=frame;
        const auto &r = latest;
        if(!r.success){const bool first=!simulationErrorShown;haltSimulation();if(first){error(r.error);simulationErrorShown=true;}return;}
        QString boardFailure;
        if(running)for(const auto &board:boardParts())if(r.states.value(board.id+":failed")>0){boardFailure=QStringLiteral("Плата повреждена — исправь схему и запусти снова.");haltSimulation();break;}
        QMap<QString, double> traces;
        for (auto it = r.states.cbegin(); it != r.states.cend(); ++it) {
            const auto *part = parts.value(it.key());
            if (!part || !part->definition) continue;
            if (part->scopeIndex >= 0) traces.insert(it.key(), it.value());
            if (part->definition->model == "led" || part->type=="lamp") {
                const double previous = ledEmission.value(it.key(), it.value());
                const double blend = running ? -std::expm1(-dt / .02) : 1.0;
                ledEmission[it.key()] = previous + (it.value() - previous) * blend;
            }
        }
        scope->append(simulationTime, traces, edge);
        // Keep electrical sampling independent of the UI rate. Slow hosts
        // get extra CPU time for the solver while they are catching up.
        const int displayInterval=simulationClock.backlogCycles()>avr->frequencyHz()/50 ? 33 : 16;
        if (running && lastPaint.isValid() && lastPaint.elapsed() < displayInterval) return;
        lastPaint.restart();
        scope->refresh();
        modelTime->setText(circuitModelTime(simulationTime));
        bool anyFailed=false;
        for(auto it=parts.begin();it!=parts.end();++it){
            auto *part=it.value();
            const auto brightness=ledEmission.value(it.key(),r.states.value(it.key()));
            const bool brightnessChanged=part->brightness!=brightness;
            part->brightness=brightness;
            QJsonObject runtime;
            const bool failed=r.states.value(it.key()+":failed")>0;anyFailed|=failed;const auto reason=r.texts.value(it.key()+":failure");runtime.insert("_failed",failed);runtime.insert("_failureReason",reason);
            if(failed)runtime.insert("_failureAnimationTime",effectClock.isValid()?effectClock.elapsed()/1000.0:0.);
            part->setData(4,failed);
            const auto name = part->scopeIndex >= 0 ? scopeProbeLabel(part->scopeIndex)
                : part->definition ? Localization::text(part->definition->name) : part->type;
            const auto status = part->scopeIndex >= 0
                ? "\n" + Localization::text("Двойной щелчок открывает график этого осциллографа")
                : part->definition ? "\n" + Localization::text(part->definition->status) : QString();
            const auto reading = r.texts.value(it.key());
            const auto readingTip = reading.isEmpty() ? QString() : "\n" + Localization::text(reading);
            part->setToolTip(failed ? name + "\n" + Localization::text(reason) : name + status + readingTip);
            if(r.texts.contains(it.key()))runtime.insert("_displayText",r.texts.value(it.key()));
            const QString prefix=it.key()+'/';
            for(auto state=r.states.lowerBound(prefix);state!=r.states.end()&&state.key().startsWith(prefix);++state)runtime.insert('_'+state.key().mid(prefix.size()),state.value());
            if(brightnessChanged||part->runtimeValues!=runtime)part->setRuntimeValues(runtime);
        }
        if(anyFailed){if(!effectClock.isValid())effectClock.start();if(!effectTimer.isActive())effectTimer.start(40);}else{effectTimer.stop();effectClock.invalidate();}
        for(auto it=wireItems.begin();it!=wireItems.end();++it){auto *wire=it.value();
            const bool failed=r.states.value("wire:"+it.key()+":failed")>0;
            if(wire->failed==failed&&!failed)continue;
            wire->failed=failed;wire->failureReason=r.texts.value("wire:"+it.key()+":failure");wire->setData(4,wire->failed);wire->setToolTip(wire->failed?studio::Localization::text("Провод повреждён\n")+wire->failureReason:studio::Localization::text("Провод: двойной щелчок добавляет точку маршрута"));wire->update();}
        updateComponentReadout();
        if(bottom->isVisible()&&bottom->currentWidget()==readings)updateReadings();
        if(!r.warnings.isEmpty()&&!simulationErrorShown){append(r.warnings.join('\n')+"\n");simulationErrorShown=true;}
        if(!boardFailure.isEmpty()){state->setText(boardFailure);append(boardFailure+"\n");}
    }
    void updateReadings(){
        if(!readings||!latest.success)return;const auto &result=latest;QList<QPair<QString,QString>> values;
        for(auto it=result.currents.begin();it!=result.currents.end();++it){const auto *component=doc.component(it.key());const auto *definition=component?ComponentCatalog::find(component->typeId):nullptr;QString name=definition?definition->name:it.key();if(it.key().startsWith("wire:"))if(const auto *wire=this->wire(it.key().mid(5)))name=QStringLiteral("Провод ")+displayPin(wire->from)+" → "+displayPin(wire->to);values.append({name+QStringLiteral(" • ток"),currentText(it.value())});}
        for(auto it=result.states.begin();it!=result.states.end();++it){const auto *component=doc.component(it.key());const auto *definition=component?ComponentCatalog::find(component->typeId):nullptr;if(!definition||!QStringList{"multimeter","ammeter","oscilloscope"}.contains(definition->model))continue;const auto mode=component->parameters.value("mode").toString();const bool current=definition->model=="ammeter"||(definition->model=="multimeter"&&mode=="current");QString measurement;if(result.states.value(it.key()+"/measurementInvalid")>0)measurement=QStringLiteral("—");else if(definition->model=="multimeter"&&mode=="resistance")measurement=result.states.value(it.key()+"/overrange")>0?QStringLiteral("Обрыв"):resistanceText(it.value());else measurement=current?currentText(it.value()):voltageText(it.value());const auto *part=parts.value(it.key());const auto label=part&&part->scopeIndex>=0?scopeProbeLabel(part->scopeIndex):definition->name;values.append({label+QStringLiteral(" • показание"),measurement});}
        for(auto it=result.texts.begin();it!=result.texts.end();++it){const auto *component=doc.component(it.key());if(!component||!stepperMotor(component->typeId))continue;const auto *definition=ComponentCatalog::find(component->typeId);values.append({(definition?definition->name:component->typeId)+QStringLiteral(" • положение вала"),it.value()});}
        for(auto it=result.voltages.begin();it!=result.voltages.end();++it){const auto id=it.key().section(':',0,0);const auto *component=doc.component(id);const auto *definition=component?ComponentCatalog::find(component->typeId):nullptr;if(definition&&definition->model=="breadboard")continue;values.append({(definition?definition->name:id)+" • "+displayPin({id,it.key().section(':',1)}),voltageText(it.value())});}
        for(auto it=result.texts.begin();it!=result.texts.end();++it)if(it.key().endsWith(":failure")){const auto id=it.key().left(it.key().size()-8);const auto *component=doc.component(id);const auto *definition=component?ComponentCatalog::find(component->typeId):nullptr;values.append({definition?definition->name:QStringLiteral("Провод"),it.value()});}
        readings->setUpdatesEnabled(false);if(readings->rowCount()!=values.size())readings->setRowCount(values.size());
        for(int row=0;row<values.size();++row)for(int column=0;column<2;++column){const auto text=column==0?values[row].first:values[row].second;if(auto *item=readings->item(row,column)){if(item->text()!=text)item->setText(text);}else readings->setItem(row,column,new QTableWidgetItem(text));}
        readings->setUpdatesEnabled(true);
    }
    void diagnose(const QString &text) {
        static const QRegularExpression diagnostic(QStringLiteral("(?:^|\\n)([^\\n]+\\.(?:ino|cpp|h)):(\\d+):(?:\\d+:)?\\s*(?:fatal )?error:\\s*([^\\n]+)"));
        auto matches=diagnostic.globalMatch(text);while(matches.hasNext()){auto m=matches.next();const auto name=QFileInfo(m.captured(1)).fileName();if(auto *e=editors.value(name)){e->setDiagnostic(m.captured(2).toInt(),m.captured(3));sources->setCurrentWidget(e);}}
    }
    void receiveToolOutput(const QString &text) {
        updateRunControls();
        if(tool->monitoring())return; // Serial messages already go to their own view.
        toolOutputBuffer+=text;
        if(toolOutputBuffer.size()>2*1024*1024)toolOutputBuffer.remove(0,toolOutputBuffer.size()-2*1024*1024);
        // CLI JSON is transport data. Children see the result of the action,
        // and compiler diagnostics when necessary, rather than a raw protocol.
        const auto trimmed=text.trimmed();
        if(trimmed.startsWith(QStringLiteral("Подготовка Arduino"))||trimmed.startsWith(QStringLiteral("Проверка комплекта Arduino")))append(text);
    }
    void libraryDialog() {
        auto *dialog=new QDialog(q);dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->setWindowTitle(studio::Localization::text("Библиотеки Arduino"));dialog->resize(820,600);
        auto *layout=new QVBoxLayout(dialog);
        auto *hint=new QLabel(studio::Localization::text("Выбери библиотеку в списке и добавь её к проекту. Новую библиотеку можно найти по названию или установить из ZIP-архива."),dialog);hint->setWordWrap(true);layout->addWidget(hint);
        auto *row=new QHBoxLayout;auto *name=new QLineEdit(dialog);name->setPlaceholderText(studio::Localization::text("Название библиотеки"));auto *version=new QLineEdit(dialog);version->setPlaceholderText(studio::Localization::text("Версия (необязательно)"));row->addWidget(name,2);row->addWidget(version,1);layout->addLayout(row);
        auto *buttons=new QHBoxLayout;auto *find=new QPushButton(studio::Localization::text("Найти"),dialog);auto *install=new QPushButton(studio::Localization::text("Установить"),dialog);auto *zip=new QPushButton(studio::Localization::text("Из ZIP…"),dialog);auto *list=new QPushButton(studio::Localization::text("Обновить список"),dialog);buttons->addWidget(find);buttons->addWidget(install);buttons->addWidget(zip);buttons->addWidget(list);layout->addLayout(buttons);
        auto *installed=new QTableWidget(0,2,dialog);installed->setObjectName("arduinoInstalledLibraries");installed->setHorizontalHeaderLabels({studio::Localization::text("Установленный пакет"),studio::Localization::text("Версия")});installed->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);installed->setSelectionBehavior(QAbstractItemView::SelectRows);installed->setSelectionMode(QAbstractItemView::SingleSelection);installed->setEditTriggers(QAbstractItemView::NoEditTriggers);layout->addWidget(installed,2);
        auto *projectRow=new QHBoxLayout;auto *attach=new QPushButton(studio::Localization::text("Добавить выбранную в проект"),dialog);auto *remove=new QPushButton(studio::Localization::text("Убрать из проекта"),dialog);projectRow->addWidget(attach);projectRow->addWidget(remove);layout->addLayout(projectRow);
        auto *deps=new QLabel(dialog);deps->setWordWrap(true);layout->addWidget(deps);
        auto describe=[this,deps]{QStringList locked;for(auto it=doc.libraries.begin();it!=doc.libraries.end();++it)locked.append(it.key()+(it.value().isEmpty()?QStringLiteral(" (версия не закреплена)"):"@"+it.value()));deps->setText(studio::Localization::text("Библиотеки проекта: ")+(locked.isEmpty()?studio::Localization::text("не заданы"):locked.join(", ")));};describe();
        auto *result=new QPlainTextEdit(dialog);result->setReadOnly(true);layout->addWidget(result,1);
        QObject::connect(installed,&QTableWidget::itemSelectionChanged,dialog,[installed,name,version]{const int r=installed->currentRow();if(r>=0&&installed->item(r,0)&&installed->item(r,1)){name->setText(installed->item(r,0)->text());version->setText(installed->item(r,1)->text());}});
        QObject::connect(attach,&QPushButton::clicked,dialog,[this,installed,describe]{const int r=installed->currentRow();if(r<0||!installed->item(r,0)||!installed->item(r,1))return;const auto n=installed->item(r,0)->text(),v=installed->item(r,1)->text();if(n.isEmpty()||v.isEmpty())return;doc.libraries[n]=v;haltSimulation();notify();describe();});
        QObject::connect(remove,&QPushButton::clicked,dialog,[this,name,describe]{doc.libraries.remove(name->text().trimmed());haltSimulation();notify();describe();});
        QObject::connect(tool,&ArduinoToolchain::completed,dialog,[result,installed](const QString &op,bool success,const QJsonObject &r){
            if(op=="libraries"&&success){installed->setRowCount(0);for(const auto &entry:r.value("installed_libraries").toArray()){const auto lib=entry.toObject().value("library").toObject();const auto n=lib.value("name").toString(),v=lib.value("version").toString();if(n.isEmpty()||v.isEmpty())continue;const int row=installed->rowCount();installed->insertRow(row);installed->setItem(row,0,new QTableWidgetItem(n));installed->setItem(row,1,new QTableWidgetItem(v));}}
            if(op=="search-libraries"){
                result->clear();
                if(success){const auto libraries=r.value("libraries").toArray();for(const auto &entry:libraries){const auto library=entry.toObject();const auto name=library.value("name").toString();const auto version=library.value("latest").toObject().value("version").toString();if(!name.isEmpty())result->appendPlainText(name+(version.isEmpty()?QString():QStringLiteral(" — ")+version));}if(libraries.isEmpty())result->appendPlainText(QStringLiteral("Библиотеки не найдены. Попробуй другое название."));}
                else result->appendPlainText(r.value("error").toString(QStringLiteral("Не удалось найти библиотеку.")));
            }
            if(op=="install-library"||op=="install-library-zip")result->appendPlainText(success?QStringLiteral("Библиотека установлена. Выбери её в списке и добавь к проекту."):r.value("error").toString(QStringLiteral("Не удалось установить библиотеку.")));
        });
        QObject::connect(find,&QPushButton::clicked,dialog,[this,name]{tool->searchLibraries(name->text().trimmed());});
        QObject::connect(list,&QPushButton::clicked,dialog,[this]{tool->listLibraries();});
        QObject::connect(zip,&QPushButton::clicked,dialog,[this,dialog]{const auto p=QFileDialog::getOpenFileName(dialog,studio::Localization::text("Библиотека Arduino"),QString(),QStringLiteral("ZIP (*.zip)"));if(!p.isEmpty())tool->installLibraryZip(p);});
        QObject::connect(install,&QPushButton::clicked,dialog,[this,name,version]{const auto n=name->text().trimmed(),v=version->text().trimmed();if(!n.isEmpty())tool->installLibrary(n,v);});
        QObject::connect(tool,&ArduinoToolchain::completed,dialog,[this,dialog](const QString &op,bool ok,const QJsonObject &){if(ok&&(op=="install-library"||op=="install-library-zip"))QTimer::singleShot(0,dialog,[this]{if(!tool->busy())tool->listLibraries();});});
        QObject::connect(tool,&ArduinoToolchain::sdkReady,dialog,[this,result](bool success){if(success)tool->listLibraries();else result->appendPlainText(tool->errorString());});
        dialog->show();if(tool->initializing())result->appendPlainText(QStringLiteral("Подготовка Arduino и библиотек…"));else if(tool->available()&&!tool->busy())tool->listLibraries();else if(!tool->available())result->appendPlainText(tool->errorString());
    }
    bool confirmDiscard() {
        if(!changed)return true;const auto answer=QMessageBox::question(q,Localization::text("Проект Arduino"),Localization::text("Сохранить изменения схемы и программы?"),QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel);
        if(answer==QMessageBox::Cancel)return false;if(answer==QMessageBox::Discard)return true;return saveDialog();
    }
    bool saveDialog(bool saveAs = false) {
        QString target = saveAs ? QString() : path;
        if (target.isEmpty()) {
            const auto suggestion = path.isEmpty() ? UserPaths::programSuggestion(Localization::text("Проект Arduino") + ".rmcircuit") : path;
            const auto title = Localization::text(saveAs ? "Сохранить проект Arduino как…" : "Сохранить проект Arduino");
            QFileDialog dialog(q, title, suggestion);
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setFileMode(QFileDialog::AnyFile);
            dialog.setNameFilter(Localization::text("Проект Arduino (*.rmcircuit)"));
            dialog.setDefaultSuffix(QStringLiteral("rmcircuit"));
            if (dialog.exec() != QDialog::Accepted) return false;
            target = dialog.selectedFiles().value(0);
        }
        if (target.isEmpty()) return false;
        QString reason;
        if (q->saveProject(target, &reason)) return true;
        error(reason);
        return false;
    }
    void buildUi() {
        auto *layout=new QVBoxLayout(q);layout->setContentsMargins(6,4,6,4);layout->setSpacing(4);
        auto *toolbar=new QToolBar(q);toolbar->setObjectName("circuitToolbar");toolbar->setMovable(false);layout->addWidget(toolbar);
        auto action=[toolbar,this](const QString &text,const QString &tip,std::function<void()> call){auto *a=toolbar->addAction(Localization::text(text));a->setToolTip(Localization::text(tip));
            const QMap<QString,QString> names{{QStringLiteral("← Начало"),"circuitHome"},{QStringLiteral("Тема"),"circuitTheme"},{QStringLiteral("Новая"),"circuitNew"},{QStringLiteral("↶"),"circuitUndo"},{QStringLiteral("↷"),"circuitRedo"},{QStringLiteral("Повернуть"),"circuitRotate"},{QStringLiteral("Дублировать"),"circuitCopy"},{QStringLiteral("Удалить"),"circuitDelete"}};
            if(names.contains(text))a->setObjectName(names.value(text));QObject::connect(a,&QAction::triggered,q,std::move(call));return a;};
        action(QStringLiteral("← Начало"),QStringLiteral("Вернуться на начальный экран"),[this]{cancelWire(false);emit q->closeRequested();});
        action(QStringLiteral("Тема"),QStringLiteral("Переключить светлую и тёмную темы"),[this]{emit q->themeToggleRequested();});
        action(QStringLiteral("Новая"), QStringLiteral("Создать проект"), [this] {
            if (confirmDiscard()) q->newProject();
        });
        auto *open = action(QStringLiteral("Открыть"), QStringLiteral("Открыть проект Arduino"), [this] {
            const auto filter = Localization::text("Проекты Arduino (*.rmcircuit *.json)") +
                                QStringLiteral(";;") + Localization::text("Все файлы (*)");
            const auto selected = QFileDialog::getOpenFileName(q, Localization::text("Открыть проект Arduino"),
                                                               UserPaths::programDirectory(), filter);
            if (selected.isEmpty() || !confirmDiscard()) return;
            QString reason;
            if (!q->loadProject(selected, &reason)) error(reason);
        });
        open->setObjectName("circuitOpen");
        auto *save=action(QStringLiteral("Сохранить"),QStringLiteral("Схема и код в одном файле (Ctrl+S)"),[this]{saveDialog();});save->setObjectName("circuitSave");
        auto *saveAs=action(QStringLiteral("Сохранить как…"),QStringLiteral("Сохранить копию схемы и кода (Ctrl+Shift+S)"),[this]{saveDialog(true);});saveAs->setObjectName("circuitSaveAs");
        toolbar->addSeparator();
        action(QStringLiteral("↶"),QStringLiteral("Отменить"),[this]{if(workspaceTabs->currentIndex()==0){if(auto *e=qobject_cast<CodeEditor*>(sources->currentWidget()))e->undo();}else undo->undo();});
        action(QStringLiteral("↷"),QStringLiteral("Повторить"),[this]{if(workspaceTabs->currentIndex()==0){if(auto *e=qobject_cast<CodeEditor*>(sources->currentWidget()))e->redo();}else undo->redo();});
        graphActions.append(action(QStringLiteral("Повернуть"),QStringLiteral("Повернуть выделенные компоненты на 90° (R)"),[this]{rotateSelection();}));
        graphActions.append(action(QStringLiteral("Дублировать"),QStringLiteral("Дублировать выделенные компоненты и их провода (Ctrl+D)"),[this]{duplicateSelection();}));
        graphActions.append(action(QStringLiteral("Удалить"),QStringLiteral("Удалить выделенное (Del)"),[this]{removeSelection();}));
        auto *fit=action(QStringLiteral("Вписать"),QStringLiteral("Показать всю схему"),[this]{if(!doc.components.isEmpty())view->fitContent(scene->itemsBoundingRect().adjusted(-40,-40,40,40));});fit->setObjectName("circuitFit");graphActions.append(fit);
        auto *connectionBar=new QToolBar(q);connectionBar->setObjectName("arduinoConnectionToolbar");connectionBar->setMovable(false);layout->addWidget(connectionBar);
        auto *boardLabel=new QLabel(studio::Localization::text("Плата: "),q);boardLabel->setObjectName("arduinoBoardLabel");connectionBar->addWidget(boardLabel);
        boards=new QComboBox(q);boards->setObjectName("arduinoBoard");boards->setAccessibleName(studio::Localization::text("Модель платы Arduino"));boards->addItem("Uno R3","uno");boards->addItem("Nano (ATmega328P)","nano");boards->addItem(studio::Localization::text("Nano (старый загрузчик)"),"nano-old");boards->addItem("Mega 2560","mega");boards->setMinimumWidth(155);connectionBar->addWidget(boards);
        connectionBar->addSeparator();auto *portLabel=new QLabel(studio::Localization::text("Порт: "),q);portLabel->setObjectName("arduinoPortLabel");connectionBar->addWidget(portLabel);
        ports=new QComboBox(q);ports->setObjectName("arduinoPort");ports->setAccessibleName(studio::Localization::text("COM-порт подключённой платы"));ports->setEditable(true);ports->setMinimumWidth(110);ports->setPlaceholderText(studio::Localization::text("Выбери COM-порт"));connectionBar->addWidget(ports);
        auto *connectBoard=connectionBar->addAction(studio::Localization::text("Подключить плату"));connectBoard->setObjectName("arduinoConnect");connectBoard->setToolTip(studio::Localization::text("Найти подключённые платы и выбрать порт для загрузки"));QObject::connect(connectBoard,&QAction::triggered,q,[this]{if(tool->busy()){error(QStringLiteral("Дождись завершения текущего действия или нажми «Остановить модель»."));return;}toolOutputBuffer.clear();state->setText(studio::Localization::text("Ищем подключённые платы…"));tool->discoverBoards();});
        monitorAction=connectionBar->addAction(studio::Localization::text("Открыть сообщения платы"));monitorAction->setObjectName("arduinoOpenMessages");QObject::connect(monitorAction,&QAction::triggered,q,[this]{showOutput(monitor->parentWidget());if(running&&!boardParts().isEmpty()){state->setText(studio::Localization::text("Сообщения виртуальной платы"));return;}if(ports->currentText().trimmed().isEmpty()){error(QStringLiteral("Выбери COM-порт подключённой платы."));return;}if(monitorActive){state->setText(studio::Localization::text("Сообщения подключённой платы"));return;}toolOutputBuffer.clear();monitorActive=tool->startMonitor(ports->currentText().trimmed(),baud->currentData().toInt());});
        auto *libs=connectionBar->addAction(studio::Localization::text("Добавить библиотеку"));libs->setObjectName("arduinoAddLibrary");QObject::connect(libs,&QAction::triggered,q,[this]{libraryDialog();});
        auto *buildBar=new QToolBar(q);buildBar->setObjectName("arduinoBuildToolbar");buildBar->setMovable(false);layout->addWidget(buildBar);
        compileAction=buildBar->addAction(studio::Localization::text("Проверить код"));compileAction->setObjectName("arduinoCompile");QObject::connect(compileAction,&QAction::triggered,q,[this]{toolOutputBuffer.clear();compile();updateRunControls();});
        simulateAction=new QAction(studio::Localization::text("Загрузить на виртуальную модель"),q);simulateAction->setObjectName("circuitSimulate");QObject::connect(simulateAction,&QAction::triggered,q,[this]{toolOutputBuffer.clear();startSimulation();updateRunControls();});
        uploadAction=new QAction(studio::Localization::text("Загрузить на плату"),q);uploadAction->setObjectName("arduinoUpload");QObject::connect(uploadAction,&QAction::triggered,q,[this]{if(ports->currentText().trimmed().isEmpty()){error(QStringLiteral("Выбери COM-порт подключённой платы."));return;}toolOutputBuffer.clear();compile(false,true);updateRunControls();});
        stopAction=new QAction(studio::Localization::text("Остановить модель"),q);stopAction->setObjectName("circuitStop");stopAction->setToolTip(studio::Localization::text("Остановить модель или отменить текущее действие с платой"));QObject::connect(stopAction,&QAction::triggered,q,[this]{queuedSim=queuedUpload=false;haltSimulation();tool->stop();state->setText(studio::Localization::text("Действие остановлено"));updateRunControls();});
        workspaceTabs=new QTabWidget(q);workspaceTabs->setObjectName("arduinoSectionTabs");workspaceTabs->setDocumentMode(true);layout->addWidget(workspaceTabs,1);
        auto *program=new QWidget(workspaceTabs);codePage=program;program->setObjectName("arduinoCodePage");program->installEventFilter(q);auto *codeLayout=new QVBoxLayout(program);codeLayout->setContentsMargins(0,4,0,84);
        auto *codeHead = new QHBoxLayout;
        codeHead->addWidget(new QLabel(QStringLiteral("Arduino C/C++"), program));
        auto *addFile = new QPushButton(studio::Localization::text("+ Файл"), program);
        addFile->setObjectName("arduinoAddSource");
        auto *minimap = new QPushButton(studio::Localization::text("Миникарта"), program);
        minimap->setObjectName("arduinoCodeMinimap");
        minimap->setCheckable(true);
        const auto codeButton = [&](const QString &text, const QString &hint, const char *name,
                                    const std::function<void()> &callback) {
            auto *button = new QPushButton(text, program);
            button->setObjectName(name);
            button->setToolTip(hint);
            button->setAccessibleName(hint);
            codeHead->addWidget(button);
            QObject::connect(button, &QPushButton::clicked, q, callback);
        };
        codeButton(QStringLiteral("В 2D"), QStringLiteral("Открыть 2D-модель робота"),
                   "arduinoCodeTo2D", [this] { emit q->robotModelRequested(false); });
        codeButton(QStringLiteral("В 3D"), QStringLiteral("Открыть 3D-модель робота"),
                   "arduinoCodeTo3D", [this] { emit q->robotModelRequested(true); });
        codeButton(QStringLiteral("Экспорт .ino…"), QStringLiteral("Экспортировать скетч Arduino"),
                   "arduinoExportSketch", [this] {
            const auto documents = UserPaths::programDirectory();
            QDir().mkpath(documents);
            const auto folder = QFileDialog::getExistingDirectory(q, studio::Localization::text("Куда сохранить папку скетча"), documents);
            if (folder.isEmpty()) return;
            QString reason;
            const auto sketch = exportSketch(doc, folder, &reason);
            if (sketch.isEmpty()) error(reason);
            else { state->setText(studio::Localization::text("Сохранён скетч: ") + QFileInfo(sketch).fileName()); state->setToolTip(sketch); }
        });
        codeHead->addStretch();
        codeHead->addWidget(minimap);
        codeHead->addWidget(addFile);
        codeLayout->addLayout(codeHead);
        sources=new QTabWidget(program);sources->setObjectName("arduinoSources");sources->setTabsClosable(true);codeLayout->addWidget(sources,1);workspaceTabs->addTab(program,studio::Localization::text("Код"));
        QObject::connect(minimap, &QPushButton::toggled, q, [this](bool visible) {
            if (auto *editor = qobject_cast<CodeEditor *>(sources->currentWidget()))
                editor->setMinimapVisible(visible);
        });
        QObject::connect(sources, &QTabWidget::currentChanged, minimap, [this, minimap] {
            const auto *editor = qobject_cast<CodeEditor *>(sources->currentWidget());
            const QSignalBlocker blocker(minimap);
            minimap->setEnabled(editor != nullptr);
            minimap->setChecked(editor && editor->minimapVisible());
        });
        schemePage=new QWidget(workspaceTabs);schemePage->setObjectName("circuitAssemblyPage");auto *schemeLayout=new QVBoxLayout(schemePage);schemeLayout->setContentsMargins(0,0,0,0);
        auto *splitter=new QSplitter(Qt::Horizontal,schemePage);splitter->setObjectName("circuitSplitter");schemeLayout->addWidget(splitter,1);
        auto *left=new QWidget(splitter);auto *leftLayout=new QVBoxLayout(left);leftLayout->setContentsMargins(0,4,4,0);leftLayout->setSpacing(5);
        auto *heading=new QHBoxLayout;
        heading->addWidget(new QLabel(studio::Localization::text("Компоненты"),left),1);
        auto *density=new QToolButton(left);
        density->setObjectName("componentColumns");
        density->setToolTip(Localization::text("Компонентов в ряду"));
        density->setAccessibleName(density->toolTip());
        density->setPopupMode(QToolButton::InstantPopup);
        auto *columnMenu=new QMenu(density);
        density->setMenu(columnMenu);
        heading->addWidget(density);
        leftLayout->addLayout(heading);
        search=new QLineEdit(left);search->setObjectName("componentSearch");search->setPlaceholderText(studio::Localization::text("Найти компонент…"));leftLayout->addWidget(search);
        category=new QComboBox(left);category->setObjectName("componentCategory");category->addItem(studio::Localization::text("Все компоненты"),QString());QSet<QString> categories;
        for (const auto &definition : ComponentCatalog::all()) {
            if (!definition.implemented || !definition.catalogVisible || categories.contains(definition.category)) continue;
            categories.insert(definition.category);
            category->addItem(Localization::text(definition.category), definition.category);
        }
        const int boardsIndex=category->findData(QStringLiteral("Платы"));
        if(boardsIndex>1){const QString label=category->itemText(boardsIndex);const QVariant data=category->itemData(boardsIndex);category->removeItem(boardsIndex);category->insertItem(1,label,data);}
        leftLayout->addWidget(category);
        catalog=new ComponentCards(left);catalog->setObjectName("componentCards");catalog->setViewMode(QListView::IconMode);catalog->setIconSize(QSize(104,76));catalog->setGridSize(QSize(120,120));catalog->setResizeMode(QListView::Adjust);catalog->setMovement(QListView::Static);catalog->setDragEnabled(true);catalog->setDragDropMode(QAbstractItemView::DragOnly);catalog->setDefaultDropAction(Qt::CopyAction);catalog->setWordWrap(true);catalog->setSpacing(2);catalog->setMinimumWidth(264);catalog->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);leftLayout->addWidget(catalog,1);
        const auto chooseColumns=[this,density,columnMenu](int n){
            static_cast<ComponentCards*>(catalog)->setColumns(n);
            density->setText(QStringLiteral("▦ %1").arg(n));
            for(auto *action:columnMenu->actions())action->setChecked(action->data().toInt()==n);
        };
        for(int count=2;count<=5;++count){
            auto *action=columnMenu->addAction(QString::number(count));
            action->setData(count);
            action->setCheckable(true);
            QObject::connect(action,&QAction::triggered,q,[chooseColumns,count]{
                QSettings().setValue("arduino/componentColumns",count);
                chooseColumns(count);
            });
        }
        chooseColumns(qBound(2,QSettings().value("arduino/componentColumns",2).toInt(),5));
        static_cast<ComponentCards*>(catalog)->dragFinished=[this]{clearDragPreview();};
        catalog->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(catalog,&QListWidget::customContextMenuRequested,q,[this](QPoint point){if(auto *item=catalog->itemAt(point)){
            const auto type=item->data(Qt::UserRole).toString();QMenu menu(q);auto *info=menu.addAction(studio::Localization::text("Информация о компоненте…"));info->setObjectName("catalogComponentInfo");
            if(menu.exec(catalog->viewport()->mapToGlobal(point))==info)emit q->componentHelpRequested(type);
        }});
        auto *catalogHelp=new QPushButton(studio::Localization::text("Справка о компоненте"),left);
        catalogHelp->setObjectName("circuitCatalogHelp");
        catalogHelp->setEnabled(false);
        QObject::connect(catalog,&QListWidget::currentItemChanged,catalogHelp,[catalogHelp](QListWidgetItem *current){catalogHelp->setEnabled(current!=nullptr);});
        QObject::connect(catalogHelp,&QPushButton::clicked,q,[this]{if(auto *item=catalog->currentItem())emit q->componentHelpRequested(item->data(Qt::UserRole).toString());});
        leftLayout->addWidget(catalogHelp);
        auto *hint=new QLabel(studio::Localization::text("Перетащи компонент на поле.\nПровод: контакт → повороты → контакт."),left);hint->setWordWrap(true);leftLayout->addWidget(hint);splitter->addWidget(left);
        scene=new QGraphicsScene(q);view=new DiagramView(scene,splitter);view->installEventFilter(q);view->viewport()->installEventFilter(q);splitter->addWidget(view);splitter->setStretchFactor(1,1);splitter->setSizes({276,1050});workspaceTabs->addTab(schemePage,studio::Localization::text("Сборка схемы"));
        auto *schematicTools = new QWidget(splitter);
        auto *schematicLayout = new QVBoxLayout(schematicTools);
        schematicLayout->setContentsMargins(4, 4, 1, 0);
        auto *schematic = new QPushButton(studio::Localization::text("Принципиальная схема"), schematicTools);
        schematic->setObjectName("openCircuitSchematic");
        schematicLayout->addWidget(schematic);
        schematicLayout->addStretch();
        splitter->addWidget(schematicTools);
        splitter->setSizes({276, 850, 175});
        QObject::connect(schematic, &QPushButton::clicked, q, &CircuitWorkspace::schematicRequested);
        properties=new QFrame(view->viewport());properties->setObjectName("componentPopover");properties->setMinimumWidth(180);properties->setMaximumWidth(340);properties->setAutoFillBackground(true);
        auto *popoverLayout=new QVBoxLayout(properties);popoverLayout->setContentsMargins(1,1,1,1);auto *propertyScroll=new QScrollArea(properties);propertyScroll->setObjectName("componentPopoverScroll");propertyScroll->setFrameShape(QFrame::NoFrame);propertyScroll->setWidgetResizable(true);propertyScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);auto *propertyBody=new QWidget(propertyScroll);form=new QFormLayout(propertyBody);form->setContentsMargins(10,8,10,9);form->setSpacing(6);form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);form->setRowWrapPolicy(QFormLayout::WrapLongRows);propertyScroll->setWidget(propertyBody);popoverLayout->addWidget(propertyScroll);properties->hide();
        mountAction=toolbar->addAction(studio::Localization::text("Контактная вставка"));mountAction->setObjectName("physicalBreadboardContacts");mountAction->setCheckable(true);mountAction->setChecked(doc.physicalContactsEnabled);
        mountAction->setToolTip(studio::Localization::text("Выводы соединяются с гнёздами макетки; совместимые штекеры соединяются при вставке в разъём"));graphActions.append(mountAction);
        QObject::connect(mountAction,&QAction::toggled,q,[this](bool on){cancelWire(false);haltSimulation();doc.physicalContactsEnabled=on;indicateContacts();notify();emit q->circuitChanged();});
        view->componentDropped=[this](const QString &type,QPointF point){const auto *definition=ComponentCatalog::find(type);if(!definition||!definition->implemented||!definition->catalogVisible)return false;cancelWire(false);const auto bounds=ComponentAppearance::bounds(type);const auto id=q->addComponent(type,snapped(point-(bounds.isEmpty()?QPointF():bounds.center())));if(id.isEmpty())return false;view->setFocus();state->setText(studio::Localization::text("Компонент добавлен: ")+definition->name);return true;};
        view->componentDragged=[this](const QString &type,QPointF point){updateDragPreview(type,point);};
        view->componentDragLeft=[this]{clearDragPreview();};
        view->contextRequested=[this](QPointF point,const QPoint &screen){return contextMenu(point,screen);};
        view->pinTooltip=[this](QPointF point,QString *text){if(const auto *pin=pinAt(point)){*text=pin->label().isEmpty()?QString():latest.success?pin->label()+"\n"+voltageText(latest.voltages.value(pin->ref().key())):pin->toolTip();return true;}return false;};
        view->scenePress=[this](QPointF p,Qt::MouseButton b){return canvasPress(p,b);};view->cursorMoved=[this](QPointF p,Qt::KeyboardModifiers modifiers){return canvasMove(p,modifiers);};view->sceneRelease=[this](QPointF p,Qt::MouseButton b){return canvasRelease(p,b);};view->viewChanged=[this]{positionProperties();};
        view->sceneDoubleClick = [this](const QPointF &position) { return canvasDoubleClick(position); };
        QObject::connect(view->horizontalScrollBar(),&QScrollBar::valueChanged,q,[this]{positionProperties();});QObject::connect(view->verticalScrollBar(),&QScrollBar::valueChanged,q,[this]{positionProperties();});
        QObject::connect(workspaceTabs,&QTabWidget::currentChanged,q,[this](int index){clearDragPreview();cancelWire(false);for(auto *a:graphActions){a->setVisible(index==1);a->setEnabled(index==1);}if(index==0)properties->hide();else QTimer::singleShot(0,q,[this]{updateProperties();});positionRunControls();emit q->codePageChanged(index==0);});
        for(auto *a:graphActions){a->setVisible(false);a->setEnabled(false);}
        bottom=new QTabWidget(q);bottom->setObjectName("circuitOutput");bottom->setMaximumHeight(205);log=new QPlainTextEdit(bottom);log->setReadOnly(true);log->setObjectName("arduinoLog");log->setMaximumBlockCount(4000);bottom->addTab(log,studio::Localization::text("Сборка и сообщения"));
        auto *clearLog=new QToolButton(bottom);
        clearLog->setObjectName("clearArduinoLog");
        clearLog->setText(Localization::text("Очистить"));
        clearLog->setToolTip(Localization::text("Очистить журнал сборки"));
        bottom->setCornerWidget(clearLog,Qt::TopRightCorner);
        QObject::connect(clearLog,&QToolButton::clicked,log,&QPlainTextEdit::clear);
        QObject::connect(bottom,&QTabWidget::currentChanged,q,[this,clearLog]{
            clearLog->setVisible(bottom->currentWidget()==log);
        });
        readings=new QTableWidget(0,2,bottom);readings->setObjectName("circuitReadings");readings->setHorizontalHeaderLabels({studio::Localization::text("Компонент или контакт"),studio::Localization::text("Показание")});readings->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);readings->setEditTriggers(QAbstractItemView::NoEditTriggers);bottom->addTab(readings,studio::Localization::text("Показания схемы"));
        QObject::connect(bottom,&QTabWidget::currentChanged,q,[this]{if(bottom->isVisible()&&bottom->currentWidget()==readings)updateReadings();});
        scope=new CircuitScope(bottom);bottom->addTab(scope,studio::Localization::text("Осциллограф"));
        QObject::connect(q,&CircuitWorkspace::circuitChanged,q,[this]{updateScopeChannels();});
        QObject::connect(q,&CircuitWorkspace::circuitDocumentReplaced,q,[this]{
            ledEmission.clear();simulationTime=0;
            scope->clear();modelTime->setText(circuitModelTime(0));
        });
        auto *monitorPanel=new QWidget(bottom);auto *monitorLayout=new QVBoxLayout(monitorPanel);monitorLayout->setContentsMargins(2,2,2,2);monitor=new QPlainTextEdit(monitorPanel);monitor->setReadOnly(true);monitor->setObjectName("arduinoMonitor");monitor->setMaximumBlockCount(4000);monitorLayout->addWidget(monitor);auto *sendRow=new QHBoxLayout;sendLine=new QLineEdit(monitorPanel);sendLine->setPlaceholderText(studio::Localization::text("Сообщение для платы"));baud=new QComboBox(monitorPanel);baud->setAccessibleName(studio::Localization::text("Скорость обмена с платой"));baud->setToolTip(studio::Localization::text("Скорость должна совпадать со значением Serial.begin в программе."));for(int value:{9600,19200,38400,57600,115200})baud->addItem(QString::number(value),value);baud->setCurrentIndex(4);auto *send=new QPushButton(studio::Localization::text("Отправить"),monitorPanel);sendRow->addWidget(sendLine,1);sendRow->addWidget(new QLabel(studio::Localization::text("Скорость:"),monitorPanel));sendRow->addWidget(baud);sendRow->addWidget(send);monitorLayout->addLayout(sendRow);bottom->addTab(monitorPanel,studio::Localization::text("Сообщения платы"));layout->addWidget(bottom);
        toggleOutputAction=new QAction(studio::Localization::text("Сообщения и показания"),q);toggleOutputAction->setObjectName("circuitToggleOutput");toggleOutputAction->setCheckable(true);
        QObject::connect(toggleOutputAction,&QAction::toggled,q,[this](bool visible){bottom->setVisible(visible);if(visible&&bottom->currentWidget()==readings)updateReadings();positionRunControls();});
        const QList<QPair<QString,QWidget*>> outputPages{{"circuitOutputLog",log},{"circuitOutputReadings",readings},{"circuitOutputScope",scope},{"circuitOutputSerial",monitorPanel}};
        for(int i=0;i<outputPages.size();++i){auto *tabAction=new QAction(bottom->tabText(i),q);tabAction->setObjectName(outputPages[i].first);auto *page=outputPages[i].second;QObject::connect(tabAction,&QAction::triggered,q,[this,page]{showOutput(page);});}
        bottom->hide();
        auto *statusRow=new QHBoxLayout;projectLabel=new QLabel(q);state=new QLabel(studio::Localization::text("Arduino — схемы"),q);state->setObjectName("circuitStatus");statusRow->addWidget(projectLabel);statusRow->addStretch();statusRow->addWidget(state);
        modelTime=new QLabel(circuitModelTime(0),q);modelTime->setObjectName("circuitSimulationTime");
        modelTime->setFixedWidth(modelTime->fontMetrics().horizontalAdvance(circuitModelTime(88888.888))+12);
        statusRow->addWidget(modelTime);
        auto *outputButton=new QToolButton(q);outputButton->setObjectName("circuitOutputToggleButton");outputButton->setDefaultAction(toggleOutputAction);outputButton->setToolButtonStyle(Qt::ToolButtonTextOnly);statusRow->addWidget(outputButton);layout->addLayout(statusRow);
        runControls=new QFrame(codePage);runControls->setObjectName("arduinoRunControls");auto *runLayout=new QHBoxLayout(runControls);runLayout->setContentsMargins(6,6,6,6);runLayout->setSpacing(6);
        auto controlButton=[this,runLayout](QAction *action,const QString &name){auto *button=new QToolButton(runControls);button->setObjectName(name);button->setDefaultAction(action);button->setToolButtonStyle(Qt::ToolButtonIconOnly);button->setIconSize(QSize(28,28));button->setFixedSize(48,48);button->setAccessibleName(action->text());button->setToolTip(action->toolTip().isEmpty()?action->text():action->toolTip());runLayout->addWidget(button);};
        controlButton(simulateAction,"arduinoRunButton");controlButton(stopAction,"arduinoStopButton");controlButton(uploadAction,"arduinoUploadButton");runControls->installEventFilter(q);positionRunControls();updateRunControls();
        QObject::connect(search,&QLineEdit::textChanged,q,[this](const QString &s){fillCatalog(s);});
        QObject::connect(category,QOverload<int>::of(&QComboBox::currentIndexChanged),q,[this]{fillCatalog(search->text());});
        QObject::connect(catalog,&QListWidget::itemDoubleClicked,q,[this](QListWidgetItem *item){const auto id=item->data(Qt::UserRole).toString();if(!id.isEmpty())q->addComponent(id,snapped(view->mapToScene(view->viewport()->rect().center())));});
        auto *addSourceAction=new QAction(studio::Localization::text("Добавить исходный файл…"),q);addSourceAction->setObjectName("arduinoAddSourceAction");QObject::connect(addSourceAction,&QAction::triggered,addFile,&QPushButton::click);
        effectTimer.setTimerType(Qt::CoarseTimer);
        QObject::connect(&effectTimer,&QTimer::timeout,q,[this]{if(!q->isVisible())return;bool any=false;const double time=effectClock.isValid()?effectClock.elapsed()/1000.0:0.;
            for(auto *part:parts)if(part->runtimeValues.value("_failed").toBool()){any=true;part->runtimeValues.insert("_failureAnimationTime",time);part->update();}
            if(!any)effectTimer.stop();
        });
        view->emptyDoubleClick=[this](QPointF p){if(auto *item=catalog->currentItem()){const auto id=item->data(Qt::UserRole).toString();if(!id.isEmpty())q->addComponent(id,snapped(p));}};
        QObject::connect(scene,&QGraphicsScene::selectionChanged,q,[this]{if(!rebuilding)updateProperties();});
        QObject::connect(addFile,&QPushButton::clicked,q,[this]{addSourceDialog();});QObject::connect(sources,&QTabWidget::tabCloseRequested,q,[this](int i){removeSource(i);});
        QObject::connect(boards,QOverload<int>::of(&QComboBox::currentIndexChanged),q,[this](int){const auto board=boards->currentData().toString();if(doc.boardId==board)return;haltSimulation();queuedSim=queuedUpload=false;doc.boardId=board;notify();updateRunControls();});
        QObject::connect(send,&QPushButton::clicked,q,[this]{const auto bytes=sendLine->text().toUtf8()+"\n";if(running&&!boardParts().isEmpty()){avr->writeSerial(bytes);sendLine->clear();}else if(tool->writeMonitor(bytes))sendLine->clear();});QObject::connect(sendLine,&QLineEdit::returnPressed,send,&QPushButton::click);
        QObject::connect(tool,&ArduinoToolchain::output,q,[this](const QString &s){receiveToolOutput(s);});
        QObject::connect(tool,&ArduinoToolchain::sdkReady,q,[this](bool success){state->setText(success?studio::Localization::text("Arduino и библиотеки готовы"):tool->errorString());updateRunControls();});
        if(tool->initializing())state->setText(studio::Localization::text("Подготовка Arduino и библиотек…"));
        QObject::connect(tool,&ArduinoToolchain::monitorData,q,[this](const QByteArray &data){auto c=monitor->textCursor();c.movePosition(QTextCursor::End);c.insertText(QString::fromUtf8(data));monitor->setTextCursor(c);monitor->ensureCursorVisible();});
        QObject::connect(tool,&ArduinoToolchain::completed,q,[this](const QString &op,bool success,const QJsonObject &result){
            QTimer::singleShot(0,q,[this]{updateRunControls();});
            const auto output=toolOutputBuffer;toolOutputBuffer.clear();
            if(op=="monitor"){
                monitorActive=false;
                if(afterMonitorStop){auto resume=std::move(afterMonitorStop);afterMonitorStop={};QTimer::singleShot(0,q,std::move(resume));return;}
                if(result.value("cancelled").toBool()){state->setText(studio::Localization::text("Сообщения платы закрыты"));return;}
            }
            if(success){
                QString message;
                if(op=="compile")message=QStringLiteral("Код проверен — ошибок нет");
                else if(op=="upload")message=QStringLiteral("Программа загружена на плату через ")+ports->currentText().trimmed();
                else if(op=="monitor")message=QStringLiteral("Сообщения платы закрыты");
                else if(op=="install-library"||op=="install-library-zip")message=QStringLiteral("Библиотека установлена");
                if(!message.isEmpty()){state->setText(message);append(message+"\n");}
            }else state->setText(result.value("cancelled").toBool()?studio::Localization::text("Действие остановлено"):studio::Localization::text("Не удалось выполнить действие. Смотри сообщение ниже."));
            if(!success&&!result.value("cancelled").toBool()){
                showOutput(log);
                diagnose(output);
                const auto message=result.value("error").toString();if(!message.isEmpty()){append(message+"\n");diagnose(message);}
                std::function<void(QJsonValue)> diagnostics=[this,&diagnostics](QJsonValue value){
                    if(value.isString()){const auto text=value.toString();diagnose(text);if(text.contains(": error:")||text.contains("fatal error:")||text.contains("undefined reference"))append(text+"\n");}
                    else if(value.isArray())for(const auto &entry:value.toArray())diagnostics(entry);
                    else if(value.isObject()){const auto object=value.toObject();for(auto it=object.begin();it!=object.end();++it)diagnostics(it.value());}
                };diagnostics(result);
            }
            if(op=="compile") {
                if(!success){queuedSim=queuedUpload=false;return;}
                if(buildGeneration!=operationGeneration||buildFingerprint!=fingerprint()){queuedSim=queuedUpload=false;error(QStringLiteral("Проект изменён или операция отменена. Запусти сборку ещё раз."));return;}
                if(queuedUpload){
                    const auto expected=fingerprint();const auto expectedBoard=doc.boardId;
                    const auto expectedSketch=sketchDir,expectedBuild=buildDir,expectedPort=ports->currentText().trimmed();const auto generation=operationGeneration;
                    QTimer::singleShot(0,q,[this,expected,expectedBoard,expectedSketch,expectedBuild,expectedPort,generation]{
                        if(generation!=operationGeneration)return;
                        queuedUpload=false;
                        if(expected!=fingerprint()||expectedBoard!=doc.boardId||expectedSketch!=sketchDir||expectedBuild!=buildDir||expectedPort!=ports->currentText().trimmed()){
                            error(QStringLiteral("Проект или порт изменён перед загрузкой. Запусти загрузку ещё раз."));updateRunControls();return;
                        }
                        state->setText(studio::Localization::text("Загружаем программу на плату через ")+expectedPort+QStringLiteral("…"));
                        tool->upload(expectedSketch,expectedBoard,expectedPort,expectedBuild);
                        updateRunControls();
                    });
                }
            }
            if(op=="boards"||op=="board-list"||op=="discover") {
                const auto current=ports->currentText();ports->clear();QJsonArray list=result.value("detected_ports").toArray();if(list.isEmpty())list=result.value("ports").toArray();
                for(const auto &value:list){const auto entry=value.toObject();const auto port=entry.value("port").toObject();QString address=port.value("address").toString();if(address.isEmpty())address=entry.value("address").toString();if(!address.isEmpty())ports->addItem(address);}
                if(!current.isEmpty())ports->setCurrentText(current);else if(ports->count())ports->setCurrentIndex(0);
                if(success){
                    const auto selected=ports->currentText().trimmed();
                    if(ports->count()==0){state->setText(studio::Localization::text("Плата не найдена. Подключи её USB-кабелем и попробуй ещё раз."));append(state->text()+"\n");}
                    else if(ports->findText(selected)<0){state->setText(studio::Localization::text("Выбери порт своей платы в списке."));append(state->text()+"\n");}
                    else{state->setText(studio::Localization::text("Выбран порт ")+selected+studio::Localization::text(". Можно загрузить программу."));append(state->text()+"\n");}
                }
            }
        });
        QObject::connect(tool,&ArduinoToolchain::firmwareReady,q,[this](const QString &elf,const QString &){if(!queuedSim)return;queuedSim=false;if(buildGeneration!=operationGeneration||buildFingerprint!=fingerprint()){error(QStringLiteral("Сборка устарела или отменена"));return;}solver.reset();latest={};simulationErrorShown=false;simulationArmed=true;avr->start(elf,doc.boardId,boardFrequency());});
        avr->setI2cHandler([this](const QJsonObject &request){const auto boards=boardParts();return running&&!boards.isEmpty()?solver.transferI2c(doc,boards.first().id,request):QJsonObject{{"ack",false}};});
        avr->setIoHandler([this](const QJsonObject &request){
            const auto boards=boardParts();QJsonObject inputs;if(!running||boards.isEmpty())return QJsonObject{{"inputs",inputs}};
            const auto board=boards.first().id;QMap<QString,double> nextDrives,nextWeak;
            const auto outputs=request.value("outputs").toObject(),pullups=request.value("pullups").toObject();
            for(auto it=outputs.begin();it!=outputs.end();++it)nextDrives[board+':'+it.key()]=it.value().toDouble();
            for(auto it=pullups.begin();it!=pullups.end();++it)nextWeak[board+':'+it.key()]=it.value().toDouble();
            advanceAvrCircuit(request.value("cycles").toDouble()/avr->frequencyHz(),nextDrives,nextWeak);
            if(request.value("replay").toBool())return QJsonObject{};
            const auto currentInputs = avrInputs(boards.first());
            for(auto it=currentInputs.cbegin();it!=currentInputs.cend();++it)inputs.insert(it.key(),it.value());
            return QJsonObject{{"inputs",inputs},{"ioQuantumCycles",double(nextInputCycles())},
                               {"repeatable",latest.repeatableInputs}};
        });
        QObject::connect(avr,&AvrSimulator::ready,q,[this]{if(!simulationArmed){avr->stop();return;}running=true;waitingStep=false;lastPaint.invalidate();applyResult(solver.solve(doc,{},0));if(!running)return;wallClock.start();simulationClock.start(wallClock.nsecsElapsed(),avr->frequencyHz());state->setText(studio::Localization::text("Виртуальная модель работает"));append(state->text()+"\n");timer.start(1);updateRunControls();emit q->simulationRequested(doc);});
        QObject::connect(avr,&AvrSimulator::stepped,q,[this](const QMap<QString,double> &outputs,quint64 cycles){
            waitingStep=false;if(!running)return;
            if(!simulationClock.completeStep(avr->lastStepTotalCycles())){haltSimulation();error(QStringLiteral("Не удалось продолжить выполнение модели. Запусти её ещё раз."));return;}
            const auto boards=boardParts();if(boards.isEmpty())return;
            const auto board=boards.first().id;QMap<QString,double> nextDrives,nextWeak;
            for(auto it=outputs.begin();it!=outputs.end();++it)nextDrives[board+':'+it.key()]=it.value();
            const auto pullups=avr->pullups();
            for(auto it=pullups.begin();it!=pullups.end();++it)nextWeak[board+':'+it.key()]=it.value();
            advanceAvrCircuit(double(cycles)/avr->frequencyHz(),nextDrives,nextWeak);
            if(running)QTimer::singleShot(0,q,[this]{tick();});
        });
        QObject::connect(avr,&AvrSimulator::serialData,q,[this](const QByteArray &data){auto c=monitor->textCursor();c.movePosition(QTextCursor::End);c.insertText(QString::fromUtf8(data));monitor->setTextCursor(c);});
        QObject::connect(avr,&AvrSimulator::failed,q,[this](const QString &s){haltSimulation();error(s);});
        QObject::connect(&timer,&QTimer::timeout,q,[this]{tick();});
        q->window()->installEventFilter(q);
        QObject::connect(qApp,&QGuiApplication::applicationStateChanged,q,[this](Qt::ApplicationState state){if(state!=Qt::ApplicationActive)finishControl();});
    }
};

CircuitWorkspace::CircuitWorkspace(QWidget *parent):QWidget(parent),d(new Impl(this)) {
    setObjectName("arduinoCircuitWorkspace");d->light=Theme::isLight();d->buildUi();
    newProject();
    d->fillCatalog();
    setLightTheme(d->light);
}
CircuitWorkspace::~CircuitWorkspace(){
    // QWidget deletes its children after C++ members. Their teardown may emit
    // text/selection/focus signals, so retire all callbacks while Impl exists.
    for(auto *child:findChildren<QObject*>())QObject::disconnect(child,nullptr,this,nullptr);
    QObject::disconnect(this,nullptr,nullptr,nullptr);
    d->haltSimulation();d->tool->stop();
}
CircuitDocument CircuitWorkspace::document() const{return d->doc;}
void CircuitWorkspace::newProject(const QString &board) {
    CircuitDocument draft;
    const auto defaultBoard = d->configureBoardChoices();
    if (!board.isEmpty()) draft.boardId = board;
    else if (!defaultBoard.isEmpty()) draft.boardId = defaultBoard;
    draft.sources.insert(QStringLiteral("sketch.ino"), QStringLiteral("void setup() {\n}\n\nvoid loop() {\n}\n"));
    setDocument(draft);
    d->view->resetTransform();
    d->view->centerOn(0, 0);
    showCode();
}
bool CircuitWorkspace::setDocument(const CircuitDocument &document,QString *error) {
    CircuitDocument checked;if(!CircuitDocument::fromJson(document.toJson(),&checked,error))return false;
    d->view->cancelPendingFit();
    d->haltSimulation();d->tool->stop();d->queuedSim=d->queuedUpload=false;d->path.clear();d->doc=checked;d->latest={};d->undo->clear();d->rebuildSources();
    d->updateAutomaticWireColors();
    {QSignalBlocker block(d->boards);const int index=d->boards->findData(d->doc.boardId);if(index>=0)d->boards->setCurrentIndex(index);}
    {QSignalBlocker block(d->mountAction);d->mountAction->setChecked(d->doc.physicalContactsEnabled);}
    d->rebuildScene();d->readings->setRowCount(0);d->updateRunControls();d->markSaved();emit circuitDocumentReplaced();emit circuitChanged();return true;
}
bool CircuitWorkspace::saveProject(const QString &path, QString *error) {
    if (!d->doc.save(path, error)) return false;
    d->path = QFileInfo(path).absoluteFilePath();
    d->markSaved();
    emit projectFileAccessed(d->path);
    return true;
}
bool CircuitWorkspace::saveProjectInteractive(bool saveAs){return d->saveDialog(saveAs);}
bool CircuitWorkspace::loadProject(const QString &path, QString *error) {
    CircuitDocument doc;
    if (!CircuitDocument::load(path, &doc, error) || !setDocument(doc, error)) return false;
    d->path = QFileInfo(path).absoluteFilePath();
    d->markSaved();
    if (!doc.components.isEmpty()) d->view->fitContent(d->scene->itemsBoundingRect().adjusted(-40, -40, 40, 40));
    emit projectFileAccessed(d->path);
    return true;
}
QString CircuitWorkspace::projectPath() const{return d->path;}
bool CircuitWorkspace::isModified() const{return d->changed;}
void CircuitWorkspace::setLightTheme(bool light) {
    // Theme changes repaint existing objects; no scene/editor/source reconstruction.
    d->light=light;d->view->light=light;d->view->viewport()->update();d->scope->setLight(light);
    for(auto *p:d->parts){p->light=light;p->update();}for(auto *w:d->wireItems){w->light=light;w->update();}for(auto *e:d->editors)e->setLightTheme(light);
    const auto colors = QApplication::palette();
    const auto surface = colors.color(QPalette::ToolTipBase).name();
    const auto border = colors.color(QPalette::Mid).name();
    d->state->setStyleSheet(QStringLiteral("QLabel {color:%1;}").arg(Theme::muted().name()));
    d->properties->setStyleSheet(QStringLiteral("QWidget#componentPopover {background:%1;border:1px solid %2;border-radius:7px;} QWidget#componentPopover QLabel {border:0;}").arg(surface,border));
    d->simulateAction->setIcon(modelControlIcon(false,light));d->stopAction->setIcon(modelControlIcon(true,light));d->uploadAction->setIcon(boardUploadIcon(light));
    d->runControls->setStyleSheet(QStringLiteral("QWidget#arduinoRunControls {background:%1;border:1px solid %2;border-radius:9px;} QWidget#arduinoRunControls QToolButton {border:1px solid %2;border-radius:7px;background:%3;} QWidget#arduinoRunControls QToolButton:hover {border:2px solid %4;} ").arg(surface,border,colors.color(QPalette::Button).name(),Theme::accent().name()));
    for(int i=0;i<d->catalog->count();++i){auto *item=d->catalog->item(i);const auto id=item->data(Qt::UserRole).toString();if(!ComponentAppearance::has(id))if(const auto *definition=ComponentCatalog::find(id))item->setIcon(d->catalogueIcon(*definition));}
    d->indicateContacts();d->updatePreview();d->positionProperties();d->positionRunControls();d->updateRunControls();
}
bool CircuitWorkspace::isLightTheme() const{return d->light;}
void CircuitWorkspace::setApplicationMenusEnabled(bool enabled){
    d->applicationMenus=enabled;
    for(const auto &name:{"circuitToolbar","arduinoBuildToolbar"})if(auto *bar=findChild<QToolBar*>(name))bar->setVisible(!enabled);
    for(const auto &name:{"arduinoConnect","arduinoOpenMessages","arduinoAddLibrary"})if(auto *action=findChild<QAction*>(name))action->setVisible(!enabled);
}
bool CircuitWorkspace::isCodePage() const{return d->workspaceTabs->currentIndex()==0;}
void CircuitWorkspace::showCode(){d->workspaceTabs->setCurrentIndex(0);}
void CircuitWorkspace::copySelectionToClipboard() { d->copySelectionToClipboard(); }
void CircuitWorkspace::pasteSelectionFromClipboard() { d->pasteSelectionFromClipboard(); }
void CircuitWorkspace::setWaterProgramAccess(bool enabled) {
    if (d->waterProgramAccess == enabled) return;
    d->waterProgramAccess = enabled;
    d->configureBoardChoices();
    d->fillCatalog(d->search->text());
    d->updateRunControls();
}
void CircuitWorkspace::configureConnection() {
    QDialog dialog(this);
    dialog.setWindowTitle(studio::Localization::text("Устройства и порты · Arduino"));
    auto *form = new QFormLayout(&dialog);
    auto *board = new QComboBox(&dialog);
    board->setModel(d->boards->model());
    board->setCurrentIndex(d->boards->currentIndex());
    form->addRow(studio::Localization::text("Плата"), board);

    auto *port = new QComboBox(&dialog);
    port->setEditable(true);
    port->setInsertPolicy(QComboBox::NoInsert);
    port->setModel(d->ports->model());
    port->setEditText(d->ports->currentText());
    port->lineEdit()->setPlaceholderText(studio::Localization::text("COM-порт подключённой платы"));
    port->setMinimumWidth(230);
    form->addRow(studio::Localization::text("Порт"), port);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(studio::Localization::text("Применить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(studio::Localization::text("Отмена"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    d->boards->setCurrentIndex(board->currentIndex());
    d->ports->setCurrentText(port->currentText().trimmed());
}
QJsonArray CircuitWorkspace::commandCatalog() const{return ArduinoReference::commands();}
void CircuitWorkspace::insertCommand(const QString &text){
    auto *editor=qobject_cast<CodeEditor*>(d->sources->currentWidget());if(!editor)return;
    QString snippet=text;snippet.replace(QRegularExpression(QStringLiteral("\\$\\{[0-9]+:([^}]+)\\}")),QStringLiteral("\\1"));
    snippet.replace(QRegularExpression(QStringLiteral("\\$\\{?[0-9]+\\}?")),QString());
    d->workspaceTabs->setCurrentIndex(0);editor->insertPlainText(snippet);editor->setFocus();
}
QString CircuitWorkspace::addComponent(const QString &typeId,const QPointF &position) {
    const auto *def=ComponentCatalog::find(typeId);if(!def||!def->implemented)return {};
    const auto board = Impl::boardForPart(*def);
    if (!board.isEmpty() && !d->boardAvailable(board)) return {};
    const auto old=d->graph();CircuitComponent component;component.id=CircuitDocument::newId();component.typeId=typeId;component.version=def->version;component.position=snapped(position);component.parameters=def->defaults;d->doc.components.append(component);d->doc.components.last().position=CircuitConnectivity::snapPlacement(d->doc,component.id,component.position);d->record(old,QStringLiteral("Добавление компонента"));d->scene->clearSelection();if(auto *item=d->parts.value(component.id))item->setSelected(true);return component.id;
}
bool CircuitWorkspace::connectPins(const PinRef &from,const PinRef &to,const QColor &color) {
    if(from==to)return false;
    auto valid=[this](const PinRef &r){const auto *c=d->doc.component(r.componentId);const auto *def=c?ComponentCatalog::find(c->typeId):nullptr;if(!def)return false;for(const auto &p:def->pins)if(p.id==r.pinId)return true;return false;};
    if(!valid(from)||!valid(to))return false;
    if (d->hasWire(from, to)) return false;
    const auto old = d->graph();
    CircuitWire wire;
    wire.id = CircuitDocument::newId(); wire.from = from; wire.to = to;
    if (color.isValid()) wire.color = color; else wire.automaticColor = true;
    d->doc.wires.append(wire);
    d->record(old, QStringLiteral("Соединение контактов"));
    return true;
}
bool CircuitWorkspace::setSourceFile(const QString &name,const QString &source) {
    if(!CircuitDocument::validSourceName(name))return false;
    d->haltSimulation();d->doc.sources[name]=source;if(auto *e=d->editors.value(name)){if(e->source()!=source)e->setSource(source);}else d->addEditor(name,source);d->notify();return true;
}
QUndoStack *CircuitWorkspace::undoStack() const{return d->undo;}
ArduinoToolchain *CircuitWorkspace::toolchain() const{return d->tool;}
void CircuitWorkspace::applySimulationResult(const CircuitResult &result){d->applyResult(result);}
void CircuitWorkspace::setSimulationRunning(bool running){if(!running)d->haltSimulation();else d->running=true;d->updateRunControls();}
void CircuitWorkspace::appendLog(const QString &text){d->append(text);}
bool CircuitWorkspace::eventFilter(QObject *object,QEvent *event) {
    if(!d||!d->view)return QWidget::eventFilter(object,event);
    const bool canvas=d->view&&(object==d->view||object==d->view->viewport());
    if((canvas&&event->type()==QEvent::UngrabMouse)||(object==window()&&event->type()==QEvent::WindowDeactivate))d->finishControl();
    if (canvas && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        auto *key = static_cast<QKeyEvent *>(event);
        const bool copy = key->matches(QKeySequence::Copy);
        const bool paste = key->matches(QKeySequence::Paste);
        const bool duplicate = key->key() == Qt::Key_D && key->modifiers() == Qt::ControlModifier;
        if (copy || paste || duplicate) {
            key->accept();
            if (event->type() == QEvent::KeyPress) {
                if (copy) copySelectionToClipboard();
                else if (paste) pasteSelectionFromClipboard();
                else d->duplicateSelection();
            }
            return true;
        }
    }
    if(canvas&&event->type()==QEvent::KeyPress){auto *key=static_cast<QKeyEvent*>(event);
        if(key->key()==Qt::Key_Delete||key->key()==Qt::Key_Backspace){d->removeSelection();return true;}
        if(key->key()==Qt::Key_R&&!key->modifiers()){d->rotateSelection();return true;}
        if(key->key()==Qt::Key_Escape){d->clearDragPreview();if(!d->controlledPart.isEmpty())d->finishControl();else if(d->wireDrag.mode!=WireDragMode::None)d->cancelWireDrag();else if(!d->pending.componentId.isEmpty())d->cancelWire();else d->properties->hide();return true;}
        if(key->matches(QKeySequence::Undo)){d->undo->undo();return true;}
        if(key->matches(QKeySequence::Redo)){d->undo->redo();return true;}
    }
    if(event->type()==QEvent::Resize&&(canvas||object==d->codePage||object==d->runControls)){d->positionRunControls();QTimer::singleShot(0,this,[this]{d->positionProperties();d->positionRunControls();});}
    return QWidget::eventFilter(object,event);
}
}}
