#include "../app/Localization.h"
#include "../app/ApplicationPaths.h"
#include "FieldGeometry.h"
#include "Canvas.h"
#include "../app/VexIQ.h"
#include "World.h"
#include "RobotGeometry.h"
#include "ZMSensorArtwork.h"
#include "ZMRobotData.h"
#include "LegoModelData.h"
#include "../device/SensorGeometry.h"
#include "../device/SensorCatalog.h"

#include <QAction>
#include <QApplication>
#include <QColorDialog>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPixmap>
#include <QPixmapCache>
#include <QResizeEvent>
#include <QShowEvent>
#include <QScrollArea>
#include <QPushButton>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio {
namespace {
QRectF fieldBounds(const QJsonObject &scene) {
    return {scene.value("fieldOriginX").toDouble(), scene.value("fieldOriginY").toDouble(),
            scene.value("width").toDouble(2400), scene.value("height").toDouble(1600)};
}

double fieldFitScale(const QSize &viewport, const QRectF &field) {
    constexpr double padding = 10.0;
    return std::min((viewport.width() - 2 * padding) / field.width(),
                    (viewport.height() - 2 * padding) / field.height());
}

int sensorPortCount(const QJsonObject &robot) {
    return ZMRobotData::isZM(robot) ? ZMRobotData::sensorCount(robot)
                                  : robot.value("controller").toString() == "SPIKE" ? 6 : 4;
}
int motorPortCount(const QJsonObject &robot) {
    return ZMRobotData::isZM(robot) ? ZMRobotData::motorCount(robot)
                                  : robot.value("controller").toString() == "SPIKE" ? 6
                                  : robot.value("controller").toString() == "NXT" ? 3 : 4;
}
QPointF mousePosition(const QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position();
#else
    return event->localPos();
#endif
}

QPointF wheelPosition(const QWheelEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
    return event->position();
#else
    return event->posF();
#endif
}

QPointF point(const QJsonObject &object, const char *x = "x", const char *y = "y") {
    return {object.value(QLatin1String(x)).toDouble(), object.value(QLatin1String(y)).toDouble()};
}

QPointF point(const QJsonValue &value) {
    const auto pair = value.toArray();
    return pair.size() >= 2 ? QPointF(pair[0].toDouble(), pair[1].toDouble()) : QPointF();
}

QPointF rotated(QPointF value, double angle) {
    const double a = qDegreesToRadians(angle), c = std::cos(a), s = std::sin(a);
    return {value.x() * c - value.y() * s, value.x() * s + value.y() * c};
}

double length(QPointF p) {
    return std::hypot(p.x(), p.y());
}

QRectF itemRect(const QJsonObject &item) {
    if (item.contains("radius") && !item.contains("width")) {
        const double r = item.value("radius").toDouble(50);
        return QRectF(item.value("x").toDouble() - r, item.value("y").toDouble() - r, r * 2, r * 2);
    }
    return QRectF(item.value("x").toDouble(), item.value("y").toDouble(), item.value("width").toDouble(100),
                  item.value("height").toDouble(100))
        .normalized();
}

QPainterPath pathForItem(const QJsonObject &item) {
    if (FieldGeometry::isCurve(item["type"].toString()))
        return FieldGeometry::curvePath(item);
    QPainterPath path;
    const QString type = item.value("type").toString();
    const auto points = item.value("points").toArray();
    if (!points.isEmpty()) {
        path.moveTo(point(points[0]));
        for (int i = 1; i < points.size(); ++i)
            path.lineTo(point(points[i]));
        if (type == "polygon")
            path.closeSubpath();
    } else if (type == "line" || (type == "wall" && item.contains("x2"))) {
        path.moveTo(point(item));
        path.lineTo(point(item, "x2", "y2"));
    } else if (type == "can" || type == "ball") {
        const double r = item.value("radius").toDouble(type == "can" ? 33 : 34);
        path.addEllipse(point(item), r, r);
    } else if (type == "circle" || type == "ellipse" ||
               (type == "zone" && item.value("kind").toString() == "ellipse")) {
        path.addEllipse(itemRect(item));
    } else {
        path.addRect(itemRect(item));
    }
    return path;
}

double stroke(const QJsonObject &item) {
    if (item.value("type").toString() == "wall" && !item.contains("x2") &&
        item.value("points").toArray().isEmpty())
        return 0;
    if (item.contains("strokeWidth"))
        return item.value("strokeWidth").toDouble(20);
    const QString type = item.value("type").toString();
    return type == "line" || FieldGeometry::isCurve(type) || type == "wall" ? item.value("width").toDouble(20) : 0;
}

QColor itemColor(const QJsonObject &item, const QString &name, const QColor &fallback) {
    const auto value = item.value(name);
    if (value.isString() && value.toString() != "none") {
        QColor color(value.toString());
        if (color.isValid())
            return color;
    }
    return fallback;
}

void clipItem(QPainter &painter, const QJsonObject &item) {
    const auto clip = item.value("clip").toArray();
    if (clip.size() >= 4)
        painter.setClipRect(
            QRectF(clip[0].toDouble(), clip[1].toDouble(), clip[2].toDouble(), clip[3].toDouble()),
            Qt::IntersectClip);
}

QPixmap imagePixmap(const QString &source) {
    const QString key = QStringLiteral("ev3-field-image-%1").arg(qHash(source));
    QPixmap image;
    if (!QPixmapCache::find(key, &image)) {
        if (source.startsWith("data:"))
            image.loadFromData(QByteArray::fromBase64(source.section(',', 1).toLatin1()));
        else
            image.load(source);
        if (!image.isNull())
            QPixmapCache::insert(key, image);
    }
    return image;
}

QVector<QPointF> handles(const QJsonObject &item) {
    QVector<QPointF> result;
    const auto points = item.value("points").toArray();
    if (!points.isEmpty()) {
        for (const auto &p : points)
            result.push_back(point(p));
        return result;
    }
    const auto type = item.value("type").toString();
    if (type == "line" || (type == "wall" && item.contains("x2")) || FieldGeometry::isCurve(type)) {
        result << point(item) << point(item, "x2", "y2");
        if (FieldGeometry::isCurve(type))
            result << point(item, "cx1", "cy1") << point(item, "cx2", "cy2");
    } else if (type != "ball" && type != "can") {
        const QRectF r = itemRect(item);
        result << r.topLeft() << r.bottomRight();
    }
    return result;
}

QPainterPath visibleWall(const QJsonObject &item, double scale) {
    const auto type = item.value("type").toString();
    if (type == "curvedWall" || item.contains("x2") || !item.value("points").toArray().isEmpty()) {
        QPainterPathStroker outline;
        // This screen minimum is presentation only. The original millimetres
        // remain in the scene and continue to govern picking and physics.
        outline.setWidth(std::max(stroke(item), 4.0 / scale));
        outline.setCapStyle(Qt::RoundCap);
        outline.setJoinStyle(Qt::RoundJoin);
        return outline.createStroke(pathForItem(item));
    }
    return pathForItem(item);
}

void drawWallMaterial(QPainter &painter, const QJsonObject &item, double scale) {
    const auto shape = visibleWall(item, scale);
    // A small repeated masonry tile is deliberately independent of the wall's
    // physical dimensions. It stays legible when zooming the whole arena and
    // cannot change the floor image sampled by sensors in World.
    static const QPixmap masonry = [] {
        QPixmap tile(40, 20);
        tile.fill(QColor("#aeb8c1"));
        QPainter p(&tile);
        p.fillRect(QRect(20, 0, 20, 10), QColor("#bec6cd"));
        p.fillRect(QRect(0, 10, 10, 10), QColor("#bac3cb"));
        p.fillRect(QRect(10, 10, 20, 10), QColor("#b4bec7"));
        p.fillRect(QRect(30, 10, 10, 10), QColor("#bac3cb"));
        p.setPen(QPen(QColor("#edf0f3"), 1));
        p.drawLine(0, 0, 39, 0);
        p.drawLine(0, 10, 39, 10);
        p.drawLine(0, 0, 0, 10);
        p.drawLine(20, 0, 20, 10);
        p.drawLine(10, 10, 10, 19);
        p.drawLine(30, 10, 30, 19);
        return tile;
    }();
    QBrush material(masonry);
    material.setTransform(QTransform::fromScale(1.0 / scale, 1.0 / scale));
    painter.setBrush(material);
    painter.setPen(QPen(QColor("#485765"), 1.25 / scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPath(shape);
}

void drawItem(QPainter &painter, const QJsonObject &item, double scale, bool selected, bool regions) {
    const QString type = item.value("type").toString();
    if (type == "zone" && !regions)
        return;
    painter.save();
    clipItem(painter, item);
    const auto path = pathForItem(item);
    QColor color = itemColor(item, "color", (type == "wall" || type == "curvedWall") ? QColor("#a66440") : QColor("#20232a"));
    if (type == "image") {
        const auto image = imagePixmap(item.value("data").toString(item.value("path").toString()));
        if (!image.isNull())
            painter.drawPixmap(itemRect(item), image, image.rect());
    } else if (type == "wall" || type == "curvedWall") {
        drawWallMaterial(painter, item, scale);
    } else if (type == "line" || FieldGeometry::isCurve(type)) {
        if (item.value("fill").isString() && item.value("fill").toString() != "none")
            painter.fillPath(path, itemColor(item, "fill", color));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(
            QPen(itemColor(item, "stroke", color), stroke(item), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(path);
    } else if (type == "ball" || type == "can") {
        const QPointF center = point(item);
        const double radius = item.value("radius").toDouble(type == "can" ? 33 : 34);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 36));
        painter.drawEllipse(center + QPointF(3, 5), radius + 2, radius + 2);
        QRadialGradient gradient(center - QPointF(radius * .3, radius * .3), radius * 1.5);
        const auto appearance = item.value("appearance");
        if (type == "can" && appearance == "smooth-cylinder") {
            const auto base = itemColor(item, "color", QColor("#eeeeee"));
            gradient.setColorAt(0, base.lighter(108));
            gradient.setColorAt(1, base.darker(123));
            painter.setBrush(gradient);
            painter.setPen(QPen(base.darker(145), 2));
            painter.drawEllipse(center, radius, radius);
        } else if (type == "can" && appearance == "relay-baton") {
            const auto base = itemColor(item, "color", QColor("#959aa0"));
            painter.setPen(QPen(base.darker(150), 2));
            painter.setBrush(base);
            painter.drawEllipse(center, radius, radius);
            painter.setBrush(base.darker(185));
            painter.drawEllipse(center, radius * .72, radius * .72);
        } else if (type == "can") {
            gradient.setColorAt(0, QColor("#f3f6f7"));
            gradient.setColorAt(.6, QColor("#b7c5cb"));
            gradient.setColorAt(1, QColor("#6d7c84"));
            painter.setPen(QPen(itemColor(item, "color", QColor("#c73f44")), 5));
            painter.setBrush(gradient);
            painter.drawEllipse(center, radius, radius);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor("#6d7b83"), 1.6));
            painter.drawEllipse(center, radius * .73, radius * .73);
            painter.setBrush(QColor("#edf2f4"));
            painter.drawEllipse(center + QPointF(0, 3), radius * .19, radius * .32);
            painter.setBrush(QColor("#71818a"));
            painter.drawEllipse(center + QPointF(0, 7), radius * .095, radius * .12);
        } else {
            const auto kind = item.value("ballType").toString(item.value("profile").toString("tennis"));
            QColor base = itemColor(item, "color",
                                    kind == "plastic"    ? QColor("#e34743")
                                    : kind == "pingpong" ? QColor("#ef9c44")
                                                         : QColor("#bdcf45"));
            gradient.setColorAt(0, base.lighter(130));
            gradient.setColorAt(.65, base);
            gradient.setColorAt(1, base.darker(140));
            painter.setPen(QPen(base.darker(150), 1.5));
            painter.setBrush(gradient);
            painter.drawEllipse(center, radius, radius);
            if (kind == "tennis") {
                QPainterPath seam;
                seam.moveTo(center + QPointF(-radius * .92, -radius * .25));
                seam.cubicTo(center + QPointF(radius * .2, -radius * .98),
                             center + QPointF(-radius * .2, radius * .98),
                             center + QPointF(radius * .92, radius * .25));
                painter.setPen(QPen(QColor("#f3f7c8"), 2.6));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(seam);
            }
        }
    } else if (type == "zone") {
        color = itemColor(item, "color", QColor("#4b9ade"));
        QColor fill = color;
        fill.setAlpha(38);
        painter.setBrush(fill);
        painter.setPen(QPen(color, 1.5 / scale, Qt::DashLine));
        painter.drawPath(path);
        const QString label = item.value("name").toString(item.value("role").toString("Зона"));
        painter.save();
        painter.translate(path.boundingRect().topLeft() + QPointF(8 / scale, 8 / scale));
        painter.scale(1 / scale, 1 / scale);
        painter.setFont(QFont("Segoe UI", 9));
        painter.setPen(color.darker(135));
        painter.drawText(QPointF(0, 11), label);
        painter.restore();
    } else {
        const QColor fill = itemColor(item, "fill", color);
        painter.setBrush(item.value("fill").toString() == "none" ? QBrush(Qt::NoBrush) : QBrush(fill));
        const double width = item.value("strokeWidth").toDouble();
        painter.setPen(width > 0 ? QPen(itemColor(item, "stroke", color), width) : QPen(Qt::NoPen));
        painter.drawPath(path);
    }
    painter.restore();
    if (selected) {
        painter.save();
        painter.setBrush(Qt::NoBrush);
        QPainterPathStroker outline;
        outline.setWidth(std::max(stroke(item), 1.0) + 7 / scale);
        painter.setPen(QPen(QApplication::palette().color(QPalette::Highlight), 1.5 / scale, Qt::DashLine));
        painter.drawPath(stroke(item) > 0 ? outline.createStroke(path) : path);
        const auto nodes = handles(item);
        if (FieldGeometry::isCurve(type) && nodes.size() == 4) {
            painter.setPen(QPen(QColor("#8b9baf"), 1 / scale, Qt::DashLine));
            if (!item.value("points").toArray().isEmpty()) {
                painter.drawLine(nodes[0], nodes[1]);
                painter.drawLine(nodes[2], nodes[3]);
            } else {
                painter.drawLine(nodes[0], nodes[2]);
                painter.drawLine(nodes[1], nodes[3]);
            }
        }
        for (int i = 0; i < nodes.size(); ++i) {
            painter.setPen(QPen(QApplication::palette().color(QPalette::Highlight), 1 / scale));
            painter.setBrush(QApplication::palette().color(QPalette::Base));
            painter.drawRect(
                QRectF(nodes[i] - QPointF(3.5 / scale, 3.5 / scale), QSizeF(7 / scale, 7 / scale)));
        }
        painter.restore();
    }
}

QPixmap originalPixmap(const QString &resource) {
    static QHash<QString, QPixmap> images;
    const auto existing = images.constFind(resource);
    if (existing != images.cend())
        return *existing;
    QStringList candidates{resource};
    const auto file = resource.section('/', -1);
    candidates << ApplicationPaths::dataDirectory() + "/resources/images/" + file;
#ifdef STUDIO_SOURCE_DIR
    candidates << QStringLiteral(STUDIO_SOURCE_DIR) + "/resources/images/" + file;
#endif
    candidates << QDir::currentPath() + "/resources/images/" + file;
    QPixmap result;
    for (const auto &candidate : candidates)
        if (result.load(candidate))
            break;
    images.insert(resource, result);
    return result;
}

QPixmap sensorPixmap(const QString &resource) {
    static QHash<QString, QPixmap> images;
    if (images.contains(resource))
        return images.value(resource);
    QPixmap result;
    QStringList candidates{resource};
    const QString file = resource.section('/', -1);
    candidates << ApplicationPaths::dataDirectory() + "/resources/images/" + file;
#ifdef STUDIO_SOURCE_DIR
    candidates << QStringLiteral(STUDIO_SOURCE_DIR) + "/resources/images/" + file;
#endif
    candidates << QDir::currentPath() + "/resources/images/" + file;
    for (const auto &path : candidates) {
        const QImage image(path);
        if (image.isNull())
            continue;
        int left = image.width(), top = image.height(), right = -1, bottom = -1;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) > 0) {
                    left = std::min(left, x);
                    top = std::min(top, y);
                    right = std::max(right, x);
                    bottom = std::max(bottom, y);
                }
        if (right >= left && bottom >= top)
            result = QPixmap::fromImage(image.copy(QRect(QPoint(left, top), QPoint(right, bottom))));
        images.insert(resource, result);
        return result;
    }
    images.insert(resource, result);
    return result;
}

