#pragma once

#include <QJsonArray>
#include <QJsonObject>

namespace studio::UnoRobotGeometry {
inline constexpr double wheelDiameter = 100.;
inline constexpr double wheelTrack = 181.;
inline constexpr double wheelWidth = 28.;
inline constexpr double motorRpm = 150.;
inline constexpr double bodyLength = 200.;
inline constexpr double bodyWidth = 150.;
inline constexpr double bodyOffset = -73.639;
inline constexpr double jawX = 86.361;
inline constexpr double jawY = -2.416;
inline constexpr double jawSpan = 35.532;
inline constexpr double jawLimit = 27.502;
inline constexpr double liftPivot = 41.361;
inline constexpr double liftLimit = 55.576;
inline constexpr double sonarX = 44.760;
inline constexpr double lineX = 47.4;
inline constexpr double lineOffsets[]{-44., -22., 0., 22., 44.};

inline bool matches(const QJsonObject &robot) {
    return robot.value("controller") == "UNO" && robot.value("platform") == "arduino";
}

inline bool hasSonar(const QJsonObject &pins) {
    return !pins.value("trigger").toString().isEmpty() && !pins.value("echo").toString().isEmpty();
}

inline QString linePin(const QJsonObject &pins, int channel) {
    return pins.value("line" + QString::number(channel)).toString();
}

inline QJsonObject configuration(int id) {
    return {{"platform", "arduino"}, {"controller", "UNO"}, {"chassis", "arduino-uno"},
            {"name", QString("Arduino Uno %1").arg(id + 1)},
            {"wheelDiameter", wheelDiameter}, {"track", wheelTrack},
            {"bodyLength", bodyLength}, {"bodyWidth", bodyWidth}, {"bodyOffsetX", bodyOffset},
            {"leftPort", "A"}, {"rightPort", "B"},
            {"motorTypes", QJsonObject{{"A","large"},{"B","large"},{"C","none"},{"D","none"}}},
            {"motorDevices", QJsonArray{QJsonObject{{"port","A"},{"type","large"}}, QJsonObject{{"port","B"},{"type","large"}}}},
            {"sensors", QJsonArray{}},
            {"mechanism", QJsonObject{
                {"type", "gripper"}, {"platform", "arduino"}, {"port", "C"}, {"width", jawSpan},
                {"x", jawX}, {"y", jawY}, {"length", 86.}, {"jawWidth", 8.}, {"ratio", 1.},
                {"jawPoints", QJsonArray{QJsonArray{8., 1.}, QJsonArray{35., 13.}, QJsonArray{54., 20.},
                    QJsonArray{68., 20.}, QJsonArray{82., 14.}}}
            }}};
}
}
