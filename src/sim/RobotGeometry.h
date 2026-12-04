#pragma once

#include "LegoModelData.h"
#include "ZMArtworkData.h"
#include "UnoRobotGeometry.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QHash>
#include <QPainterPath>
#include <QPolygonF>
#include <QTransform>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio::RobotGeometry {
// Shared model geometry. Millimetres, +X forward, +Y right, clockwise degrees.
inline constexpr double pi = 3.14159265358979323846;

inline double radians(double a) {
    return a * pi / 180.;
}

inline bool isZMROBO(const QJsonObject &r) {
    return r.value("platform").toString() == "zmrobo";
}

inline QPointF rotate(QPointF p, double a) {
    const double c = std::cos(radians(a)), s = std::sin(radians(a));
    return {c * p.x() - s * p.y(), s * p.x() + c * p.y()};
}

inline QJsonObject drive(const QJsonObject &r) {
    auto d = r.value("drive").toObject();
    if (d.isEmpty())
        d = r.value("car").toObject();
    if (!d.contains("type") && r.value("driveType").toString() == "car")
        d["type"] = "car";
    return d;
}

inline bool isCar(const QJsonObject &r) {
    return drive(r).value("type").toString() == "car";
}

inline double number(const QJsonObject &o, const char *key, double fallback) {
    const double v = o.value(QLatin1String(key)).toDouble(fallback);
    return std::isfinite(v) ? v : fallback;
}

inline double wheelBase(const QJsonObject &r) {
    const auto d = drive(r);
    return std::max(20., number(d, "wheelBase", number(d, "wheelbase", 216.)));
}

inline double rearAxleX(const QJsonObject &r) {
    return number(drive(r), "rearAxleX", -127.8);
}

inline QPolygonF rectangle(double x, double y, double width, double height) {
    return QPolygonF(QVector<QPointF>{{x, y}, {x + width, y}, {x + width, y + height}, {x, y + height}});
}

inline QPolygonF placed(QPolygonF poly, double x, double y, double angle) {
    for (auto &p : poly)
        p = QPointF(x, y) + rotate(p, angle);
    return poly;
}

inline QPolygonF beam(QPointF start, QPointF end, double width = 8) {
    QPolygonF poly;
    const double a = std::atan2(end.y() - start.y(), end.x() - start.x());
    for (int side = 0; side < 2; ++side)
        for (int n = 0; n <= 6; ++n) {
            const auto p = side ? start : end;
            const double angle = a + (side ? pi / 2 : -pi / 2) + n * pi / 6;
            poly << p + QPointF(std::cos(angle), std::sin(angle)) * (width / 2);
        }
    return poly;
}

inline QVector<QPolygonF> jsonPolygons(const QJsonArray &data) {
    QVector<QPolygonF> result;
    for (const auto &entry : data) {
        QPolygonF poly;
        for (const auto &v : entry.toArray()) {
            const auto a = v.toArray();
            if (a.size() == 2)
                poly << QPointF(a[0].toDouble(), a[1].toDouble());
        }
        if (poly.size() >= 3)
            result << poly;
    }
    return result;
}

inline QPainterPath path(const QVector<QPolygonF> &polys) {
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    for (auto p : polys) {
        double area = 0;
        for (int n = 0; n < p.size(); ++n)
            area += p[n].x() * p[(n + 1) % p.size()].y() - p[(n + 1) % p.size()].x() * p[n].y();
        // Mirrored jaws reverse winding; normalize before combining solids so
        // an overlap cannot accidentally become an empty collision hole.
        if (area < 0)
            std::reverse(p.begin(), p.end());
        result.addPolygon(p);
        result.closeSubpath();
    }
    return result;
}

inline QVector<double> carWheelAngles(const QJsonObject &r, double steering) {
    const auto d = drive(r);
    const double base = wheelBase(r), track = number(d, "frontTrack", number(d, "track", 151.488));
    const double k = std::tan(radians(steering)) / base;
    QVector<double> angles;
    if (isZMROBO(r)) {
        const double u = number(r, "bodySize", 392.) / 1920.;
        for (const double side : {315. * u, -368. * u})
            angles << std::atan2(base * k, 1 - side * k) * 180 / pi;
        return angles;
    }
    // left, then right: an inner wheel has the larger Ackermann angle.
    for (const double side : {-track / 2, track / 2})
        angles << std::atan2(base * k, 1 - side * k) * 180 / pi;
    return angles;
}