QRectF containImage(const QSizeF &size, const QRectF &bounds) {
    const double factor = std::min(bounds.width() / size.width(), bounds.height() / size.height());
    const QSizeF fitted = size * factor;
    return {bounds.center() - QPointF(fitted.width() / 2, fitted.height() / 2), fitted};
}

void drawLegoBeam(QPainter &painter, const QString &preset, double scale = 1) {
    const auto spec = LegoModelData::beamArtwork(preset);
    const auto image = originalPixmap(spec.resource);
    const double unit = SensorGeometry::moduleMm / spec.pixelsPerModule * scale;
    if (!image.isNull()) {
        painter.drawPixmap(QRectF(-spec.pivotPixels.x() * unit, -spec.pivotPixels.y() * unit,
                                  image.width() * unit, image.height() * unit),
                           image, image.rect());
        return;
    }
    const auto points = LegoModelData::beamPoints(preset);
    painter.setPen(QPen(QColor("#d7d9dc"), 8 * scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    for (int i = 1; i < points.size(); ++i)
        painter.drawLine(points[i - 1] * scale, points[i] * scale);
}

void drawZMBeam(QPainter &painter, const QString &preset) {
    const auto spec = ZMArtworkData::kickers().value(preset).toObject();
    const auto image = originalPixmap(":/images/zm_" + spec.value("file").toString().replace('-', '_'));
    const auto anchor = spec.value("anchor").toArray();
    const double u = 10. / spec.value("pitch").toDouble(184);
    if (image.isNull() || anchor.size() != 2)
        return;
    painter.save();
    painter.rotate(180);
    if (spec.value("mirrorY").toBool())
        painter.scale(1, -1);
    painter.drawPixmap(QRectF(-anchor[0].toDouble() * u, -anchor[1].toDouble() * u,
                              image.width() * u, image.height() * u), image, image.rect());
    painter.restore();
}

void drawZMMechanism(QPainter &painter, const QJsonObject &robot) {
    auto m = robot.value("mechanism").toObject();
    m["platform"] = "zmrobo";
    const auto type = m.value("type").toString("fixed");
    const double joint = robot.value("mechanismAngle").toDouble(m.value("initialAngle").toDouble());
    painter.save();
    painter.translate(m.value("x").toDouble(robot.value("bodyOffsetX").toDouble() +
                                           robot.value("bodyLength").toDouble(180) / 2),
                      m.value("y").toDouble());
    painter.rotate(m.value("angle").toDouble());
    if (type == "fixed") {
        const QString name = m.value("shape").toString("small");
        const auto spec = ZMArtworkData::claws().value(name).toObject();
        const auto anchor = spec.value("anchor").toArray();
        const auto image = originalPixmap(":/images/zm_claw_" + name + ".png");
        if (!image.isNull() && anchor.size() == 2) {
            const double u = 10. / spec.value("pitch").toDouble(80);
            painter.rotate(spec.value("orientation").toDouble() - 90);
            painter.drawPixmap(QRectF(-anchor[0].toDouble() * u, -anchor[1].toDouble() * u,
                                      image.width() * u, image.height() * u), image, image.rect());
        }
    } else {
        painter.setPen(QPen(QColor("#5c6870"), 1.4));
        painter.setBrush(QColor("#bcc3c7"));
        painter.drawRect(QRectF(-30, -20, 50, 40));
        painter.fillRect(QRectF(-30, -20, 9, 40), QColor("#737e85"));
        if (type == "gripper") {
            const auto beam = originalPixmap(":/images/zm_beam_straight.png");
            const double u = 10. / 169.;
            const QRectF target(-124 * u, -450 * u, 1600 * u, 900 * u);
            if (!beam.isNull()) {
                for (const double right : {-55., -25.}) {
                    painter.save();
                    painter.translate(6, right);
                    painter.rotate(90);
                    painter.drawPixmap(target, beam, beam.rect());
                    painter.restore();
                }
                const double half = RobotGeometry::gripperHalfAngle(m, joint);
                for (const double side : {-1., 1.}) {
                    painter.save();
                    painter.translate(10, side * 55);
                    painter.rotate(side * half);
                    painter.drawPixmap(target, beam, beam.rect());
                    painter.restore();
                }
            }
        } else {
            painter.save();
            painter.rotate(joint);
            drawZMBeam(painter, m.value("lengthPreset").toString("short"));
            painter.restore();
        }
        painter.save();
        painter.rotate(joint);
        painter.setPen(QPen(QColor("#721408"), 1.3));
        painter.setBrush(QColor("#ce2a16"));
        painter.drawEllipse(QPointF(), 3.1, 3.1);
        painter.drawLine(QPointF(-2.3, 0), QPointF(2.3, 0));
        painter.drawLine(QPointF(0, -2.3), QPointF(0, 2.3));
        painter.restore();
    }
    painter.restore();
}

void drawZMBody(QPainter &painter, const QJsonObject &robot, double steering) {
    const QString chassis = robot.value("chassis").toString("e6-standard");
    const QString file = robot["controller"].toString()=="E7" && chassis!="car" ? "robot_e7" : chassis == "m6" ? "robot_m6" : chassis == "car" ? "robot_car"
                       : chassis == "e6-sport" ? "robot_e6" : "robot_e6_standard";
    const auto image = originalPixmap(":/images/zm_" + file + ".png");
    const double size = robot.value("bodySize").toDouble(chassis == "car" ? 392 : 180);
    if (chassis != "car") {
        painter.save();
        painter.rotate(file=="robot_e7" ? 0 : chassis == "m6" ? 90 : chassis == "e6-sport" ? 0 : -90);
        painter.drawPixmap(QRectF(-size / 2, -size / 2, size, size), image, image.rect());
        painter.restore();
        return;
    }
    const double u = size / 1920;
    constexpr double fronts[][6] = {{132,48,336,154,300,225}, {132,920,336,160,300,908}};
    QPainterPath clip;
    clip.addRect(QRectF(-960 * u, -540 * u, 1920 * u, 1080 * u));
    for (const auto &f : fronts) {
        QPainterPath wheel;
        wheel.addRect(QRectF((960-f[0]-f[2])*u, (540-f[1]-f[3])*u, f[2]*u, f[3]*u));
        clip = clip.subtracted(wheel);
    }
    painter.save();
    painter.setClipPath(clip, Qt::IntersectClip);
    painter.rotate(180);
    painter.drawPixmap(QRectF(-960 * u, -540 * u, 1920 * u, 1080 * u), image, image.rect());
    painter.restore();
    const auto angles = RobotGeometry::carWheelAngles(robot, steering);
    for (int i = 0; i < 2; ++i) {
        const auto &f = fronts[i];
        painter.save();
        painter.translate((960-f[4])*u, (540-f[5])*u);
        painter.rotate(angles[i] + 180);
        painter.drawPixmap(QRectF((f[0]-f[4])*u, (f[1]-f[5])*u, f[2]*u, f[3]*u), image,
                           QRectF(f[0],f[1],f[2],f[3]));
        painter.restore();
    }
}

void drawMechanism(QPainter &painter, const QJsonObject &robot, double scale, bool selected,
                   const QPalette &colors) {
    const auto m = robot.value("mechanism").toObject();
    if (m.isEmpty())
        return;
    const auto joint = robot.value("mechanismAngle").toDouble(m.value("initialAngle").toDouble());
    const auto parts = RobotGeometry::mechanismParts(robot, joint, robot.value("unoLiftAngle").toDouble());
    const auto shape = RobotGeometry::path(parts);
    const QString type = m.value("type").toString("fixed");
    const bool custom =
        (type == "fixed" && (!m.value("polygons").toArray().isEmpty() || !m.contains("shape"))) ||
        (type == "kicker" && !m.value("points").toArray().isEmpty()) ||
        (type == "gripper" && (!m.value("jawPoints").toArray().isEmpty() ||
                               m.value("length").toDouble(64) != 64 || m.value("jawWidth").toDouble(8) != 8));
    if (UnoRobotGeometry::matches(robot)) {
        painter.setPen(QPen(QColor("#424e56"), 1));
        for (int i = 0; i < parts.size(); ++i) {
            painter.setBrush(i >= parts.size()-2 ? QColor(i == parts.size()-2 ? "#df9032" : "#2595a7")
                                                  : QColor("#616c75"));
            painter.drawPolygon(parts[i]);
        }
    } else if ((RobotGeometry::isZMROBO(robot) || RobotGeometry::usesStaticClawArtwork(robot)) && !custom) {
        drawZMMechanism(painter, robot);
    } else if (custom) {
        painter.setPen(QPen(QColor("#667780"), 1));
        painter.setBrush(QColor("#d4d9dd"));
        painter.drawPath(shape);
    } else {
        painter.save();
        painter.translate(m.value("x").toDouble(robot.value("bodyOffsetX").toDouble() +
                                                robot.value("bodyLength").toDouble(124) / 2),
                          m.value("y").toDouble());
        painter.rotate(m.value("angle").toDouble());
        if (type == "kicker") {
            const auto preset = m.value("lengthPreset").toString(m.value("kickerLength").toString("short"));
            double resize = 1;
            if (m.contains("length") && !m.contains("lengthPreset") && !m.contains("kickerLength"))
                resize = m.value("length").toDouble(64) / (preset == "short" ? 57.6 : 64.);
            painter.setPen(QPen(QColor("#697780"), .8));
            painter.setBrush(QColor("#a8afb4"));
            painter.drawRoundedRect(QRectF(-24, -16, 40, 32), 3, 3);
            painter.rotate(joint);
            drawLegoBeam(painter, preset, resize);
        } else if (type == "gripper") {
            const double separation = m.value("width").toDouble(m.value("jawSeparation").toDouble(24));
            // Keep the original gear/motor artwork, clipping off the static
            // fingers: the two supplied LEGO arms are rendered at the actual
            // encoder-derived joint angle below.
            auto localRobot = robot;
            auto local = m;
            local["x"] = 0;
            local["y"] = 0;
            local["angle"] = 0;
            localRobot["mechanism"] = local;
            const auto localParts = RobotGeometry::mechanismParts(localRobot, joint);
            QPainterPath housing;
            housing.setFillRule(Qt::WindingFill);
            for (int i = 0; i < std::min(3, int(localParts.size())); ++i) {
                housing.addPolygon(localParts[i]);
                housing.closeSubpath();
            }
            painter.setPen(QPen(QColor("#5c656b"), .7));
            painter.setBrush(QColor("#9ba2a8"));
            painter.drawPath(housing);
            const auto image = originalPixmap(":/images/lego_gripper.png");
            if (!image.isNull()) {
                painter.save();
                painter.setClipPath(housing, Qt::IntersectClip);
                painter.rotate(90);
                constexpr double unit = 8. / 49.;
                painter.drawPixmap(
                    QRectF(-508.5 * unit, -408. * unit, image.width() * unit, image.height() * unit), image,
                    image.rect());
                painter.restore();
            }
            const double half = RobotGeometry::gripperHalfAngle(m, joint);
            for (double side : {-1., 1.}) {
                painter.save();
                painter.translate(0, side * separation / 2);
                painter.rotate(side * half);
                painter.scale(1, -side);
                drawLegoBeam(painter, "medium");
                painter.restore();
                painter.setPen(QPen(QColor("#535a60"), .8));
                painter.setBrush(QColor("#f2f1ec"));
                painter.drawEllipse(QPointF(0, side * separation / 2), 3.2, 3.2);
            }
        } else {
            const auto shapeName = m.value("shape").toString("small");
            const auto preset = shapeName == "small"                             ? QString("short")
                                : shapeName == "medium" || shapeName == "narrow" ? QString("medium")
                                : shapeName == "extraLarge"                      ? QString("extraLong")
                                                                                 : QString("long");
            const double separation = m.value("width").toDouble(88);
            painter.setPen(QPen(QColor("#d5d7d9"), 8, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(0, -separation / 2), QPointF(0, separation / 2));
            for (double side : {-1., 1.}) {
                painter.save();
                painter.translate(0, side * separation / 2);
                painter.scale(1, -side);
                drawLegoBeam(painter, preset);
                painter.restore();
            }
        }
        painter.restore();
    }
    if (selected) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(colors.color(QPalette::Highlight), 1.6 / scale, Qt::DashLine));
        painter.drawPath(shape);
    }
}

void drawCar(QPainter &painter, const QJsonObject &robot, double steering) {
    const auto d = RobotGeometry::drive(robot);
    const double length = robot.value("bodyLength").toDouble(311.6),
                 width = robot.value("bodyWidth").toDouble(180);
    const auto image = originalPixmap(":/images/rally_ev3.png");
    if (!image.isNull()) {
        const auto source = LegoModelData::rallySourceRect();
        const auto target =
            containImage(source.size(), QRectF(robot.value("bodyOffsetX").toDouble() - length / 2, -width / 2,
                                               length, width));
        const QRectF wheelSources[] = {
            {1222, 151, 248, 145}, {305, 188, 250, 143}, {1222, 800, 248, 147}, {305, 767, 250, 143}};
        QPainterPath crop;
        crop.addRect(target);
        for (const auto &wheel : wheelSources) {
            const QRectF cut(target.left() + (wheel.left() - source.left()) * target.width() / source.width(),
                             target.top() + (wheel.top() - source.top()) * target.height() / source.height(),
                             wheel.width() * target.width() / source.width(),
                             wheel.height() * target.height() / source.height());
            QPainterPath hole;
            hole.addRect(cut);
            crop = crop.subtracted(hole);
        }
        painter.save();
        painter.setClipPath(crop, Qt::IntersectClip);
        painter.drawPixmap(target, image, source);
        painter.restore();
        const double rear = RobotGeometry::rearAxleX(robot), front = rear + RobotGeometry::wheelBase(robot),
                     frontTrack = d.value("frontTrack").toDouble(151.488),
                     rearTrack = d.value("rearTrack").toDouble(134.456),
                     diameter = d.value("wheelDiameter").toDouble(robot.value("wheelDiameter").toDouble(56)),
                     tyreWidth = d.value("wheelWidth").toDouble(28);
        const auto angles = RobotGeometry::carWheelAngles(robot, steering);
        for (int side = 0; side < 2; ++side)
            for (int axle = 0; axle < 2; ++axle) {
                const int index = side * 2 + axle;
                painter.save();
                painter.translate(axle ? rear : front, (side ? 1 : -1) * (axle ? rearTrack : frontTrack) / 2);
                painter.rotate(axle ? 0 : angles[side]);
                const QRectF tyre(-diameter / 2, -tyreWidth / 2, diameter, tyreWidth);
                painter.setPen(QPen(QColor("#1d2023"), .8));
                painter.setBrush(QColor("#303236"));
                painter.drawRoundedRect(tyre, 2, 2);
                painter.drawPixmap(containImage(wheelSources[index].size(), tyre), image,
                                   wheelSources[index]);
                painter.restore();
            }
    } else {
        painter.setPen(QPen(QColor("#687782"), 1));
        painter.setBrush(QColor("#c4cbd0"));
        painter.drawPath(RobotGeometry::path(RobotGeometry::carParts(robot, steering)));
    }
}

void drawSensorEffects(QPainter &painter, const QJsonObject &sensor, const QJsonObject &reading, double scale,
                       bool selected) {
    const auto optical = reading.value("optical").toObject();
    const auto type = SensorGeometry::kind(sensor);
    if (optical.isEmpty() || !optical.value("active").toBool())
        return;
    const auto origin = SensorGeometry::sensingOrigin(sensor);
    const double distance = std::max(0.0, optical.value("distance").toDouble());
    painter.save();
    painter.translate(origin);
    if (type == "ultrasonic" || type == "laser" || type == "ir") {
        if (selected || optical.value("detected").toBool()) {
            const QColor color = type == "ultrasonic" ? QColor("#268fba") : QColor("#d34e51");
            painter.setPen(QPen(QColor(color.red(), color.green(), color.blue(), 150), 1 / scale));
            const double half = optical.value("beamHalfAngle").toDouble(SensorGeometry::rangeHalfAngle(sensor));
            if (half > 0) {
                QPainterPath beam;
                beam.moveTo(0, 0);
                beam.arcTo(QRectF(-distance, -distance, distance * 2, distance * 2), -half, half * 2);
                beam.closeSubpath();
                painter.setBrush(QColor(color.red(), color.green(), color.blue(), 25));
                painter.drawPath(beam);
            } else {
                painter.drawLine(QPointF(), QPointF(distance, 0));
            }
        }
    } else if (type == "color") {
        const double factor = std::clamp(optical.value("illuminationFactor").toDouble(), 0.0, 1.0);
        if (factor > 0) {
            const bool vex = sensor.value("platform") == "vex";
            const auto mode = vex ? QStringLiteral("reflected")
                                  : reading.value("mode").toString(sensor.value("mode").toString("reflected"));
            const bool rgb = mode == "color" || mode == "rgbRaw" || mode == "rgb";
            const bool forward = optical.value("direction").toString() == "forward";
            const double radius =
                optical.value("footprintRadius").toDouble(SensorGeometry::footprintRadius(sensor));
            const bool spike = sensor.value("controller").toString() == "SPIKE";
            const QColor lights[] = {vex ? QColor("#df8b30") : spike ? QColor("#f1f6ff") : QColor("#e83c41"),
                                      spike ? QColor("#f1f6ff") : QColor("#31b65e"),
                                      spike ? QColor("#f1f6ff") : QColor("#4388e4")};
            const bool multiple = rgb || spike;
            if (mode != "ambient")
                for (int i = 0; i < (multiple ? 3 : 1); ++i) {
                    const auto color = lights[i];
                    painter.setPen(QPen(QColor(color.red(), color.green(), color.blue(), int(150 * factor)),
                                        .8 / scale));
                    painter.setBrush(QColor(color.red(), color.green(), color.blue(), int(65 * factor)));
                    if (forward) {
                        const double center = multiple ? (i - 1) * 4.0 : 0;
                        const double half = optical.value("beamHalfAngle").toDouble(7) / (multiple ? 2 : 1);
                        QPainterPath beam;
                        beam.moveTo(0, 0);
                        beam.lineTo(rotated(QPointF(distance, 0), center - half));
                        beam.lineTo(rotated(QPointF(distance, 0), center + half));
                        beam.closeSubpath();
                        painter.drawPath(beam);
                    } else {
                        const QPointF center(0, multiple ? (i - 1) * radius * .65 : 0);
                        painter.drawEllipse(center, multiple ? radius * .7 : radius, multiple ? radius * .7 : radius);
                    }
                }
        }
    }
    painter.restore();
}

double zmEyeBrightness(int mode, int index, double time) {
    const int phase = int(std::floor(time * 6)) % 8;
    switch (mode) {
    case 1: return 1;
    case 2: return int(std::floor(time * 3)) % 2 ? 0 : 1;
    case 3: return .15 + .85 * (.5 - .5 * std::cos(time * RobotGeometry::pi * 2));
    case 4: return index == phase ? 1 : .03;
    case 5: return index == (8 - phase) % 8 ? 1 : .03;
    case 6: return index == phase || index == (phase + 4) % 8 ? 1 : .03;
    case 7: return index % 2 == int(std::floor(time * 3)) % 2 ? 1 : .03;
    case 8: return index <= int(std::floor(time * 4)) % 9 ? 1 : .03;
    case 9: {
        const double tick = std::floor(time * 3), f = time * 3 - tick;
        const double raw = std::sin((tick + 1) * 12.9898 + (index + 1) * 78.233) * 43758.5453;
        return raw - std::floor(raw) > .72 ? std::pow(std::sin(f * RobotGeometry::pi), 2) : .03;
    }
    default: return 1;
    }
}

void drawZMSensorEffects(QPainter &p, const QJsonObject &robot, const QJsonObject &sensor,
                         const QJsonObject &reading, double scale, bool selected) {
    const QString kind = sensor.value("type").toString(), key = QString::number(sensor.value("port").toInt());
    const auto devices = robot.value("devices").toObject();
    const auto cfg = robot.value("deviceSettings").toObject().value(key).toObject();
    const auto value = reading.value("value");
    const QColor palette[]{QColor(), QColor("#ff3737"), QColor("#31db54"), QColor("#396bff"),
                            QColor("#ffdc40"), QColor("#d94cff"), QColor("#48deff"), QColor("#ffffff")};
    if ((kind == "sonar" || kind == "laser" || kind == "ir") && (value.isDouble() || selected)) {
        const double distance = value.isDouble() ? value.toDouble() * (kind == "laser" ? 1 : 10)
                                                : kind == "sonar" ? 2500 : kind == "ir" ? 800 : 2000;
        p.setPen(QPen(kind == "sonar" ? QColor(0, 137, 102, 128) : QColor(221, 17, 17, 153), 1 / scale));
        if (kind == "sonar") {
            QPainterPath sector;
            sector.moveTo(0, 0);
            sector.arcTo(QRectF(-distance, -distance, distance * 2, distance * 2), -15, 30);
            sector.closeSubpath();
            p.setBrush(QColor(0, 137, 102, 38)); p.drawPath(sector);
        } else p.drawLine(QPointF(), QPointF(distance, 0));
    }
    if (kind == "light" && robot.value("light_leds").toObject().value(key).toBool(true)) {
        const double h = SensorGeometry::heightMm(sensor);
        p.setPen(QPen(QColor("#bc8900"), .75 / scale)); p.setBrush(QColor(255, 219, 53, 64));
        if (sensor.value("direction").toString() == "forward") {
            QPainterPath cone; cone.moveTo(0, 0); cone.arcTo(QRectF(-60, -60, 120, 120), -7, 14);
            cone.closeSubpath(); p.drawPath(cone);
        } else p.drawEllipse(QPointF(), h, h);
    }
    if (kind == "led") {
        const int index = std::clamp(robot.value("lamps").toObject().value(key).toInt(), 0, 7);
        if (index) {
            auto c = palette[index]; c.setAlpha(100);
            p.setPen(Qt::NoPen); p.setBrush(c); p.drawEllipse(QPointF(), 30, 30);
            p.setBrush(palette[index]); p.drawEllipse(QPointF(), 8, 8);
        }
    }
    if (kind == "touch" && value.toDouble() != 0) p.fillRect(QRectF(13, -7, 5, 14), QColor(255, 65, 59, 170));
    if (kind == "line") {
        const auto runtime = devices.value("lineColors").toObject().value(key);
        auto colors = runtime.isArray() ? runtime.toArray() : cfg.value("lineColors").toArray();
        const double offsets[]{-50, -25, -15, 0, 15, 25, 50};
        const double radius = .18 * SensorGeometry::heightMm(sensor);
        for (int i = 0; i < 7; ++i) {
            const int index = std::clamp(i < colors.size() ? colors[i].toInt(7) : 7, 0, 7);
            if (index) {
                auto color = palette[index]; color.setAlpha(153);
                p.setPen(QPen(palette[index], .5 / scale)); p.setBrush(color);
                p.drawEllipse(QPointF(0, offsets[i]), radius, radius);
            }
            p.save(); p.translate(7 + 9 / scale, offsets[i]); p.scale(1 / scale, 1 / scale);
            p.setPen(QColor("#333333")); p.setFont(QFont("Segoe UI", 7));
            p.drawText(QPointF(), QString::number(i + 1)); p.restore();
        }
    }
    if (kind == "eye") {
        const int mode = devices.value("eyeModes").toObject().value(key).toInt(cfg.value("eyeMode").toInt());
        const int base = devices.value("eyeColor").toObject().value(key).toInt(cfg.value("eyeColor").toInt(0xff0000));
        const auto runtime = devices.value("eyeColors").toObject().value(key);
        const auto colors = runtime.isArray() ? runtime.toArray() : cfg.value("eyeColors").toArray();
        const QPointF center((530 - 123) * 40. / 817 - 20, (530 - 122) * 40. / 818 - 20);
        for (int i = 0; i < 8; ++i) {
            const int rgb = mode ? base : i < colors.size() ? colors[i].toInt() : 0;
            if (!rgb) continue;
            const double angle = -90 + i * 45;
            QPolygonF wedge;
            for (int n = 0; n <= 8; ++n) wedge << center + RobotGeometry::rotate({14.3, 0}, angle - 14.9 + n * 29.8 / 8);
            for (int n = 8; n >= 0; --n) wedge << center + RobotGeometry::rotate({10.1, 0}, angle - 14.9 + n * 29.8 / 8);
            auto color = QColor::fromRgb(rgb); color.setAlphaF(std::clamp(zmEyeBrightness(mode, i, robot.value("time").toDouble() / 1000), 0., 1.));
            p.setPen(Qt::NoPen); p.setBrush(color); p.drawPolygon(wedge);
        }
    }
}

void drawUnoBody(QPainter &p, const QJsonObject &robot) {
    using namespace UnoRobotGeometry;
    p.save();
    const auto depth = QColor("#3a4d58");
    p.setPen(QPen(depth, 1.7));
    for (double side : {-1., 1.}) {
        const double y = side * wheelTrack / 2;
        p.setBrush(QColor("#f3f0e9"));
        p.drawRoundedRect(QRectF(-wheelDiameter/2, y-wheelWidth/2, wheelDiameter, wheelWidth), 6, 6);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#196dbe"));
        p.drawRoundedRect(QRectF(-39, y-9, 78, 18), 3, 3);
        p.setPen(QPen(depth, 1.7));
    }
    const QRectF tray(bodyOffset-bodyLength/2, -bodyWidth/2, bodyLength, bodyWidth);
    p.setBrush(QColor("#777e83"));
    p.drawRoundedRect(tray, 10, 10);
    p.setPen(QPen(QColor("#565d62"), 2.));
    p.setBrush(QColor("#a6a8a8"));
    p.drawRoundedRect(tray.adjusted(3,3,-3,-3), 7, 7);
    const auto board = [&](QRectF rect, const QColor &fill) {
        p.setPen(QPen(fill.darker(152), 1));
        p.setBrush(fill);
        p.drawRoundedRect(rect, 2, 2);
    };
    board({-139,-59,65,52}, QColor("#1978b4"));
    board({-133,-53,47,6}, QColor("#26303a"));
    board({-125,-17,44,7}, QColor("#26303a"));
    board({-149,-36,18,12}, QColor("#dae1e1"));
    p.setPen(Qt::white);
    QFont brand = p.font();
    brand.setPixelSize(12);
    brand.setBold(true);
    p.setFont(brand);
    p.drawText(QRectF(-130,-48,50,31), Qt::AlignCenter, "UNO");
    board({-47,-42,43,43}, QColor("#ae3c2c"));
    board({-38,-32,24,20}, QColor("#323741"));
    board({-53,17,48,31}, QColor("#e4e4d8"));
    board({-137,16,45,29}, QColor("#47935c"));
    for (int i = 0; i < 5; ++i) {
        for (int j = 0; j < 2; ++j) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#374951"));
            p.drawEllipse(QPointF(-48+i*7.8,23+j*16), 1.5, 1.5);
        }
    }
    const auto pins = robot.value("arduinoPins").toObject();
    if (hasSonar(pins)) {
        board({29,-23,24,46}, QColor("#236d9a"));
        p.setPen(QPen(QColor("#4e5963"), 1));
        p.setBrush(QColor("#d6dcdb"));
        for (double y : {-12.,12.}) p.drawEllipse(QPointF(45., y), 8., 8.);
    }
    p.setPen(Qt::NoPen);
    const auto line = robot.value("unoSensors").toObject().value("line").toArray();
    for (int i = 0; i < 5; ++i) {
        if (linePin(pins, i).isEmpty()) continue;
        const double reflectance = line.size() == 5 ? line[i].toDouble() : 100.;
        p.setBrush(QColor::fromHsv(53, 135, qBound(65, qRound(65+1.85*reflectance), 250)));
        p.drawEllipse(QPointF(lineX, lineOffsets[i]), 3., 3.);
    }
    p.restore();
}

