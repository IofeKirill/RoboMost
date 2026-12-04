#pragma once

#include <QJsonObject>
#include <QString>

namespace studio::VisualProgram {
inline bool supportsDiagram(const QString &controller) {
    return controller == "EV3" || controller == "E6" || controller == "M6" || controller == "E7";
}

inline bool isVisual(const QString &kind) {
    return kind == "blocks" || kind == "diagram";
}

inline QString kind(const QJsonObject &project) {
    return project.value("format") == "robomost-diagram" ? QStringLiteral("diagram") : QStringLiteral("blocks");
}

inline QString fileKind(const QString &path) {
    if (path.endsWith(".rmdiagram", Qt::CaseInsensitive)) return QStringLiteral("diagram");
    if (path.endsWith(".zmblocks", Qt::CaseInsensitive)) return QStringLiteral("blocks");
    return {};
}

inline QString extension(const QString &kind) {
    if (kind == "diagram") return QStringLiteral(".rmdiagram");
    if (kind == "blocks") return QStringLiteral(".zmblocks");
    return {};
}
}