inline QVector<QPolygonF> carParts(const QJsonObject &r, double steering) {
    const auto d = drive(r);
    auto result = jsonPolygons(d["chassisPolygons"].toArray());
    if (isZMROBO(r) && !result.isEmpty()) {
        const double u = number(r, "bodySize", 392.) / 1920.;
        const auto angles = carWheelAngles(r, steering);
        constexpr double fronts[][6] = {{132,48,336,154,300,225}, {132,920,336,160,300,908}};
        for (int i = 0; i < 2; ++i) {
            const auto &f = fronts[i];
            auto tyre = rectangle((f[4] - f[0] - f[2]) * u, (f[5] - f[1] - f[3]) * u,
                                  f[2] * u, f[3] * u);
            result << placed(tyre, (960 - f[4]) * u, (540 - f[5]) * u, angles[i]);
        }
        return result;
    }
    if (result.isEmpty()) {
        result = LegoModelData::rallyChassisPolygons();
        const double sx = number(r, "bodyLength", 311.6) / 311.6, sy = number(r, "bodyWidth", 180.) / 180.;
        const double offset = number(r, "bodyOffsetX", 0);
        for (auto &poly : result)
            for (auto &p : poly)
                p = {p.x() * sx + offset, p.y() * sy};
    }
    const double rear = rearAxleX(r), front = rear + wheelBase(r);
    const double ft = number(d, "frontTrack", 151.488), rt = number(d, "rearTrack", 134.456);
    const double dia = number(r, "wheelDiameter", number(d, "wheelDiameter", 56.));
    const double width = number(d, "wheelWidth", 28.);
    const auto angles = carWheelAngles(r, steering);
    for (int n = 0; n < 2; ++n) {
        const double side = n ? 1. : -1.;
        result << placed(rectangle(-dia / 2, -width / 2, dia, width), front, side * ft / 2, angles[n]);
        result << placed(rectangle(-dia / 2, -width / 2, dia, width), rear, side * rt / 2, 0);
    }
    return result;
}

inline QVector<QPointF> gripperPoints(const QJsonObject &m) {
    QVector<QPointF> points;
    for (const auto &v : m["jawPoints"].toArray()) {
        const auto a = v.toArray();
        if (a.size() == 2)
            points << QPointF(a[0].toDouble(), a[1].toDouble());
    }
    if (points.size() > 1)
        return points;
    const double extent = std::max(16., number(m, "length", 64.));
    return {{0, 0}, {extent - 16, 0}, {extent, -16}, {extent, -32}};
}

inline QPolygonF solidPolyline(const QVector<QPointF> &points, double width = 8) {
    QPainterPath outline;
    outline.setFillRule(Qt::WindingFill);
    for (int n = 1; n < points.size(); ++n) {
        outline.addPolygon(beam(points[n - 1], points[n], width));
        outline.closeSubpath();
    }
    return outline.simplified().toFillPolygon();
}

inline QVector<QPolygonF> gripperFingersAt(const QJsonObject &m, double halfAngle) {
    if (isZMROBO(m)) {
        const auto finger = beam({0, 0}, {80, 0}, 10);
        return {placed(finger, 10, 55, halfAngle), placed(finger, 10, -55, -halfAngle)};
    }
    const double separation = number(m, "width", number(m, "jawSeparation", 24.));
    auto right = solidPolyline(gripperPoints(m), number(m, "jawWidth", 8.));
    auto left = right;
    for (auto &p : left)
        p.setY(-p.y());
    return {placed(right, 0, separation / 2, halfAngle), placed(left, 0, -separation / 2, -halfAngle)};
}

inline double gripperMinimumOpening(const QJsonObject &m) {
    if (m.value("platform") == "arduino") return -2. * UnoRobotGeometry::jawLimit;
    if (isZMROBO(m))
        return -70;
    const QByteArray key = QJsonDocument(QJsonObject{{"width", m.value("width")},
                                                     {"jawSeparation", m.value("jawSeparation")},
                                                     {"jawWidth", m.value("jawWidth")},
                                                     {"jawPoints", m.value("jawPoints")},
                                                     {"length", m.value("length")}})
                               .toJson(QJsonDocument::Compact);
    static thread_local QHash<QByteArray, double> cache;
    const auto found = cache.constFind(key);
    if (found != cache.cend())
        return *found;
    if (cache.size() > 64)
        cache.clear();
    auto overlaps = [&](double half) {
        const auto p = gripperFingersAt(m, half);
        return path({p[0]}).intersects(path({p[1]}));
    };
    double lo = -35, hi = 90;
    if (!overlaps(lo)) {
        cache.insert(key, lo * 2);
        return lo * 2;
    }
    for (int n = 0; n < 32; ++n) {
        const double mid = (lo + hi) / 2;
        if (overlaps(mid))
            lo = mid;
        else
            hi = mid;
    }
    cache.insert(key, hi * 2);
    return hi * 2;
}