void drawRobot(QPainter &painter, const QJsonObject &robot, double scale, bool selected, int selectedSensor,
               const QPalette &colors) {
    const QPointF position = point(robot);
    const double angle = robot.value("angle").toDouble();
    const bool car = RobotGeometry::isCar(robot);
    const double bodyL = robot.value("bodyLength").toDouble(car ? 311.6 : 124),
                 bodyW = robot.value("bodyWidth").toDouble(car ? 180 : 164);
    const double bodyOffsetX = robot.value("bodyOffsetX").toDouble();
    const double steering =
        robot.value("car")
            .toObject()
            .value("steering")
            .toDouble(RobotGeometry::drive(robot).value("initialSteeringAngle").toDouble());
    const QRectF bodyBounds = RobotGeometry::path(RobotGeometry::chassisParts(robot, steering)).boundingRect();
    const double outerHeight = bodyBounds.height();
    painter.save();
    painter.translate(position);
    painter.rotate(angle);
    if (RobotGeometry::isZMROBO(robot) && robot.value("devices").toObject().value("sound").toObject().value("active").toBool()) {
        const double phase = std::fmod(robot.value("time").toDouble() / 500., 1.);
        painter.setBrush(Qt::NoBrush);
        QColor wave("#edb83e"); wave.setAlphaF((1 - phase) * .75);
        painter.setPen(QPen(wave, 1.7 / scale));
        for (int i = 0; i < 3; ++i) {
            const double radius = robot.value("bodySize").toDouble(180) * .7 + (phase + i) * 30;
            painter.drawEllipse(QPointF(), radius, radius);
        }
    }
    const auto tone = robot.value("tone").toObject();
    if (tone.value("active").toBool()) {
        const double phase = std::fmod(robot.value("time").toDouble() / 350.0, 1.0);
        const double loudness = std::clamp(tone.value("volume").toDouble(60) / 100.0, .1, 1.0);
        painter.setBrush(Qt::NoBrush);
        for (int ring = 0; ring < 3; ++ring) {
            QColor wave("#51b8ed");
            wave.setAlpha(int((140 - ring * 30) * loudness));
            const double radius = std::max(bodyL, bodyW) / 2 + 25 + (ring + phase) * 26;
            painter.setPen(QPen(wave, 2 / scale));
            painter.drawArc(QRectF(-radius, -radius, radius * 2, radius * 2), -60 * 16, 120 * 16);
            painter.drawArc(QRectF(-radius, -radius, radius * 2, radius * 2), 120 * 16, 120 * 16);
        }
    }
    if (selected && selectedSensor == -1) {
        auto accent = colors.color(QPalette::Highlight);
        accent.setAlpha(18);
        painter.setBrush(accent);
        painter.setPen(QPen(colors.color(QPalette::Highlight), 1.4 / scale, Qt::DashLine));
        painter.drawRoundedRect(bodyBounds.adjusted(-12, -12, 12, 12), 9, 9);
        painter.setPen(QPen(colors.color(QPalette::Highlight), 2 / scale));
        painter.drawLine(QPointF(bodyOffsetX + bodyL / 2 + 18, 0), QPointF(bodyOffsetX + bodyL / 2 + 44, 0));
        painter.drawLine(QPointF(bodyOffsetX + bodyL / 2 + 44, 0), QPointF(bodyOffsetX + bodyL / 2 + 34, -7));
        painter.drawLine(QPointF(bodyOffsetX + bodyL / 2 + 44, 0), QPointF(bodyOffsetX + bodyL / 2 + 34, 7));
    }
    // Keep the source PNGs intact and preserve their aspect ratio. The
    // measured footprint belongs to the collision geometry, not image padding.
    const auto model = originalPixmap(":/images/ev3_robot.png");
    if (UnoRobotGeometry::matches(robot))
        drawUnoBody(painter, robot);
    else if (VexIQ::matches(robot)) {
        const auto artwork = VexIQ::fieldArtwork().value("robots").toObject()
            .value(robot.value("controller").toString()).toObject();
        const auto installed = robot.value("frontSensorPlate").toBool()
            ? originalPixmap(QStringLiteral(":/vex/field/") + artwork.value("image").toString()) : QPixmap{};
        if (!installed.isNull())
            painter.drawPixmap(VexIQ::artworkRect(artwork), installed, installed.rect());
        else {
            const auto body = originalPixmap(":/images/vex-sprint.png");
            painter.drawPixmap(QRectF(-90, -90, 180, 180), body, body.rect());
        }
    }
    else if (RobotGeometry::isZMROBO(robot))
        drawZMBody(painter, robot, steering);
    else if (robot.value("controller").toString() == "NXT" && !car) {
        const auto nxt = originalPixmap(":/images/nxt_robot.png");
        const double u = LegoModelData::nxtArtworkScale(robot);
        painter.save();
        painter.translate(LegoModelData::nxtArtworkOffset(robot), 0);
        painter.rotate(90);
        painter.drawPixmap(QRectF(-480 * u, -520 * u, nxt.width() * u, nxt.height() * u), nxt, nxt.rect());
        painter.restore();
    }
    else if (robot.value("controller").toString() == "SPIKE" && !car) {
        const auto spike = originalPixmap(":/images/spike_robot.png");
        const double u = LegoModelData::spikeArtworkScale(robot);
        painter.save();
        painter.translate(LegoModelData::spikeArtworkOffset(robot), 0);
        painter.rotate(90);
        painter.drawPixmap(QRectF(-548 * u, -323 * u, spike.width() * u, spike.height() * u), spike, spike.rect());
        painter.restore();
    }
    else if (car)
        drawCar(painter, robot, steering);
    else if (!model.isNull()) {
        painter.save();
        painter.translate(bodyOffsetX, 0);
        painter.rotate(180);
        const QRectF source(146, 33, 821, 1016);
        painter.drawPixmap(containImage(source.size(), QRectF(-bodyL / 2, -bodyW / 2, bodyL, bodyW)), model,
                           source);
        painter.restore();
    } else {
        painter.setPen(QPen(QColor("#79828b"), 1.5));
        painter.setBrush(QColor("#e4e8eb"));
        painter.drawRoundedRect(bodyBounds, 8, 8);
        painter.setPen(QColor("#36424d"));
        painter.drawText(bodyBounds, Qt::AlignCenter, "EV3");
    }
    // The robot raster already contains its drive motors. Motor port metadata
    // is configuration, not another field object; only sensors are drawn here.
    const auto sensors = robot.value("sensors").toArray();
    for (const auto &value : sensors) {
        const auto sensor = value.toObject();
        const int port = sensor.value("port").toInt(1);
        const QPointF local = point(sensor);
        painter.save();
        painter.translate(local);
        painter.rotate(sensor.value("angle").toDouble());
        const auto sprite = SensorGeometry::sprite(sensor);
        const auto image = sprite.sourceRect.isValid() ? originalPixmap(sprite.resourcePath)
                                                       : sensorPixmap(sprite.resourcePath);
        const auto body = SensorGeometry::bodyRect(sensor);
        const auto reading = robot.value("sensorValues").toObject().value(QString::number(port)).toObject();
        const bool vex = VexIQ::matches(robot);
        const bool groundSpot = vex && SensorGeometry::kind(sensor) == "color" &&
                                SensorGeometry::direction(sensor) == "down";
        if (vex && !groundSpot) drawSensorEffects(painter, sensor, reading, scale, selected && port == selectedSensor);
        if (!image.isNull()) {
            painter.save();
            painter.rotate(sprite.artworkRotation);
            if (RobotGeometry::isZMROBO(robot) && sensor.value("type").toString() == "line") {
                constexpr double source[]{74,229,549,769,959,1150,1370,1690,1846};
                constexpr double positions[]{-65,-50,-25,-15,0,15,25,50,65};
                for (int i = 0; i < 8; ++i)
                    painter.drawPixmap(QRectF(positions[i], -5, positions[i+1]-positions[i]+.02, 10),
                                       image, QRectF(source[i], 550, source[i+1]-source[i], 149));
            } else painter.drawPixmap(sprite.artworkRect, image,
                                       sprite.sourceRect.isValid() ? sprite.sourceRect : image.rect());
            painter.restore();
        } else {
            painter.setPen(QPen(colors.color(QPalette::Mid), 1 / scale));
            painter.setBrush(colors.color(QPalette::Button));
            painter.drawRoundedRect(body, 2, 2);
        }
        if (robot.value("controller").toString() == "SPIKE" && sensor.value("type").toString() == "ultrasonic") {
            const auto outputs = robot.value("spike").toObject().value("sensorOutputs").toObject()
                                     .value(QString::number(port - 1)).toArray();
            const double positions[]{-21, -9, 9, 21};
            for (int i = 0; i < std::min(4, int(outputs.size())); ++i) {
                const double level = std::clamp(outputs[i].toDouble() / 100., 0., 1.);
                if (level <= 0) continue;
                QColor color("#f3f7ff"); color.setAlphaF(level);
                painter.setPen(QPen(color, .8 / scale)); painter.setBrush(color);
                painter.drawEllipse(QPointF(-3, positions[i]), 2.8, 2.8);
            }
        }
        if (RobotGeometry::isZMROBO(robot))
            drawZMSensorEffects(painter, robot, sensor, reading, scale, selected && port == selectedSensor);
        else if (!vex || groundSpot) drawSensorEffects(painter, sensor, reading, scale, selected && port == selectedSensor);
        if (port == selectedSensor) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(colors.color(QPalette::Highlight), 1.5 / scale));
            painter.drawPath(SensorGeometry::bodyPath(sensor));
        }
        painter.restore();
        painter.save();
        painter.translate(local);
        painter.rotate(-angle);
        painter.scale(1 / scale, 1 / scale);
        painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
        QString alias = sensor.value("name").toString();
        if (alias.isEmpty())
            alias = robot.value("sensorNames").toObject().value(QString::number(port)).toString();
        {
            const QString portName = vex ? QString::number(port) :
                                     robot.value("controller").toString() == "SPIKE"
                                         ? QString(QChar('A' + port - 1)) : QString("S%1").arg(port);
            const QString caption = painter.fontMetrics().elidedText(
                alias.isEmpty() ? portName : QString("%1 · %2").arg(portName, alias),
                Qt::ElideRight, 180);
            const double labelWidth = painter.fontMetrics().horizontalAdvance(caption) + 10;
            const double bottom = vex ? body.bottom() : body.height() / 2;
            const QRectF label(-labelWidth / 2, bottom * scale + 6, labelWidth, 18);
            painter.setPen(QPen(colors.color(QPalette::Mid), 1));
            painter.setBrush(colors.color(QPalette::Window));
            painter.drawRoundedRect(label, 3, 3);
            painter.setPen(colors.color(QPalette::WindowText));
            painter.drawText(label.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft, caption);
        }
        painter.restore();
    }
    drawMechanism(painter, robot, scale, selectedSensor == -2, colors);
    painter.restore();
    painter.save();
    painter.translate(position + QPointF(0, outerHeight / 2 + 25 / scale));
    painter.scale(1 / scale, 1 / scale);
    const QString name =
        robot.value("name").toString(QStringLiteral("EV3 %1").arg(robot.value("id").toInt() + 1));
    painter.setFont(QFont("Segoe UI", 9, selected ? QFont::DemiBold : QFont::Normal));
    const double width = QFontMetricsF(painter.font()).horizontalAdvance(name) + 18;
    painter.setPen(Qt::NoPen);
    painter.setBrush(colors.color(selected ? QPalette::Highlight : QPalette::Window));
    painter.drawRoundedRect(QRectF(-width / 2, -12, width, 23), 5, 5);
    painter.setPen(colors.color(selected ? QPalette::HighlightedText : QPalette::WindowText));
    painter.drawText(QRectF(-width / 2, -12, width, 23), Qt::AlignCenter, name);
    painter.restore();
}
} // namespace

