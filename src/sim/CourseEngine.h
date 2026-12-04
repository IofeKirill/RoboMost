#pragma once
#include <QJsonObject>

namespace studio {
// Native judges for the multi-stage courses supplied by ZMROBO. Runtime is C++ only.
class CourseEngine {
  public:
    // Returns {} for courses handled by World or for free polygons.
    // Clear memory when a scene is loaded or the simulation is reset.
    static QJsonObject evaluate(const QJsonObject &scene, const QJsonObject &state, QJsonObject &memory);
};
} // namespace studio
