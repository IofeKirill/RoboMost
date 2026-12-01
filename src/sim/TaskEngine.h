#pragma once
#include <QJsonObject>
#include <QStringList>

namespace studio {
// Native implementation of the ZMROBO declarative rules AST. All scene coordinates are mm.
class TaskEngine {
  public:
    static QJsonObject emptyBuilder();
    static QJsonObject compileBuilder(const QJsonObject &builder, const QJsonObject &scene,
                                      QStringList *errors = nullptr);
    static QStringList validate(const QJsonObject &task, const QJsonObject &scene);
    // Keep memory between simulation ticks; clear it on reset or loading a field.
    // Returns an empty object for scenes without declarative rules.
    static QJsonObject evaluateCustom(const QJsonObject &scene, const QJsonObject &state,
                                      QJsonObject &memory);
};
} // namespace studio