Canvas::Canvas(World *world, QWidget *parent) : QWidget(parent), m_world(world) {
    setMinimumSize(320, 260);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setObjectName("simulationCanvas");
    connect(world, &World::advanced, this, [this] {
        if (!m_running || !m_lastSimulationRepaint.isValid() || m_lastSimulationRepaint.hasExpired(15)) {
            m_lastSimulationRepaint.start();
            update();
        }
    });
    connect(world, &World::sceneChanged, this, [this] {
        update();
        if (m_autoFit)
            requestFit();
    });
    connect(this, &Canvas::selectionChanged, this, &Canvas::hideProperties);
}

QSize Canvas::sizeHint() const {
    return {900, 620};
}

QPointF Canvas::toWorld(const QPointF &position) const {
    return (position - m_offset) / m_scale;
}

QPointF Canvas::toScreen(const QPointF &position) const {
    return position * m_scale + m_offset;
}

QPointF Canvas::snapped(const QPointF &position) const {
    return m_snap ? QPointF(std::round(position.x() / 100) * 100, std::round(position.y() / 100) * 100)
                  : position;
}

void Canvas::setTool(const QString &tool) {
    hideProperties();
    const QString previous = m_tool;
    m_tool = tool == "pan"             ? "select"
             : tool == "paint"         ? "rect"
             : tool == "ellipse"       ? "circle"
             : tool == "regionRect"    ? "zone"
             : tool == "regionEllipse" ? "zoneEllipse"
                                       : tool;
    m_draw = false;
    m_drag = false;
    m_rotating = false;
    m_startDragRobot = -1;
    if (m_tool == "zone" || m_tool == "zoneEllipse")
        setShowRegions(true);
    setCursor(m_tool == "select" ? Qt::ArrowCursor : Qt::CrossCursor);
    emit statusMessage(
        m_tool == "select"
            ? QStringLiteral("Выделение: перетащи объект. Стрелка — поворот; Ctrl — 45°, Shift — 90°.")
            : QStringLiteral("Нарисуй объект мышью. Escape — вернуться к выделению."));
    update();
    if (m_tool != previous)
        emit toolChanged(m_tool);
    if (m_tool != "select")
        showToolProperties();
}

void Canvas::fitToView() {
    m_autoFit = true;
    // A hidden tab has a provisional size. Fitting it here used to leave the
    // field tiny when the 2D tab was first shown in the full-size workspace.
    if (!isVisible() || this->width() < 100 || this->height() < 100) {
        m_fitted = false;
        return;
    }
    const auto field = fieldBounds(m_world->scene());
    m_scale = fieldFitScale(size(), field);
    m_offset = QRectF(rect()).center() - field.center() * m_scale;
    m_fitted = true;
    update();
    emit zoomChanged(m_scale);
}

void Canvas::requestFit() {
    if (m_fitQueued || !isVisible())
        return;
    m_fitQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_fitQueued = false;
        if (m_autoFit && isVisible())
            fitToView();
    });
}

void Canvas::setGrid(bool enabled) {
    m_grid = enabled;
    update();
}

void Canvas::setSnap(bool enabled) {
    m_snap = enabled;
}

void Canvas::setLocked(bool locked) {
    m_locked = locked;
    m_draw = false;
    update();
}

void Canvas::setRunning(bool running) {
    hideProperties();
    m_rotating = false;
    m_startDragRobot = -1;
    m_running = running;
    m_draw = false;
    m_drag = false;
    update();
}

void Canvas::setShowRegions(bool enabled) {
    if (m_regions == enabled)
        return;
    m_regions = enabled;
    if (!enabled && m_item >= 0) {
        const auto items = m_world->scene().value("items").toArray();
        if (m_item < items.size() && items[m_item].toObject().value("type").toString() == "zone") {
            m_item = -1;
            m_handle = -1;
            m_drag = false;
            emit selectionChanged();
        }
    }
    update();
    emit showRegionsChanged(enabled);
}

void Canvas::setColor(const QColor &color) {
    if (!color.isValid() || color == m_color)
        return;
    m_color = color;
    update();
    emit colorChanged(color);
}

void Canvas::setStrokeWidth(double width) {
    if (!std::isfinite(width))
        return;
    width = std::clamp(width, 1.0, 500.0);
    if (qFuzzyCompare(m_strokeWidth, width))
        return;
    m_strokeWidth = width;
    update();
    emit strokeWidthChanged(width);
}

void Canvas::zoomAt(const QPointF &position, double factor) {
    m_autoFit = false;
    const QPointF anchor = toWorld(position);
    // A fitted large or small field can lie outside the usual manual zoom range.
    const double fit = fieldFitScale(size(), fieldBounds(m_world->scene()));
    m_scale = std::clamp(m_scale * factor, std::min({.025, fit, m_scale}), std::max({8.0, fit, m_scale}));
    m_offset = position - anchor * m_scale;
    update();
    emit zoomChanged(m_scale);
}

void Canvas::zoomIn() {
    zoomAt(rect().center(), 1.2);
}

void Canvas::zoomOut() {
    zoomAt(rect().center(), 1 / 1.2);
}

void Canvas::remember(const QJsonObject &before) {
    if (before == m_world->scene())
        return;
    m_undo.append(before);
    if (m_undo.size() > 80)
        m_undo.removeFirst();
    m_redo.clear();
    emit sceneEdited();
}

void Canvas::applyEdit(const QJsonObject &scene, int movedRobot) {
    QString error;
    if (!m_world->editScene(scene, &error, movedRobot))
        emit statusMessage(error);
    update();
}

void Canvas::undo() {
    if (m_running || m_undo.isEmpty())
        return;
    m_redo.append(m_world->scene());
    applyEdit(m_undo.takeLast());
    emit sceneEdited();
    emit selectionChanged();
}

void Canvas::redo() {
    if (m_running || m_redo.isEmpty())
        return;
    m_undo.append(m_world->scene());
    applyEdit(m_redo.takeLast());
    emit sceneEdited();
    emit selectionChanged();
}

void Canvas::clearHistory() {
    hideProperties();
    m_undo.clear();
    m_redo.clear();
    m_item = -1;
    m_sensor = -1;
    update();
}

void Canvas::setSelectedRobot(int robotId) {
    // A selection on the canvas updates the robot combo box synchronously. Its
    // callback must not discard a sensor that has just been selected here.
    if (m_robot == robotId && m_item < 0) {
        update();
        return;
    }
    m_robot = robotId;
    m_item = -1;
    m_sensor = -1;
    update();
    emit selectedRobotChanged(robotId);
    emit selectionChanged();
}