inline double gripperHalfAngle(const QJsonObject &m, double joint) {
    if (m.value("platform") == "arduino") return -joint;
    if (isZMROBO(m))
        return number(m, "maxOpening", 50.) / 2 - joint * 2 / 3;
    const double minimum = gripperMinimumOpening(m) / 2;
    return std::max(minimum, number(m, "maxOpening", 120.) / 2) - joint;
}

inline double mechanismLimit(const QJsonObject &m) {
    if (m.value("platform") == "arduino") return UnoRobotGeometry::jawLimit;
    if (m.value("type").toString() != "gripper")
        return std::numeric_limits<double>::infinity();
    if (isZMROBO(m))
        return (number(m, "maxOpening", 50.) / 2 + 35) * 1.5;
    const double minimum = gripperMinimumOpening(m) / 2;
    return std::max(0., number(m, "maxOpening", 120.) / 2 - minimum);
}

inline QVector<QPointF> kickerPoints(const QJsonObject &m) {
    QVector<QPointF> pts;
    for (const auto &entry : m["points"].toArray()) {
        const auto a = entry.toArray();
        if (a.size() == 2)
            pts << QPointF(a[0].toDouble(), a[1].toDouble());
    }
    if (pts.size() > 1)
        return pts;
    const auto preset = m.value("lengthPreset").toString(m.value("kickerLength").toString("short"));
    if (isZMROBO(m)) {
        const auto spec = ZMArtworkData::kickers().value(preset).toObject();
        for (const auto &v : spec.value("points").toArray()) {
            const auto a = v.toArray();
            pts << QPointF(a[0].toDouble() * 10, a[1].toDouble() * 10);
        }
        return pts;
    }
    pts = LegoModelData::beamPoints(preset);
    // Old files supplied only a numerical extent. Preserve that custom length;
    // named LEGO parts retain their measured 8 mm hole spacing.
    if (m.contains("length") && !m.contains("lengthPreset") && !m.contains("kickerLength")) {
        const double factor = number(m, "length", 64.) / (preset == "short" ? 57.6 : 64.);
        for (auto &p : pts)
            p *= factor;
    }
    return pts;
}

inline bool usesStaticClawArtwork(const QJsonObject &r) {
    const auto m = r["mechanism"].toObject();
    return m.value("type").toString("fixed") == "fixed" &&
           m["polygons"].toArray().isEmpty() &&
           (isZMROBO(r) || m["artworkPreset"].toString() == "static-claw-v1") &&
           QStringList{"small", "large", "narrow", "straight"}.contains(m["shape"].toString("small"));
}

