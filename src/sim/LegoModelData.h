#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QString>
#include <QVector>
#include <algorithm>
#include <cmath>

namespace studio::LegoModelData {

// All original PNG files are retained unchanged. These source-image anchors
// register the supplied LEGO parts to the same 8 mm geometry used by physics.
struct BeamArtwork {
    QString resource;
    QPointF pivotPixels;
    double pixelsPerModule;
};

inline QString beamPreset(QString preset) {
    if (preset == "small")
        return "short";
    if (preset == "large")
        return "long";
    if (preset == "extraLarge" || preset == "extra_long")
        return "extraLong";
    return preset == "medium" || preset == "long" || preset == "extraLong" ? preset : "short";
}

inline BeamArtwork beamArtwork(const QString &requested) {
    const auto preset = beamPreset(requested);
    if (preset == "medium")
        return {":/images/lego_beam_medium.png", {138, 237}, 96};
    if (preset == "long")
        return {":/images/lego_beam_long.png", {94, 311}, 65.4};
    if (preset == "extraLong")
        return {":/images/lego_beam_extra_long.png", {84, 333}, 48.6};
    return {":/images/lego_beam_short.png", {111, 329.5}, 109.2};
}

inline QVector<QPointF> beamPoints(const QString &requested) {
    const auto preset = beamPreset(requested);
    if (preset == "short")
        return {{0, 0}, {48, 0}, {57.6, 12.8}};
    // The blue pins join two beams; they are not a motor shaft. The first
    // mounting hole is the common origin of artwork, physics and selection.
    const double straight = preset == "long" ? 88 : preset == "extraLong" ? 120 : 48;
    return {{0, 0}, {straight, 0}, {straight + 16, 16}, {straight + 16, 32}};
}

inline QJsonObject nxtGeometryDefaults() {
    // The supplied NXT.png is a top projection, not a dimensioned Studio
    // assembly. Register its driving axle at (480,520), with the wheel end
    // facing forward. The initial 56 mm tyre scale remains editable.
    constexpr double u = 56. / 315.;
    return {{"controller", "NXT"}, {"chassis", "nxt-standard"}, {"profile", "nxt-standard"},
            {"bodyLength", 966 * u}, {"bodyWidth", 861 * u},
            {"bodyOffsetX", -159 * u}, {"wheelDiameter", 56.}, {"track", 677 * u},
            {"leftPort", "B"}, {"rightPort", "C"},
            {"geometrySource", "artwork-estimate"}, {"geometryMeasured", false}};
}

inline double nxtArtworkScale(const QJsonObject &robot) {
    const auto defaults = nxtGeometryDefaults();
    return std::min(robot.value("bodyLength").toDouble(defaults["bodyLength"].toDouble()) / 966,
                    robot.value("bodyWidth").toDouble(defaults["bodyWidth"].toDouble()) / 861);
}

inline double nxtArtworkOffset(const QJsonObject &robot) {
    return robot.value("bodyOffsetX").toDouble(nxtGeometryDefaults()["bodyOffsetX"].toDouble()) +
           159 * nxtArtworkScale(robot);
}

inline QVector<QPolygonF> nxtChassisPolygons(const QJsonObject &robot) {
    const double u = nxtArtworkScale(robot), offset = nxtArtworkOffset(robot);
    // Separate projected parts retain the open rear frame beside the caster.
    // These image bounds are estimates until a measured .io model is supplied.
    constexpr double bounds[][4] = {{251,196,704,921}, {53,361,244,686}, {724,361,914,686},
                                    {177,666,390,1082}, {574,666,791,1082},
                                    {247,999,744,1132}, {440,1096,524,1162}};
    QVector<QPolygonF> result;
    for (const auto &b : bounds) {
        const double x = (520 - b[3]) * u + offset, y = (b[0] - 480) * u;
        const double width = (b[3] - b[1]) * u, height = (b[2] - b[0]) * u;
        result << QPolygonF(QVector<QPointF>{{x,y},{x+width,y},{x+width,y+height},{x,y+height}});
    }
    return result;
}

inline QJsonObject spikeGeometryDefaults() {
    // Initial dimensions are registered to the supplied SPIKE cart PNG.
    // The driving wheels are at the front; no Studio dimensions accompanied
    // this asset, so the tyre diameter and footprint remain editable estimates.
    constexpr double u = 56. / 390.;
    return {{"controller", "SPIKE"}, {"chassis", "spike-standard"}, {"profile", "spike-standard"},
            {"bodyLength", 864 * u}, {"bodyWidth", 933 * u},
            {"bodyOffsetX", -237 * u}, {"wheelDiameter", 56.}, {"track", 790 * u},
            {"leftPort", "B"}, {"rightPort", "C"},
            {"geometrySource", "artwork-estimate"}, {"geometryMeasured", false}};
}

inline double spikeArtworkScale(const QJsonObject &robot) {
    const auto defaults = spikeGeometryDefaults();
    return std::min(robot.value("bodyLength").toDouble(defaults["bodyLength"].toDouble()) / 864,
                    robot.value("bodyWidth").toDouble(defaults["bodyWidth"].toDouble()) / 933);
}

inline double spikeArtworkOffset(const QJsonObject &robot) {
    return robot.value("bodyOffsetX").toDouble(spikeGeometryDefaults()["bodyOffsetX"].toDouble()) +
           237 * spikeArtworkScale(robot);
}

inline QVector<QPolygonF> spikeChassisPolygons(const QJsonObject &robot) {
    const double u = spikeArtworkScale(robot), offset = spikeArtworkOffset(robot);
    constexpr double bounds[][4] = {{334,208,762,887}, {81,128,224,519}, {872,128,1014,519},
                                    {218,236,336,746}, {762,236,880,746},
                                    {400,887,694,974}, {495,958,600,992}};
    QVector<QPolygonF> result;
    for (const auto &b : bounds) {
        const double x = (323 - b[3]) * u + offset, y = (b[0] - 548) * u;
        const double width = (b[3] - b[1]) * u, height = (b[2] - b[0]) * u;
        result << QPolygonF(QVector<QPointF>{{x,y},{x+width,y},{x+width,y+height},{x,y+height}});
    }
    return result;
}

inline QVector<QPolygonF> rallyChassisPolygons() {
    QVector<QPolygonF> result;
    const auto rect = [](double x, double y, double width, double height) {
        return QPolygonF(QVector<QPointF>{{x, y}, {x + width, y}, {x + width, y + height}, {x, y + height}});
    };
    const auto beam = [](QPointF a, QPointF b, double width) {
        QPolygonF poly;
        constexpr double pi = 3.14159265358979323846;
        const double axis = std::atan2(b.y() - a.y(), b.x() - a.x());
        for (int end = 0; end < 2; ++end)
            for (int i = 0; i <= 6; ++i) {
                const auto p = end ? a : b;
                const double angle = axis + (end ? pi / 2 : -pi / 2) + i * pi / 6;
                poly << p + QPointF(std::cos(angle), std::sin(angle)) * (width / 2);
            }
        return poly;
    };
    // The brick and the two large motors, then the exposed frame members.
    // Separate pieces retain the empty spaces beside the nose and bumper.
    result << rect(-87.4, -36, 111.2, 72) << rect(-107.4, -20, 107.2, 40) << rect(-7.4, -11.6, 107.2, 55.2)
           << rect(-139.4, -52, 119.2, 8) << rect(-139.4, 44, 119.2, 8) << rect(-130.2, -72.6, 4.8, 144.6)
           << rect(76.6, -59.6, 7.2, 119.2) << rect(92.6, -59.6, 7.2, 119.2);
    for (double side : {-1., 1.}) {
        const QPointF a(88.2, side * 40), b(133.0, side * 86.4), c(152.2, side * 72), d(152.2, side * 48);
        result << beam(a, b, 7.2) << beam(b, c, 7.2) << beam(c, d, 7.2);
    }
    result << beam({152.2, -56}, {152.2, 56}, 7.2);
    return result;
}

inline QJsonArray rallyChassisJson() {
    QJsonArray result;
    for (const auto &poly : rallyChassisPolygons()) {
        QJsonArray points;
        for (const auto &p : poly)
            points.append(QJsonArray{p.x(), p.y()});
        result.append(points);
    }
    return result;
}

// Source: the four tyre placements in the user's unencrypted Studio .io file.
// LDraw's 20 units per stud are converted at 0.4 mm/unit. Sensor parts are
// independent devices and are deliberately excluded from the chassis bounds.
inline QJsonObject rallyDriveDefaults() {
    return {{"type", "car"},         {"tractionPort", "B"},
            {"steeringPort", "A"},   {"wheelBase", 216.0},
            {"frontTrack", 151.488}, {"rearTrack", 134.456},
            {"rearAxleX", -127.8},   {"frontAxleX", 88.2},
            {"wheelDiameter", 56.0}, {"wheelWidth", 28.0},
            {"tractionRatio", 0.6},  {"steeringRatio", 1.0},
            {"steeringLimit", 35.0}, {"initialSteeringAngle", 0.0},
            {"differential", true},  {"steeringRatioMeasured", false}};
}

inline QRectF rallyBodyRect() {
    return {-155.8, -90, 311.6, 180};
}

inline QRectF rallySourceRect() {
    return {307, 152, 1338, 794};
}

// Placements from the optical/support plane in the .io model, without cable
// port assumptions. The UI may assign any free S1-S4 ports to these profiles.
inline QJsonArray rallySensorPlacements() {
    return {QJsonObject{{"type", "color"},
                        {"x", 138.8},
                        {"y", 16.0},
                        {"angle", 0},
                        {"direction", "down"},
                        {"heightModules", 2},
                        {"mode", "reflected"}},
            QJsonObject{{"type", "color"},
                        {"x", 138.8},
                        {"y", -16.0},
                        {"angle", 0},
                        {"direction", "down"},
                        {"heightModules", 2},
                        {"mode", "reflected"}},
            QJsonObject{{"type", "ultrasonic"},
                        {"x", 60.8},
                        {"y", -93.4},
                        {"angle", -55.0},
                        {"direction", "forward"},
                        {"mode", "distanceCm"}},
            QJsonObject{{"type", "ultrasonic"},
                        {"x", 61.2},
                        {"y", 93.1},
                        {"angle", 55.0},
                        {"direction", "forward"},
                        {"mode", "distanceCm"}}};
}

} // namespace studio::LegoModelData