void Canvas::selectSensor(int robotId, int port) {
    if (port < 1 || port > sensorPortCount(m_world->robotConfig(robotId)))
        return;
    for (const auto &entry : m_world->robotConfig(robotId).value("sensors").toArray()) {
        if (entry.toObject().value("port").toInt() != port)
            continue;
        m_robot = robotId;
        m_item = -1;
        m_sensor = port;
        m_handle = -1;
        m_robotHit = true;
        emit selectedRobotChanged(robotId);
        emit selectionChanged();
        update();
        return;
    }
}

bool Canvas::applyRobotConfiguration(int robotId, const QJsonObject &configuration) {
    if (m_running)
        return false;
    const auto before = m_world->scene();
    auto scene = before;
    auto robots = scene.value("robots").toArray();
    for (int i = 0; i < robots.size(); ++i) {
        if (robots[i].toObject().value("id").toInt() != robotId)
            continue;
        auto replacement = configuration;
        replacement["id"] = robotId;
        const auto existing = robots[i].toObject();
        for (const auto key : {"x", "y", "angle", "startPose"})
            replacement[key] = existing.value(key);
        if (existing == replacement)
            return true;
        robots[i] = replacement;
        scene["robots"] = robots;
        QString error;
        if (!m_world->editScene(scene, &error)) {
            emit statusMessage(error);
            return false;
        }
        remember(before);
        emit selectionChanged();
        update();
        return true;
    }
    return false;
}

void Canvas::applySensorSettings(int robotId, int port, const QJsonObject &settings) {
    if (m_running || port < 1 || port > sensorPortCount(m_world->robotConfig(robotId)))
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto robots = scene.value("robots").toArray();
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != robotId)
            continue;
        auto sensors = robot.value("sensors").toArray();
        for (int j = 0; j < sensors.size(); ++j) {
            auto sensor = sensors[j].toObject();
            if (sensor.value("port").toInt() != port)
                continue;
            for (auto it = settings.begin(); it != settings.end(); ++it)
                if (it.key() != "port" && it.key() != "x" && it.key() != "y" && it.key() != "angle" && it.key() != "platform")
                    sensor[it.key()] = it.value();
            sensors[j] = sensor;
            if (settings.contains("name")) {
                auto names = robot.value("sensorNames").toObject();
                names[QString::number(port)] = sensor.value("name");
                robot["sensorNames"] = names;
            }
            robot["sensors"] = sensors;
            auto profiles = robot.value("sensorPortProfiles").toObject();
            profiles[QString::number(port)] = sensor;
            robot["sensorPortProfiles"] = profiles;
            robots[i] = robot;
            scene["robots"] = robots;
            applyEdit(scene);
            remember(before);
            emit selectionChanged();
            return;
        }
    }
}

void Canvas::applyItemProperties(int itemIndex, const QJsonObject &properties) {
    if (m_running)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto items = scene.value("items").toArray();
    if (itemIndex < 0 || itemIndex >= items.size())
        return;
    auto item = items[itemIndex].toObject();
    if (!movableItem(item))
        return;
    auto nodes = item.value("points").toArray();
    if (!nodes.isEmpty() && (properties.contains("x") || properties.contains("y"))) {
        const auto bounds = pathForItem(item).boundingRect();
        const QPointF delta(properties.value("x").toDouble(bounds.x()) - bounds.x(),
                            properties.value("y").toDouble(bounds.y()) - bounds.y());
        for (int i = 0; i < nodes.size(); ++i) {
            const auto p = point(nodes[i]) + delta;
            nodes[i] = QJsonArray{p.x(), p.y()};
        }
        item["points"] = nodes;
    }
    for (auto it = properties.begin(); it != properties.end(); ++it) {
        if (it.key() == "type" || it.key() == "id" || it.key() == "points")
            continue;
        if (it.value().isDouble() && !std::isfinite(it.value().toDouble()))
            return;
        item[it.key()] = it.value();
    }
    if (properties.contains("color")) {
        const auto color = properties.value("color");
        if (item.contains("fill") && item.value("fill").toString() != "none")
            item["fill"] = color;
        if (item.contains("stroke"))
            item["stroke"] = color;
    }
    const auto type = item.value("type").toString();
    if (properties.contains("strokeWidth") &&
        (type == "line" || FieldGeometry::isCurve(type) ||
         (type == "wall" && (item.contains("x2") || item.contains("points")))))
        item["width"] = properties.value("strokeWidth");
    items[itemIndex] = item;
    scene["items"] = items;
    applyEdit(scene);
    remember(before);
}

void Canvas::hideProperties() {
    if (m_properties)
        m_properties->hide();
}

void Canvas::showSelectionProperties() {
    showProperties(false, m_pressScreen.toPoint() + QPoint(18, 18));
}

void Canvas::showToolProperties() {
    if (m_tool != "select")
        showProperties(true, QPoint(width() - 260, 14));
}

void Canvas::showProperties(bool defaults, const QPoint &position) {
    if (m_running)
        return;
    QJsonObject item;
    if (!defaults) {
        const auto items = m_world->scene().value("items").toArray();
        if (m_item < 0 || m_item >= items.size())
            return;
        item = items[m_item].toObject();
    }
    delete m_properties;
    auto *panel = new QFrame(this);
    m_properties = panel;
    panel->setObjectName("canvasProperties");
    panel->setFrameShape(QFrame::StyledPanel);
    panel->setAutoFillBackground(true);
    panel->setMaximumWidth(250);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(6);
    auto *heading = new QHBoxLayout;
    auto *title =
        new QLabel(defaults ? studio::Localization::text("Параметры") : studio::Localization::text("Свойства объекта"), panel);
    auto font = title->font();
    font.setBold(true);
    title->setFont(font);
    heading->addWidget(title);
    auto *close = new QToolButton(panel);
    close->setText(QStringLiteral("×"));
    close->setToolTip(studio::Localization::text("Закрыть свойства"));
    heading->addWidget(close);
    connect(close, &QToolButton::clicked, panel, &QWidget::hide);
    layout->addLayout(heading);
    auto *content = new QWidget(panel);
    auto *form = new QFormLayout(content);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(5);
    auto *scroll = new QScrollArea(panel);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidgetResizable(true);
    scroll->setWidget(content);
    layout->addWidget(scroll);
    const int index = m_item;
    const bool editable = defaults || movableItem(item);
    const QString type = defaults ? m_tool : item.value("type").toString();
    if (type != "image") {
        auto *color = new QPushButton(panel);
        color->setObjectName(defaults ? "toolColor" : "objectColor");
        const auto current = defaults ? m_color : itemColor(item, "color", itemColor(item, "fill", m_color));
        const auto updateColor = [color](const QColor &value) {
            color->setText(value.name());
            color->setIcon(QIcon());
            QPixmap swatch(16, 16);
            swatch.fill(value);
            color->setIcon(QIcon(swatch));
            color->setProperty("selectedColor", value);
        };
        updateColor(current);
        color->setEnabled(editable);
        form->addRow(studio::Localization::text("Цвет"), color);
        connect(color, &QPushButton::clicked, this, [this, defaults, index, color, updateColor] {
            const auto selected = QColorDialog::getColor(color->property("selectedColor").value<QColor>(),
                                                         this, QStringLiteral("Цвет"));
            if (!selected.isValid())
                return;
            if (defaults)
                setColor(selected);
            else
                applyItemProperties(index, {{"color", selected.name()}});
            updateColor(selected);
        });
    }
    const auto number = [&](const QString &label, const QString &key, double value, double minimum,
                            double maximum, const QString &suffix = QStringLiteral(" мм")) {
        auto *editor = new QDoubleSpinBox(panel);
        editor->setObjectName((defaults ? QStringLiteral("tool") : QStringLiteral("object")) +
                              key.left(1).toUpper() + key.mid(1));
        editor->setRange(minimum, maximum);
        editor->setDecimals(1);
        editor->setSingleStep(1);
        editor->setSuffix(suffix);
        editor->setKeyboardTracking(false);
        editor->setValue(value);
        editor->setEnabled(editable);
        editor->setMinimumWidth(105);
        form->addRow(label, editor);
        connect(editor, &QDoubleSpinBox::editingFinished, this, [this, defaults, index, key, editor] {
            if (defaults)
                setStrokeWidth(editor->value());
            else
                applyItemProperties(index, {{key, editor->value()}});
        });
    };
    const bool linear = type == "line" || FieldGeometry::isCurve(type) ||
                        (type == "wall" && (defaults || item.contains("x2") || item.contains("points")));
    if (linear || item.contains("strokeWidth"))
        number(QStringLiteral("Толщина"), "strokeWidth", defaults ? m_strokeWidth : stroke(item), 1, 500);
    if (!defaults) {
        const auto bounds = pathForItem(item).boundingRect();
        const bool points = !item.value("points").toArray().isEmpty();
        number(QStringLiteral("X"), "x", points ? bounds.x() : item.value("x").toDouble(), -50000, 50000);
        number(QStringLiteral("Y"), "y", points ? bounds.y() : item.value("y").toDouble(), -50000, 50000);
        if (item.contains("x2")) {
            number(QStringLiteral("X конца"), "x2", item.value("x2").toDouble(), -50000, 50000);
            number(QStringLiteral("Y конца"), "y2", item.value("y2").toDouble(), -50000, 50000);
        } else if (item.contains("radius")) {
            number(QStringLiteral("Радиус"), "radius", item.value("radius").toDouble(), 1, 5000);
        } else if (!points) {
            number(QStringLiteral("Ширина"), "width", item.value("width").toDouble(100), 1, 50000);
            number(QStringLiteral("Высота"), "height", item.value("height").toDouble(100), 1, 50000);
        }
        if (type == "zone") {
            auto *name = new QLineEdit(item.value("name").toString(), panel);
            name->setObjectName("objectNameEditor");
            name->setEnabled(editable);
            form->addRow(studio::Localization::text("Название"), name);
            connect(name, &QLineEdit::editingFinished, this,
                    [this, index, name] { applyItemProperties(index, {{"name", name->text()}}); });
        }
    }
    content->adjustSize();
    scroll->setMinimumWidth(std::min(225, content->sizeHint().width() + 18));
    scroll->setFixedHeight(std::min(content->sizeHint().height() + 2, std::max(85, height() - 100)));
    panel->adjustSize();
    panel->move(std::clamp(position.x(), 8, std::max(8, width() - panel->width() - 8)),
                std::clamp(position.y(), 8, std::max(8, height() - panel->height() - 35)));
    panel->show();
    panel->raise();
}

bool Canvas::selectionPose(QPointF *center, double *angle, double *radius) const {
    if (m_item >= 0)
        return false;
    const auto robots = m_world->state().value("robots").toArray();
    for (const auto &value : robots) {
        const auto robot = value.toObject();
        if (robot.value("id").toInt() != m_robot)
            continue;
        const double heading = robot.value("angle").toDouble();
        *center = point(robot);
        *angle = heading;
        const bool car = RobotGeometry::isCar(robot);
        *radius = std::max(robot.value("bodyLength").toDouble(car ? 311.6 : 124) * .65,
                           robot.value("bodyWidth").toDouble(car ? 180 : 164) * .5) +
                  24 / m_scale;
        if (m_sensor >= 0) {
            for (const auto &deviceValue : robot.value("sensors").toArray()) {
                const auto device = deviceValue.toObject();
                if (device.value("port").toInt() == m_sensor) {
                    *center += rotated(point(device), heading);
                    *angle = device.value("angle").toDouble();
                    const auto body = SensorGeometry::bodyRect(device);
                    *radius = std::hypot(body.width(), body.height()) / 2 + 22 / m_scale;
                    return true;
                }
            }
            return false;
        }
        if (m_sensor == -2) {
            const auto mechanism = robot.value("mechanism").toObject();
            if (mechanism.isEmpty())
                return false;
            const QPointF mount(
                mechanism.value("x").toDouble(robot.value("bodyOffsetX").toDouble() +
                                              robot.value("bodyLength").toDouble(car ? 311.6 : 124) / 2),
                mechanism.value("y").toDouble());
            *center += rotated(mount, heading);
            *angle = mechanism.value("angle").toDouble();
            const auto bounds =
                RobotGeometry::path(
                    RobotGeometry::mechanismParts(
                        robot,
                        robot.value("mechanismAngle").toDouble(mechanism.value("initialAngle").toDouble())))
                    .boundingRect();
            *radius = std::max({length(bounds.topLeft() - mount), length(bounds.topRight() - mount),
                                length(bounds.bottomLeft() - mount), length(bounds.bottomRight() - mount)}) +
                      22 / m_scale;
        }
        return true;
    }
    return false;
}

QPointF Canvas::rotationHandlePosition() const {
    QPointF center;
    double angle = 0, radius = 0;
    if (!selectionPose(&center, &angle, &radius))
        return QPointF(-1000, -1000);
    if (m_sensor != -1) {
        for (const auto &value : m_world->state().value("robots").toArray()) {
            const auto robot = value.toObject();
            if (robot.value("id").toInt() == m_robot) {
                angle += robot.value("angle").toDouble();
                break;
            }
        }
    }
    return toScreen(center + rotated(QPointF(radius, 0), angle));
}

static QJsonObject startPoseOf(const QJsonObject &robot) {
    if (const auto start = robot.value("startPose").toObject(); !start.isEmpty()) return start;
    return {{"x", robot.value("x")}, {"y", robot.value("y")}, {"angle", robot.value("angle")}};
}

static QJsonObject sceneWithRobotPose(QJsonObject scene, int id, const QPointF &position, double heading) {
    auto robots = scene.value("robots").toArray();
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != id) continue;
        robot["startPose"] = startPoseOf(robot);
        robot["x"] = position.x();
        robot["y"] = position.y();
        robot["angle"] = heading;
        robots[i] = robot;
        scene["robots"] = robots;
        break;
    }
    return scene;
}

static double startArrowLength(const QJsonObject &robot, double scale) {
    const double bodyLength = robot.value("bodyLength").toDouble(124);
    const double nose = robot.value("bodyOffsetX").toDouble() + bodyLength / 2;
    double front = nose;
    for (const auto &value : robot.value("sensors").toArray()) {
        const auto sensor = value.toObject();
        const auto center = point(sensor);
        const auto bounds = QTransform().translate(center.x(), center.y()).rotate(SensorGeometry::mountAngle(sensor))
                                .map(SensorGeometry::bodyPath(sensor)).boundingRect();
        if (bounds.top() <= 0 && bounds.bottom() >= 0 && bounds.right() <= nose + bodyLength)
            front = std::max(front, bounds.right());
    }
    return std::max(18., front * scale + (front > nose ? 18 : 10));
}

static constexpr double startCrossRadius = 9;

void Canvas::drawStarts(QPainter &painter, const QJsonObject &scene) const {
    painter.save();
    for (const auto &value : scene.value("robots").toArray()) {
        const auto robot = value.toObject();
        const int id = robot.value("id").toInt();
        const auto pose = id == m_startDragRobot ? m_startDragPreview : startPoseOf(robot);
        const auto direction = pose.value("angle").toDouble();
        const auto center = toScreen(point(pose));
        if (!rect().adjusted(-12, -12, 12, 12).contains(center.toPoint())) continue;
        const double tip = startArrowLength(robot, m_scale);
        const QColor color = QColor::fromHsv(int((qint64(id) * 137 + 353) % 360 + 360) % 360, 230, 205);
        painter.save();
        painter.translate(center);
        painter.rotate(direction);
        const QLineF arms[]{QLineF(-startCrossRadius, 0, tip, 0),
                            QLineF(0, -startCrossRadius, 0, startCrossRadius)};
        painter.setPen(QPen(Qt::white, 3.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLines(arms, 2);
        painter.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap));
        painter.drawLines(arms, 2);
        painter.setBrush(color);
        painter.drawPolygon(QPolygonF{QPointF(tip, 0), QPointF(tip - 7, -4), QPointF(tip - 7, 4)});
        painter.restore();
    }
    painter.restore();
}