inline QVector<QPolygonF> mechanismParts(const QJsonObject &r, double joint, double lift = 0.) {
    auto m = r.value("mechanism").toObject();
    if (m.isEmpty())
        return {};
    QVector<QPolygonF> parts;
    const auto type = m.value("type").toString("fixed");
    const bool zm = isZMROBO(r);
    if (zm)
        m["platform"] = "zmrobo";
    if (zm && type == "gripper") {
        parts << rectangle(-30, -20, 50, 40) << beam({6, -55}, {6, 55}, 10);
        parts += gripperFingersAt(m, gripperHalfAngle(m, joint));
    } else if (type == "gripper") {
        const double separation = number(m, "width", number(m, "jawSeparation", 24.));
        parts << rectangle(-18, 0, 28, 22);
        for (const double side : {-1., 1.}) {
            QPolygonF gear;
            for (int n = 0; n < 20; ++n)
                gear << QPointF(std::cos(n * pi / 10) * 12,
                                side * separation / 2 + std::sin(n * pi / 10) * 12);
            parts << gear;
        }
        parts += gripperFingersAt(m, gripperHalfAngle(m, joint));
    } else if (type == "kicker") {
        parts << (zm ? rectangle(-30, -20, 50, 40) : rectangle(-24, -16, 40, 32));
        const auto points = kickerPoints(m);
        for (int n = 1; n < points.size(); ++n)
            parts << placed(beam(points[n - 1], points[n], zm ? 10 : 8), 0, 0, joint);
    } else if (usesStaticClawArtwork(r)) {
        const auto spec = ZMArtworkData::claws().value(m.value("shape").toString("small")).toObject();
        const auto anchor = spec.value("anchor").toArray();
        const double pitch = number(spec, "pitch", 80);
        if (anchor.size() == 2)
            for (auto poly : jsonPolygons(spec.value("polygons").toArray())) {
                for (auto &p : poly)
                    p = {(p.y() - anchor[1].toDouble()) * 10 / pitch,
                         -(p.x() - anchor[0].toDouble()) * 10 / pitch};
                parts << placed(poly, 0, 0, number(spec, "orientation", 0));
            }
    } else {
        parts = jsonPolygons(m["polygons"].toArray());
        if (parts.isEmpty() && !m.contains("shape")) {
            // Legacy EV3 fields used a numerical pair of parallel fixed prongs.
            const double width = number(m, "width", 100.), extent = number(m, "length", 100.);
            parts << rectangle(0, -width / 2, extent, 10) << rectangle(0, width / 2 - 10, extent, 10);
        } else if (parts.isEmpty()) {
            const double width = number(m, "width", 88.);
            const auto shape = m.value("shape").toString("large");
            QString preset = shape == "small"        ? "short"
                             : shape == "medium"     ? "medium"
                             : shape == "extraLarge" ? "extraLong"
                                                     : "long";
            if (shape == "narrow")
                preset = "medium";
            QJsonObject piece{{"lengthPreset", preset}};
            auto right = solidPolyline(kickerPoints(piece));
            // Both prongs curl toward the central opening.
            for (auto &p : right)
                p.setY(-p.y());
            auto left = right;
            for (auto &p : left)
                p.setY(-p.y());
            parts << beam({0, -width / 2}, {0, width / 2});
            parts << placed(right, 0, width / 2, 0) << placed(left, 0, -width / 2, 0);
        }
    }
    const double offset = number(r, "bodyOffsetX", 0) + number(r, "bodyLength", 124.) / 2;
    for (auto &p : parts)
        p = placed(p, number(m, "x", offset), number(m, "y", 0), number(m, "angle", 0));
    if (UnoRobotGeometry::matches(r)) {
        const double projection = std::cos(radians(lift));
        for (auto &polygon : parts) for (auto &point : polygon)
            point.setX(UnoRobotGeometry::liftPivot + (point.x() - UnoRobotGeometry::liftPivot) * projection);
    }
    return parts;
}

inline QVector<QPolygonF> chassisParts(const QJsonObject &r, double steering) {
    if (UnoRobotGeometry::matches(r)) {
        using namespace UnoRobotGeometry;
        return {rectangle(bodyOffset-bodyLength/2, -bodyWidth/2, bodyLength, bodyWidth),
            rectangle(-wheelDiameter/2, -wheelTrack/2-wheelWidth/2, wheelDiameter, wheelWidth),
            rectangle(-wheelDiameter/2, wheelTrack/2-wheelWidth/2, wheelDiameter, wheelWidth),
            rectangle(26., -33., 40., 66.)};
    }
    if (r.value("controller").toString() == "NXT" && !isCar(r))
        return LegoModelData::nxtChassisPolygons(r);
    if (r.value("controller").toString() == "SPIKE" && !isCar(r))
        return LegoModelData::spikeChassisPolygons(r);
    auto parts = !isCar(r) ? jsonPolygons(drive(r).value("chassisPolygons").toArray()) : QVector<QPolygonF>{};
    if (parts.isEmpty())
        parts =
        isCar(r)
            ? carParts(r, steering)
            : QVector<QPolygonF>{rectangle(number(r, "bodyOffsetX", 0) - number(r, "bodyLength", 124.) / 2,
                                           -number(r, "bodyWidth", 164.) / 2, number(r, "bodyLength", 124.),
                                           number(r, "bodyWidth", 164.))};
    return parts;
}

inline QVector<QPolygonF> bodyParts(const QJsonObject &r, double steering, double joint, double lift = 0.) {
    auto parts = chassisParts(r, steering);
    parts += mechanismParts(r, joint, lift);
    return parts;
}
} // namespace studio::RobotGeometry