bool Canvas::pickStart(const QPointF &screen) {
    const auto robots = m_before.value("robots").toArray();
    for (int i = robots.size() - 1; i >= 0; --i) {
        const auto robot = robots[i].toObject();
        const auto pose = startPoseOf(robot);
        const QPointF relative = rotated(screen - toScreen(point(pose)), -pose.value("angle").toDouble());
        const double tip = startArrowLength(robot, m_scale);
        const bool arrow = length(relative - QPointF(tip - 3, 0)) <= 10;
        const double x = std::abs(relative.x()), y = std::abs(relative.y());
        const bool cross = (x <= startCrossRadius + 4 && y <= 6) ||
                           (y <= startCrossRadius + 4 && x <= 6) ||
                           (relative.x() >= 0 && relative.x() < tip - 10 && y <= 6);
        if (!arrow && !cross) continue;
        const int id = robot.value("id").toInt();
        setSelectedRobot(id);
        m_sensor = -1;
        m_startDragRobot = id;
        m_startDragRotate = arrow;
        m_startDragPose = m_startDragPreview = pose;
        setCursor(Qt::ClosedHandCursor);
        return true;
    }
    return false;
}

void Canvas::setSelectionAngle(QJsonObject &scene, double angle, const QPointF &center) const {
    auto robots = scene.value("robots").toArray();
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != m_robot)
            continue;
        angle = std::remainder(angle, 360.0);
        if (m_sensor >= 0) {
            auto devices = robot.value("sensors").toArray();
            for (int j = 0; j < devices.size(); ++j) {
                auto device = devices[j].toObject();
                if (device.value("port").toInt() == m_sensor) {
                    device["angle"] = angle;
                    devices[j] = device;
                }
            }
            robot["sensors"] = devices;
        } else if (m_sensor == -2) {
            auto mechanism = robot.value("mechanism").toObject();
            mechanism["angle"] = angle;
            robot["mechanism"] = mechanism;
        } else {
            robot["startPose"] = startPoseOf(robot);
            robot["x"] = center.x();
            robot["y"] = center.y();
            robot["angle"] = angle;
        }
        robots[i] = robot;
        scene["robots"] = robots;
        return;
    }
}

void Canvas::installSensor(int robotId, int port, const QString &requestedType) {
    const auto configuration = m_world->robotConfig(robotId);
    if (m_running || port < 1 || port > sensorPortCount(configuration))
        return;
    const QString type = requestedType.toLower();
    const bool remove = type.isEmpty() || type == "none";
    QStringList supported{"color",     "light",          "nxt_light", "ultrasonic", "sonar",  "touch",
                                "nxt_touch", "nxt_sound",      "gyro",      "ir",         "energy", "i2c",
                                "nxt_color", "nxt_ultrasonic", "nxt_i2c",   "irseeker",   "compass"};
    if (ZMRobotData::isZM(configuration) || configuration.value("controller").toString() == "NXT" ||
        configuration.value("controller").toString() == "SPIKE") {
        supported.clear();
        for (const auto &entry : SensorCatalog::forRobot(configuration)) supported << entry.id;
    }
    if (!remove && !supported.contains(type))
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto robots = scene.value("robots").toArray();
    bool found = false;
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != robotId)
            continue;
        auto sensors = robot.value("sensors").toArray();
        QJsonObject device{
            {"port", port},
            {"type", type},
            {"x", robot.value("bodyOffsetX").toDouble() + robot.value("bodyLength").toDouble(160) / 2 + 70},
            {"y", (port - 2.5) * 45},
            {"angle", 0}};
        auto profiles = robot.value("sensorPortProfiles").toObject();
        if (!profiles.value(QString::number(port)).toObject().isEmpty()) {
            device = profiles.value(QString::number(port)).toObject();
            device["port"] = port;
            device["type"] = type;
        }
        const QString alias = robot.value("sensorNames").toObject().value(QString::number(port)).toString();
        if (!alias.isEmpty())
            device["name"] = alias;
        int deviceIndex = -1;
        for (int j = 0; j < sensors.size(); ++j)
            if (sensors[j].toObject().value("port").toInt() == port) {
                deviceIndex = j;
                device = sensors[j].toObject();
                if (!remove)
                    device["type"] = type;
                break;
            }
        if (device.value("name").toString().isEmpty() && !alias.isEmpty())
            device["name"] = alias;
        device["platform"] = robot.value("platform").toString("ev3");
        device["controller"] = robot.value("controller").toString("EV3");
        if (deviceIndex >= 0 || !remove)
            profiles[QString::number(port)] = device;
        robot["sensorPortProfiles"] = profiles;
        if (remove && deviceIndex >= 0)
            sensors.removeAt(deviceIndex);
        else if (!remove) {
            if (deviceIndex < 0)
                sensors.append(device);
            else
                sensors[deviceIndex] = device;
        }
        robot["sensors"] = sensors;
        robots[i] = robot;
        found = true;
        break;
    }
    if (!found)
        return;
    scene["robots"] = robots;
    applyEdit(scene);
    remember(before);
    m_robot = robotId;
    m_item = -1;
    m_sensor = remove ? -1 : port;
    setTool("select");
    emit selectedRobotChanged(robotId);
    emit selectionChanged();
}

void Canvas::installMotor(int robotId, const QString &requestedPort, const QString &requestedType) {
    const QString port = requestedPort.toUpper(), type = requestedType.toLower();
    const bool remove = type.isEmpty() || type == "none";
    const auto configuration = m_world->robotConfig(robotId);
    const bool zm = ZMRobotData::isZM(configuration);
    const QStringList zmTypes{"standard", "sport", "be-3570", "be-9523", "be-3571", "be-3578", "be-3579", "be-3568a", "be-3568b", "be-3569a", "be-3569b", "be-9520", "be-9524", "be-9519", "be-2115"};
    if (m_running || port.size() != 1 || port.at(0) < 'A' ||
        port.at(0).unicode() - 'A' >= motorPortCount(configuration) ||
        (!remove && (zm ? !zmTypes.contains(type) : type != "large" && type != "medium")))
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto robots = scene.value("robots").toArray();
    bool found = false;
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != robotId)
            continue;
        auto devices = robot.value("motorDevices").toArray();
        const QString role = robot.value("leftPort").toString() == port    ? "left"
                             : robot.value("rightPort").toString() == port ? "right"
                                                                           : "aux";
        const double side = role == "left" ? -1 : role == "right" ? 1 : 0;
        QJsonObject device{{"port", port},
                           {"type", type},
                           {"role", role},
                           {"x", side == 0 ? robot.value("bodyOffsetX").toDouble() -
                                                 robot.value("bodyLength").toDouble(160) / 2 - 65
                                           : 0},
                           {"y", side == 0 ? (port.at(0).unicode() - 'A' - 1.5) * 42
                                           : side * (robot.value("track").toDouble(120) / 2 + 38)},
                           {"angle", 0}};
        device["reverse"] = role == "left"    ? robot.value("reverseLeft").toBool()
                            : role == "right" ? robot.value("reverseRight").toBool()
                                              : false;
        int deviceIndex = -1;
        for (int j = 0; j < devices.size(); ++j)
            if (devices[j].toObject().value("port").toString() == port) {
                deviceIndex = j;
                device = devices[j].toObject();
                device["type"] = type;
                break;
            }
        auto types = robot.value("motorTypes").toObject();
        if (!remove) {
            if (deviceIndex < 0)
                devices.append(device);
            else
                devices[deviceIndex] = device;
            types[port] = type;
        } else {
            if (deviceIndex >= 0)
                devices.removeAt(deviceIndex);
            types[port] = "none";
        }
        robot["motorDevices"] = devices;
        robot["motorTypes"] = types;
        robots[i] = robot;
        found = true;
        break;
    }
    if (!found)
        return;
    scene["robots"] = robots;
    applyEdit(scene);
    remember(before);
    m_robot = robotId;
    m_item = -1;
    m_sensor = -1;
    setTool("select");
    emit selectedRobotChanged(robotId);
    emit selectionChanged();
}

bool Canvas::movableItem(const QJsonObject &item) const {
    return !m_running &&
           (!m_locked || item.value("type").toString() == "can" || item.value("type").toString() == "ball");
}

QJsonObject Canvas::makeItem(const QPointF &from, const QPointF &to) const {
    QJsonObject item{{"type", m_tool}, {"x", from.x()}, {"y", from.y()}, {"color", m_color.name()}};
    const QRectF bounds = QRectF(from, to).normalized();
    if (m_tool == "line" || m_tool == "wall" || FieldGeometry::isCurve(m_tool)) {
        item["x2"] = to.x();
        item["y2"] = to.y();
        item["width"] = m_strokeWidth;
        if (m_tool == "curvedWall") item["strokeWidth"] = m_strokeWidth;
        if (FieldGeometry::isCurve(m_tool)) {
            const QPointF delta = to - from;
            const QPointF normal(-delta.y() * .35, delta.x() * .35);
            const QPointF c1 = from + delta / 3 + normal, c2 = from + delta * 2 / 3 - normal;
            item["cx1"] = c1.x();
            item["cy1"] = c1.y();
            item["cx2"] = c2.x();
            item["cy2"] = c2.y();
        }
    } else if (m_tool == "can" || m_tool == "ball") {
        item["radius"] = m_tool == "can" ? 33 : 34;
        if (m_tool == "ball") {
            item["profile"] = "tennis";
            item["ballType"] = "tennis";
        }
    } else {
        item["x"] = bounds.x();
        item["y"] = bounds.y();
        item["width"] = std::max(bounds.width(), 10.0);
        item["height"] = std::max(bounds.height(), 10.0);
        if (m_tool == "zone" || m_tool == "zoneEllipse") {
            item["type"] = "zone";
            item["name"] = QStringLiteral("Зона");
            item["kind"] = m_tool == "zoneEllipse" ? "ellipse" : "rectangle";
        }
    }
    return item;
}

void Canvas::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing |
                           QPainter::SmoothPixmapTransform);
    painter.fillRect(rect(), palette().color(QPalette::Window));
    const auto scene = m_world->scene(), state = m_world->state();
    const auto field = fieldBounds(scene);
    painter.save();
    painter.translate(m_offset);
    painter.scale(m_scale, m_scale);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 55));
    painter.drawRoundedRect(field.adjusted(8 / m_scale, 8 / m_scale, 8 / m_scale, 8 / m_scale), 4 / m_scale,
                            4 / m_scale);
    painter.fillRect(field, itemColor(scene, "backgroundColor", Qt::white));
    painter.save();
    painter.setClipRect(field);
    const QString imageData = scene.value("backgroundImage").toString();
    if (!imageData.isEmpty()) {
        const QPixmap background = imagePixmap(imageData);
        if (!background.isNull())
            painter.drawPixmap(field, background, background.rect());
    }
    if (m_grid) {
        const double spacing = m_scale < .1 ? 500 : m_scale < .22 ? 200 : 100;
        painter.setPen(QPen(QColor("#e8edf1"), .7 / m_scale));
        for (double x = std::floor(field.left() / spacing) * spacing; x < field.right(); x += spacing)
            painter.drawLine(QPointF(x, field.top()), QPointF(x, field.bottom()));
        for (double y = std::floor(field.top() / spacing) * spacing; y < field.bottom(); y += spacing)
            painter.drawLine(QPointF(field.left(), y), QPointF(field.right(), y));
    }
    const auto items =
        state.value("items").isArray() ? state.value("items").toArray() : scene.value("items").toArray();
    if(scene["id"].toString()=="coordinateGrid" || scene["fieldProfile"].toObject()["id"].toString()=="coordinateGrid") {
        painter.save();
        QFont label=painter.font();label.setPixelSize(76);label.setBold(true);
        painter.setFont(label);painter.setPen(QColor("#263e52"));
        for(int i=0;i<9;++i){
            const int pos=300+360*i;
            painter.drawText(QRectF(pos-50,10,100,100),Qt::AlignCenter,QString::number(i));
            painter.drawText(QRectF(10,pos-50,100,100),Qt::AlignCenter,QString::number(i));
        }
        painter.restore();
    }
    const auto &dirt = m_world->fieldDirtImage();
    QVector<int> raisedItems;
    for (int i = 0; i < items.size(); ++i) {
        const auto item = items[i].toObject();
        if (item.value("inactive").toBool()) continue;
        const auto type = item.value("type").toString();
        if (!dirt.isNull() && (type == "wall" || type == "curvedWall" || type == "can" || type == "ball" ||
                              type == "zone" || item.value("solid").toBool() || item.value("guide").toBool()))
            raisedItems.append(i);
        else
            drawItem(painter, item, m_scale, i == m_item, m_regions);
    }
    if (!dirt.isNull()) {
        painter.drawImage(field, dirt);
        for (const int index : raisedItems)
            drawItem(painter, items[index].toObject(), m_scale, index == m_item, m_regions);
    }
    if (m_draw) {
        painter.setOpacity(.65);
        drawItem(painter, makeItem(m_pressWorld, m_currentWorld), m_scale, true, true);
        painter.setOpacity(1);
    }
    const auto robots =
        state.value("robots").isArray() ? state.value("robots").toArray() : scene.value("robots").toArray();
    painter.save();
    painter.resetTransform();
    drawStarts(painter, scene);
    painter.restore();
    for (const auto &robot : robots)
        drawRobot(painter, robot.toObject(), m_scale,
                  robot.toObject().value("id").toInt() == m_robot && m_item < 0,
                  robot.toObject().value("id").toInt() == m_robot ? m_sensor : -1, palette());
    painter.restore();
    painter.setPen(QPen(QColor("#748094"), 1 / m_scale));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(field);
    painter.restore();
    if (m_tool == "select" && !m_running && m_item < 0) {
        QPointF center;
        double angle = 0, radius = 0;
        if (selectionPose(&center, &angle, &radius)) {
            painter.save();
            painter.translate(rotationHandlePosition());
            painter.setPen(QPen(QColor("#218df0"), 2));
            painter.setBrush(QColor("#eef7ff"));
            painter.drawEllipse(QPointF(), 12, 12);
            painter.setBrush(Qt::NoBrush);
            painter.drawArc(QRectF(-7, -7, 14, 14), 35 * 16, 285 * 16);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor("#218df0"));
            QPolygonF arrow;
            arrow << QPointF(7, -7) << QPointF(8, 0) << QPointF(1, -4);
            painter.drawPolygon(arrow);
            painter.restore();
        }
    }
    // Choose a round distance that keeps the scale readable at any zoom.
    double scaleLength = 1;
    for (const double distance : {10000., 5000., 2000., 1000., 500., 200., 100., 50., 20., 10., 5., 2.}) {
        if (distance * m_scale <= 100) {
            scaleLength = distance;
            break;
        }
    }
    const double barWidth = scaleLength * m_scale;
    const QPointF bar(22, this->height() - 20);
    const auto scaleLabel = QStringLiteral("%1 см").arg(scaleLength / 10);
    painter.setFont(QFont("Segoe UI", 8));
    const double readoutWidth = std::max(barWidth, double(painter.fontMetrics().horizontalAdvance(scaleLabel)));
    auto barBackground = palette().color(QPalette::Window);
    barBackground.setAlpha(240);
    painter.setPen(Qt::NoPen);
    painter.setBrush(barBackground);
    painter.drawRoundedRect(QRectF(bar.x() - 8, bar.y() - 26, readoutWidth + 16, 35), 3, 3);
    painter.setPen(QPen(palette().color(QPalette::WindowText), 1.5));
    painter.drawLine(bar, bar + QPointF(barWidth, 0));
    painter.drawLine(bar + QPointF(0, -4), bar + QPointF(0, 4));
    painter.drawLine(bar + QPointF(barWidth, -4), bar + QPointF(barWidth, 4));
    painter.drawText(QPointF(bar.x(), bar.y() - 8), scaleLabel);
    painter.setPen(palette().color(QPalette::Disabled, QPalette::WindowText));
    painter.drawText(
        QRectF(150, this->height() - 26, this->width() - 165, 18), Qt::AlignRight | Qt::AlignVCenter,
        m_running  ? QStringLiteral("Программа выполняется")
        : m_locked ? QStringLiteral("Поле заблокировано · объекты и роботы доступны")
                   : QStringLiteral("Крестик: старт · стрелка: поворот · Ctrl 45° · Shift 90°"));
}

void Canvas::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    if (m_autoFit)
        requestFit();
}

void Canvas::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (!m_fitted || m_autoFit)
        requestFit();
}

void Canvas::pick(const QPointF &position) {
    m_item = -1;
    m_sensor = -1;
    m_handle = -1;
    m_robotHit = false;
    const auto state = m_world->state();
    const auto robots = state.value("robots").toArray();
    for (int i = robots.size() - 1; i >= 0; --i) {
        const auto robot = robots[i].toObject();
        const QPointF local = rotated(position - point(robot), -robot.value("angle").toDouble());
        const auto sensors = robot.value("sensors").toArray();
        int nearestPort = -1;
        double nearest = std::numeric_limits<double>::max();
        for (const auto &sensorValue : sensors) {
            const auto sensor = sensorValue.toObject();
            const auto relative = rotated(local - point(sensor), -SensorGeometry::mountAngle(sensor));
            const auto body = SensorGeometry::bodyPath(sensor);
            QPainterPathStroker border;
            border.setWidth(10 / m_scale);
            const double anchorDistance = length(relative);
            if ((body.contains(relative) || border.createStroke(body).contains(relative) ||
                 anchorDistance <= 14 / m_scale) &&
                anchorDistance < nearest) {
                nearest = anchorDistance;
                nearestPort = sensor.value("port").toInt();
            }
        }
        if (nearestPort > 0) {
            m_robot = robot.value("id").toInt();
            m_sensor = nearestPort;
            m_robotHit = true;
            emit selectedRobotChanged(m_robot);
            emit selectionChanged();
            update();
            return;
        }
        const auto mechanism = robot.value("mechanism").toObject();
        if (!mechanism.isEmpty()) {
            const auto path = RobotGeometry::path(RobotGeometry::mechanismParts(
                robot, robot.value("mechanismAngle").toDouble(mechanism.value("initialAngle").toDouble()),
                robot.value("unoLiftAngle").toDouble()));
            QPainterPathStroker border;
            border.setWidth(10 / m_scale);
            if (path.contains(local) || border.createStroke(path).contains(local)) {
                m_robot = robot.value("id").toInt();
                m_sensor = -2;
                m_robotHit = true;
                emit selectedRobotChanged(m_robot);
                emit selectionChanged();
                update();
                return;
            }
        }
        const auto body = RobotGeometry::path(RobotGeometry::chassisParts(
            robot, robot.value("car").toObject().value("steering").toDouble()));
        if (body.contains(local)) {
            m_robot = robot.value("id").toInt();
            m_robotHit = true;
            emit selectedRobotChanged(m_robot);
            emit selectionChanged();
            update();
            return;
        }
    }
    const auto items = m_world->scene().value("items").toArray();
    for (int i = items.size() - 1; i >= 0; --i) {
        const auto item = items[i].toObject();
        if (item.value("type").toString() == "zone" && !m_regions)
            continue;
        const auto nodes = handles(item);
        for (int j = 0; j < nodes.size(); ++j)
            if (length(position - nodes[j]) < 8 / m_scale) {
                m_item = i;
                m_handle = j;
                emit selectionChanged();
                update();
                return;
            }
        QPainterPath shape = item["type"] == "curvedWall"
                                 ? FieldGeometry::curvedWallSolid(item) : pathForItem(item);
        QPainterPathStroker stroker;
        stroker.setWidth(item["type"] == "curvedWall" ? 8 / m_scale
                                                     : std::max(stroke(item), 8 / m_scale));
        if (shape.contains(position) || stroker.createStroke(shape).contains(position)) {
            m_item = i;
            emit selectionChanged();
            update();
            return;
        }
    }
    emit selectionChanged();
    update();
}

void Canvas::mousePressEvent(QMouseEvent *event) {
    hideProperties();
    setFocus(Qt::MouseFocusReason);
    m_pressScreen = m_lastScreen = mousePosition(event);
    m_pressWorld = m_currentWorld = snapped(toWorld(m_pressScreen));
    if (event->button() == Qt::MiddleButton || event->button() == Qt::RightButton ||
        (event->button() == Qt::LeftButton && (event->modifiers() & Qt::AltModifier))) {
        m_pan = true;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || m_running)
        return;
    m_before = m_world->scene();
    if (m_tool == "select") {
        QPointF center;
        double angle = 0, radius = 0;
        if (selectionPose(&center, &angle, &radius) &&
            length(mousePosition(event) - rotationHandlePosition()) <= 14) {
            m_rotating = true;
            m_rotationCenter = center;
            m_rotationStartAngle = angle;
            const QPointF offset = toWorld(mousePosition(event)) - center;
            m_rotationStartPointer = qRadiansToDegrees(std::atan2(offset.y(), offset.x()));
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        pick(toWorld(mousePosition(event)));
        if (!m_robotHit && pickStart(m_pressScreen)) {
            event->accept();
            return;
        }
        if (m_robotHit) {
            const auto pose = m_world->snapshot(m_robot);
            m_robotDragOrigin = point(pose);
            m_robotDragHeading = pose.value("angle").toDouble();
        }
        const auto items = m_before.value("items").toArray();
        if (m_item >= 0 && m_item < items.size())
            m_drag = movableItem(items[m_item].toObject());
        else
            m_drag = m_robotHit;
    } else if (!m_locked) {
        m_draw = true;
        if (m_tool == "can" || m_tool == "ball") {
            auto scene = m_before;
            auto items = scene.value("items").toArray();
            items.append(makeItem(m_pressWorld, m_pressWorld));
            scene["items"] = items;
            applyEdit(scene);
            remember(m_before);
            m_item = items.size() - 1;
            m_sensor = -1;
            m_draw = false;
            emit selectionChanged();
        }
    }
    update();
}

void Canvas::mouseMoveEvent(QMouseEvent *event) {
    const QPointF screen = mousePosition(event);
    const QPointF position = toWorld(screen);
    emit cursorPositionChanged(position.x(), position.y());
    if (m_pan) {
        m_autoFit = false;
        m_offset += screen - m_lastScreen;
        m_lastScreen = screen;
        update();
        return;
    }
    if (m_startDragRobot >= 0 && !m_running && (event->buttons() & Qt::LeftButton)) {
        const auto origin = point(m_startDragPose);
        if (m_startDragRotate) {
            const auto start = toWorld(m_pressScreen) - origin, now = position - origin;
            double angle = m_startDragPose.value("angle").toDouble() +
                qRadiansToDegrees(std::atan2(now.y(), now.x()) - std::atan2(start.y(), start.x()));
            const double step = event->modifiers() & Qt::ShiftModifier ? 90. :
                                event->modifiers() & Qt::ControlModifier ? 45. : 0.;
            if (step > 0) angle = std::round(angle / step) * step;
            m_startDragPreview["angle"] = std::remainder(angle, 360.);
        } else {
            const auto field = fieldBounds(m_before);
            const auto target = origin + snapped(position) - m_pressWorld;
            m_startDragPreview["x"] = std::clamp(target.x(), field.left(), field.right());
            m_startDragPreview["y"] = std::clamp(target.y(), field.top(), field.bottom());
        }
        update();
        return;
    }
    if (!m_drag && !m_draw && !m_rotating && m_tool == "select" && !m_running)
        setCursor(length(screen - rotationHandlePosition()) <= 14 ? Qt::OpenHandCursor : Qt::ArrowCursor);
    m_currentWorld = snapped(position);
    if (m_rotating && !m_running && (event->buttons() & Qt::LeftButton)) {
        const QPointF offset = position - m_rotationCenter;
        const double pointer = qRadiansToDegrees(std::atan2(offset.y(), offset.x()));
        double angle = m_rotationStartAngle + std::remainder(pointer - m_rotationStartPointer, 360.0);
        const double step = event->modifiers() & Qt::ShiftModifier     ? 90.0
                            : event->modifiers() & Qt::ControlModifier ? 45.0
                                                                       : 0.0;
        if (step > 0)
            angle = std::round(angle / step) * step;
        auto scene = m_before;
        setSelectionAngle(scene, angle, m_rotationCenter);
        applyEdit(scene, m_sensor == -1 ? m_robot : -1);
        return;
    }
    if (m_draw) {
        update();
        return;
    }
    if (!m_drag || !(event->buttons() & Qt::LeftButton) || m_running)
        return;
    const QPointF delta = snapped(position) - m_pressWorld;
    auto scene = m_before;
    if (m_item >= 0) {
        auto items = scene.value("items").toArray();
        if (m_item >= items.size())
            return;
        auto item = items[m_item].toObject();
        auto points = item.value("points").toArray();
        if (!points.isEmpty()) {
            for (int i = 0; i < points.size(); ++i)
                if (m_handle < 0 || m_handle == i) {
                    const QPointF p = m_handle < 0 ? point(points[i]) + delta : m_currentWorld;
                    points[i] = QJsonArray{p.x(), p.y()};
                }
            item["points"] = points;
        } else if (m_handle >= 0) {
            const auto type = item.value("type").toString();
            if (type == "line" || (type == "wall" && item.contains("x2")) || FieldGeometry::isCurve(type)) {
                const char *xs[] = {"x", "x2", "cx1", "cx2"};
                const char *ys[] = {"y", "y2", "cy1", "cy2"};
                item[xs[m_handle]] = m_currentWorld.x();
                item[ys[m_handle]] = m_currentWorld.y();
            } else {
                const QRectF rect = itemRect(item);
                const QRectF resized = (m_handle == 0 ? QRectF(m_currentWorld, rect.bottomRight())
                                                      : QRectF(rect.topLeft(), m_currentWorld))
                                           .normalized();
                item["x"] = resized.x();
                item["y"] = resized.y();
                item["width"] = std::max(10.0, resized.width());
                item["height"] = std::max(10.0, resized.height());
            }
        } else {
            item["x"] = item.value("x").toDouble() + delta.x();
            item["y"] = item.value("y").toDouble() + delta.y();
            for (const auto &pair :
                 {std::make_pair("x2", "y2"), std::make_pair("cx1", "cy1"), std::make_pair("cx2", "cy2")})
                if (item.contains(pair.first)) {
                    item[pair.first] = item.value(pair.first).toDouble() + delta.x();
                    item[pair.second] = item.value(pair.second).toDouble() + delta.y();
                }
        }
        items[m_item] = item;
        scene["items"] = items;
    } else {
        auto robots = scene.value("robots").toArray();
        for (int i = 0; i < robots.size(); ++i) {
            auto robot = robots[i].toObject();
            if (robot.value("id").toInt() != m_robot)
                continue;
            if (m_sensor == -2) {
                auto mechanism = robot.value("mechanism").toObject();
                const QPointF localDelta = rotated(delta, -m_robotDragHeading);
                mechanism["x"] = mechanism.value("x").toDouble(robot.value("bodyOffsetX").toDouble() +
                                                robot.value("bodyLength").toDouble(124) / 2) +
                                 localDelta.x();
                mechanism["y"] = mechanism.value("y").toDouble() + localDelta.y();
                robot["mechanism"] = mechanism;
            } else if (m_sensor >= 0) {
                auto sensors = robot.value("sensors").toArray();
                const QPointF localDelta = rotated(delta, -m_robotDragHeading);
                for (int j = 0; j < sensors.size(); ++j) {
                    auto sensor = sensors[j].toObject();
                    if (sensor.value("port").toInt() == m_sensor) {
                        sensor["x"] = sensor.value("x").toDouble() + localDelta.x();
                        sensor["y"] = sensor.value("y").toDouble() + localDelta.y();
                        sensors[j] = sensor;
                    }
                }
                robot["sensors"] = sensors;
            } else {
                robot["startPose"] = startPoseOf(robot);
                const double left = scene.value("fieldOriginX").toDouble(),
                             top = scene.value("fieldOriginY").toDouble();
                robot["x"] = std::clamp(m_robotDragOrigin.x() + delta.x(), left,
                                        left + scene.value("width").toDouble(2400));
                robot["y"] = std::clamp(m_robotDragOrigin.y() + delta.y(), top,
                                        top + scene.value("height").toDouble(1600));
                robot["angle"] = m_robotDragHeading;
            }
            robots[i] = robot;
            break;
        }
        scene["robots"] = robots;
    }
    applyEdit(scene, m_item < 0 && m_sensor == -1 ? m_robot : -1);
}

void Canvas::mouseReleaseEvent(QMouseEvent *event) {
    const bool wasPan = m_pan;
    m_pan = false;
    setCursor(m_tool == "select" ? Qt::ArrowCursor : Qt::CrossCursor);
    if (wasPan) {
        event->accept();
        return;
    }
    if (m_startDragRobot >= 0 && event->button() == Qt::LeftButton) {
        const int id = m_startDragRobot;
        m_startDragRobot = -1;
        if (m_startDragPose != m_startDragPreview &&
            m_world->setRobotStart(id, point(m_startDragPreview), m_startDragPreview.value("angle").toDouble()))
            remember(m_before);
        update();
        event->accept();
        return;
    }
    if (m_rotating && event->button() == Qt::LeftButton) {
        m_rotating = false;
        if (m_before != m_world->scene())
            remember(m_sensor == -1 ? sceneWithRobotPose(m_before, m_robot, m_rotationCenter, m_rotationStartAngle)
                                    : m_before);
        emit selectionChanged();
    }
    if (m_drag) {
        m_drag = false;
        if (m_before != m_world->scene())
            remember(m_item < 0 && m_sensor == -1 ? sceneWithRobotPose(m_before, m_robot, m_robotDragOrigin,
                                                                      m_robotDragHeading)
                                                   : m_before);
        emit selectionChanged();
    }
    if (m_draw && event->button() == Qt::LeftButton) {
        m_draw = false;
        if (length(m_currentWorld - m_pressWorld) > 4 / m_scale) {
            auto scene = m_before;
            auto items = scene.value("items").toArray();
            items.append(makeItem(m_pressWorld, m_currentWorld));
            scene["items"] = items;
            applyEdit(scene);
            remember(m_before);
            m_item = items.size() - 1;
            m_sensor = -1;
            emit selectionChanged();
        }
    }
    if (event->button() == Qt::LeftButton && !m_running && length(mousePosition(event) - m_pressScreen) < 4) {
        if (m_sensor > 0 && m_item < 0)
            emit sensorSettingsRequested(m_robot, m_sensor, mapToGlobal(mousePosition(event).toPoint()));
        else if (m_item >= 0)
            showSelectionProperties();
    }
    update();
}

void Canvas::wheelEvent(QWheelEvent *event) {
    if (event->modifiers() & Qt::ControlModifier) {
        zoomAt(wheelPosition(event), std::pow(1.0015, event->angleDelta().y()));
        event->accept();
    } else
        event->ignore();
}

void Canvas::deleteSelection() {
    if (m_running)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    if (m_item >= 0) {
        auto items = scene.value("items").toArray();
        if (m_item < items.size() && movableItem(items[m_item].toObject())) {
            items.removeAt(m_item);
            scene["items"] = items;
            m_item = -1;
        }
    } else if (m_sensor == -2) {
        auto robots = scene.value("robots").toArray();
        for (int i = 0; i < robots.size(); ++i) {
            auto robot = robots[i].toObject();
            if (robot.value("id").toInt() == m_robot) {
                robot.remove("mechanism");
                robots[i] = robot;
                break;
            }
        }
        scene["robots"] = robots;
        m_sensor = -1;
    } else if (m_sensor >= 0) {
        auto robots = scene.value("robots").toArray();
        for (int i = 0; i < robots.size(); ++i) {
            auto robot = robots[i].toObject();
            if (robot.value("id").toInt() != m_robot)
                continue;
            auto sensors = robot.value("sensors").toArray();
            for (int j = sensors.size() - 1; j >= 0; --j)
                if (sensors[j].toObject().value("port").toInt() == m_sensor) {
                    auto profiles = robot.value("sensorPortProfiles").toObject();
                    profiles[QString::number(m_sensor)] = sensors[j];
                    robot["sensorPortProfiles"] = profiles;
                    sensors.removeAt(j);
                }
            robot["sensors"] = sensors;
            robots[i] = robot;
            break;
        }
        scene["robots"] = robots;
        m_sensor = -1;
    }
    if (before != scene) {
        applyEdit(scene);
        remember(before);
        emit selectionChanged();
    }
}

void Canvas::duplicateSelection() {
    if (m_running || m_item < 0)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto items = scene.value("items").toArray();
    if (m_item >= items.size() || !movableItem(items[m_item].toObject()))
        return;
    auto item = items[m_item].toObject();
    const double shift = 50;
    for (const auto &pair : {std::make_pair("x", "y"), std::make_pair("x2", "y2"),
                             std::make_pair("cx1", "cy1"), std::make_pair("cx2", "cy2")})
        if (item.contains(pair.first)) {
            item[pair.first] = item.value(pair.first).toDouble() + shift;
            item[pair.second] = item.value(pair.second).toDouble() + shift;
        }
    auto points = item.value("points").toArray();
    for (int i = 0; i < points.size(); ++i) {
        const auto p = point(points[i]);
        points[i] = QJsonArray{p.x() + shift, p.y() + shift};
    }
    if (!points.isEmpty())
        item["points"] = points;
    items.append(item);
    scene["items"] = items;
    m_item = items.size() - 1;
    applyEdit(scene);
    remember(before);
    emit selectionChanged();
}

void Canvas::rotateSelection(double degrees) {
    if (m_running)
        return;
    if (m_item < 0) {
        QPointF center;
        double angle = 0, radius = 0;
        if (selectionPose(&center, &angle, &radius)) {
            const auto before = m_world->scene();
            auto scene = before;
            setSelectionAngle(scene, angle + degrees, center);
            applyEdit(scene, m_sensor == -1 ? m_robot : -1);
            if (before != m_world->scene())
                remember(m_sensor == -1 ? sceneWithRobotPose(before, m_robot, center, angle) : before);
            emit selectionChanged();
            return;
        }
    }
    const auto before = m_world->scene();
    auto scene = before;
    if (m_item >= 0) {
        auto items = scene.value("items").toArray();
        if (m_item >= items.size() || !movableItem(items[m_item].toObject()))
            return;
        auto item = items[m_item].toObject();
        const auto type = item.value("type").toString();
        const QPointF center = pathForItem(item).boundingRect().center();
        auto points = item.value("points").toArray();
        if (!points.isEmpty()) {
            for (int i = 0; i < points.size(); ++i) {
                const QPointF p = center + rotated(point(points[i]) - center, degrees);
                points[i] = QJsonArray{p.x(), p.y()};
            }
            item["points"] = points;
        } else if (type == "line" || FieldGeometry::isCurve(type) || (type == "wall" && item.contains("x2"))) {
            for (const auto &pair : {std::make_pair("x", "y"), std::make_pair("x2", "y2"),
                                     std::make_pair("cx1", "cy1"), std::make_pair("cx2", "cy2")})
                if (item.contains(pair.first)) {
                    const QPointF p = center + rotated(QPointF(item.value(pair.first).toDouble(),
                                                               item.value(pair.second).toDouble()) -
                                                           center,
                                                       degrees);
                    item[pair.first] = p.x();
                    item[pair.second] = p.y();
                }
        } else if (type == "rect" || type == "wall" || type == "polygon") {
            const QRectF bounds = itemRect(item);
            const QPointF corners[] = {bounds.topLeft(), bounds.topRight(), bounds.bottomRight(),
                                       bounds.bottomLeft()};
            QJsonArray cornersJson;
            for (const auto &corner : corners) {
                const auto p = center + rotated(corner - center, degrees);
                cornersJson.append(QJsonArray{p.x(), p.y()});
            }
            item["points"] = cornersJson;
            item["type"] = "polygon";
            if (type == "wall") {
                item["solid"] = true;
                item["fill"] = item.value("color").toString("#a66440");
                item["strokeWidth"] = 0;
            }
        } else
            return;
        items[m_item] = item;
        scene["items"] = items;
    } else {
        auto robots = scene.value("robots").toArray();
        for (int i = 0; i < robots.size(); ++i) {
            auto robot = robots[i].toObject();
            if (robot.value("id").toInt() != m_robot)
                continue;
            if (m_sensor == -2) {
                auto mechanism = robot.value("mechanism").toObject();
                mechanism["angle"] = mechanism.value("angle").toDouble() + degrees;
                robot["mechanism"] = mechanism;
            } else if (m_sensor >= 0) {
                auto sensors = robot.value("sensors").toArray();
                for (int j = 0; j < sensors.size(); ++j) {
                    auto sensor = sensors[j].toObject();
                    if (sensor.value("port").toInt() == m_sensor) {
                        sensor["angle"] = std::remainder(sensor.value("angle").toDouble() + degrees, 360);
                        sensors[j] = sensor;
                    }
                }
                robot["sensors"] = sensors;
            } else {
                robot["startPose"] = startPoseOf(robot);
                robot["angle"] = std::remainder(robot.value("angle").toDouble() + degrees, 360);
            }
            robots[i] = robot;
            break;
        }
        scene["robots"] = robots;
    }
    applyEdit(scene);
    remember(before);
    emit selectionChanged();
}

void Canvas::keyPressEvent(QKeyEvent *event) {
    if (event->matches(QKeySequence::Undo)) {
        undo();
        event->accept();
    } else if (event->matches(QKeySequence::Redo)) {
        redo();
        event->accept();
    } else if (event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) {
        deleteSelection();
        event->accept();
    } else if (event->key() == Qt::Key_Escape) {
        m_draw = false;
        m_drag = false;
        setTool("select");
        event->accept();
    } else if (event->key() == Qt::Key_R || event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) {
        const double step = event->modifiers() & Qt::ShiftModifier     ? 90
                            : event->modifiers() & Qt::ControlModifier ? 45
                                                                       : 1;
        rotateSelection(event->key() == Qt::Key_Left ? -step : step);
        event->accept();
    } else if (event->key() == Qt::Key_Plus || event->key() == Qt::Key_Equal) {
        zoomIn();
        event->accept();
    } else if (event->key() == Qt::Key_Minus) {
        zoomOut();
        event->accept();
    } else if (event->key() == Qt::Key_0) {
        fitToView();
        event->accept();
    } else if (event->key() == Qt::Key_D && event->modifiers() & Qt::ControlModifier) {
        duplicateSelection();
        event->accept();
    } else
        QWidget::keyPressEvent(event);
}

void Canvas::changeSelectedColor() {
    if (m_running || m_item < 0)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto items = scene.value("items").toArray();
    if (m_item >= items.size() || !movableItem(items[m_item].toObject()))
        return;
    auto item = items[m_item].toObject();
    const QColor current = itemColor(item, "color", m_color);
    const QColor color = QColorDialog::getColor(current, this, QStringLiteral("Цвет объекта"));
    if (!color.isValid())
        return;
    item["color"] = color.name();
    if (item.contains("fill") && item.value("fill").toString() != "none")
        item["fill"] = color.name();
    if (item.contains("stroke"))
        item["stroke"] = color.name();
    items[m_item] = item;
    scene["items"] = items;
    applyEdit(scene);
    remember(before);
}

void Canvas::changeSelectedSize() {
    if (m_running || m_item < 0)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto items = scene.value("items").toArray();
    if (m_item >= items.size() || !movableItem(items[m_item].toObject()))
        return;
    auto item = items[m_item].toObject();
    const auto type = item.value("type").toString();
    bool ok = false;
    if (type == "can" || type == "ball") {
        const double r =
            QInputDialog::getDouble(this, studio::Localization::text("Размер предмета"), studio::Localization::text("Диаметр, мм:"),
                                    item.value("radius").toDouble(34) * 2, 10, 1000, 1, &ok);
        if (ok)
            item["radius"] = r / 2;
    } else if (type == "line" || FieldGeometry::isCurve(type) || type == "wall") {
        const double width = QInputDialog::getDouble(
            this, studio::Localization::text("Толщина"), studio::Localization::text("Толщина, мм:"), stroke(item), 1, 500, 1, &ok);
        if (ok) {
            item["strokeWidth"] = width;
            item["width"] = width;
        }
    } else if (type == "zone") {
        const QString name = QInputDialog::getText(this, studio::Localization::text("Зона"), studio::Localization::text("Название:"),
                                                   QLineEdit::Normal, item.value("name").toString(), &ok);
        if (ok)
            item["name"] = name;
    } else {
        const double width =
            QInputDialog::getDouble(this, studio::Localization::text("Ширина области"), studio::Localization::text("Ширина, мм:"),
                                    item.value("width").toDouble(100), 1, 20000, 1, &ok);
        if (ok)
            item["width"] = width;
    }
    if (ok) {
        items[m_item] = item;
        scene["items"] = items;
        applyEdit(scene);
        remember(before);
    }
}

void Canvas::alignSensors() {
    if (m_running || m_sensor < 0)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    auto robots = scene.value("robots").toArray();
    for (int i = 0; i < robots.size(); ++i) {
        auto robot = robots[i].toObject();
        if (robot.value("id").toInt() != m_robot)
            continue;
        auto sensors = robot.value("sensors").toArray();
        QJsonObject source;
        for (const auto &value : sensors)
            if (value.toObject().value("port").toInt() == m_sensor)
                source = value.toObject();
        if (source.isEmpty())
            return;
        for (int j = 0; j < sensors.size(); ++j) {
            auto sensor = sensors[j].toObject();
            if (sensor.value("port").toInt() != m_sensor &&
                sensor.value("type").toString() == source.value("type").toString()) {
                sensor["x"] = source["x"];
                sensor["y"] = -source.value("y").toDouble();
                sensor["angle"] = -source.value("angle").toDouble();
                sensors[j] = sensor;
                break;
            }
        }
        robot["sensors"] = sensors;
        robots[i] = robot;
        break;
    }
    scene["robots"] = robots;
    applyEdit(scene);
    remember(before);
    emit selectionChanged();
}

void Canvas::showMenu(const QPoint &globalPosition) {
    QMenu menu(this);
    if (m_item >= 0) {
        auto *properties =
            menu.addAction(studio::Localization::text("Свойства…"), this, &Canvas::showSelectionProperties);
        auto *copy =
            menu.addAction(studio::Localization::text("Дублировать · Ctrl+D"), this, &Canvas::duplicateSelection);
        auto *del = menu.addAction(studio::Localization::text("Удалить · Delete"), this, &Canvas::deleteSelection);
        const auto items = m_world->scene().value("items").toArray();
        const bool editable = m_item < items.size() && movableItem(items[m_item].toObject());
        for (auto *action : {properties, copy, del})
            action->setEnabled(editable);
        if (m_item < items.size() && items[m_item].toObject().value("type").toString() == "ball") {
            auto *profiles = menu.addMenu(studio::Localization::text("Тип мяча"));
            for (const auto &profile : {std::make_pair("tennis", "Теннисный · 67 мм"),
                                        std::make_pair("plastic", "Пластиковый · 50 мм"),
                                        std::make_pair("pingpong", "Пинг-понг · 40 мм")}) {
                auto *action = profiles->addAction(QString::fromUtf8(profile.second));
                action->setEnabled(editable);
                connect(action, &QAction::triggered, this, [this, profile] {
                    const auto before = m_world->scene();
                    auto scene = before;
                    auto items = scene["items"].toArray();
                    if (m_item < 0 || m_item >= items.size())
                        return;
                    auto item = items[m_item].toObject();
                    item["profile"] = profile.first;
                    item["ballType"] = profile.first;
                    item["radius"] = QByteArray(profile.first) == "tennis"    ? 33.5
                                     : QByteArray(profile.first) == "plastic" ? 25.0
                                                                              : 20.0;
                    item["color"] = QByteArray(profile.first) == "tennis"    ? "#bdcf45"
                                    : QByteArray(profile.first) == "plastic" ? "#e34743"
                                                                             : "#ef9c44";
                    items[m_item] = item;
                    scene["items"] = items;
                    applyEdit(scene);
                    remember(before);
                });
            }
        }
        menu.addSeparator();
    } else if (m_sensor == -2) {
        menu.addAction(studio::Localization::text("Удалить механизм · Delete"), this, &Canvas::deleteSelection)
            ->setEnabled(!m_running);
        menu.addSeparator();
    } else if (m_sensor >= 0) {
        menu.addAction(
                studio::Localization::text("Настройки датчика…"), this,
                [this, globalPosition] { emit sensorSettingsRequested(m_robot, m_sensor, globalPosition); })
            ->setEnabled(!m_running);
        menu.addAction(studio::Localization::text("Выровнять датчики симметрично"), this, &Canvas::alignSensors)
            ->setEnabled(!m_running);
        menu.addAction(studio::Localization::text("Удалить датчик · Delete"), this, &Canvas::deleteSelection)
            ->setEnabled(!m_running);
        menu.addSeparator();
    }
    if (!menu.actions().isEmpty())
        menu.exec(globalPosition);
}

void Canvas::contextMenuEvent(QContextMenuEvent *event) {
    if (length(QPointF(event->pos()) - m_pressScreen) > 5)
        return;
    pick(toWorld(event->pos()));
    showMenu(event->globalPos());
    event->accept();
}

void Canvas::setBackgroundImage(const QString &fileName) {
    if (m_locked || m_running)
        return;
    QPixmap image(fileName);
    if (image.isNull()) {
        emit statusMessage(QStringLiteral("Не удалось прочитать изображение поля."));
        return;
    }
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        return;
    if (file.size() > 20 * 1024 * 1024) {
        emit statusMessage(QStringLiteral("Выбери изображение размером до 20 МБ."));
        return;
    }
    const auto before = m_world->scene();
    auto scene = before;
    auto items = scene.value("items").toArray();
    for (int i = items.size() - 1; i >= 0; --i)
        if (items[i].toObject().value("background").toBool())
            items.removeAt(i);
    const QString data =
        QStringLiteral("data:image/%1;base64,%2")
            .arg(QFileInfo(fileName).suffix().toLower(), QString::fromLatin1(file.readAll().toBase64()));
    items.prepend(QJsonObject{{"type", "image"},
                              {"background", true},
                              {"x", scene.value("fieldOriginX").toDouble()},
                              {"y", scene.value("fieldOriginY").toDouble()},
                              {"width", scene.value("width")},
                              {"height", scene.value("height")},
                              {"data", data}});
    scene["items"] = items;
    applyEdit(scene);
    remember(before);
}

void Canvas::clearBackgroundImage() {
    if (m_locked || m_running)
        return;
    const auto before = m_world->scene();
    auto scene = before;
    scene.remove("backgroundImage");
    auto items = scene.value("items").toArray();
    for (int i = items.size() - 1; i >= 0; --i)
        if (items[i].toObject().value("background").toBool())
            items.removeAt(i);
    scene["items"] = items;
    applyEdit(scene);
    remember(before);
}
} // namespace studio
