#pragma once

#include "../app/VexIQ.h"
#include <QJsonObject>
#include <QString>

namespace studio::VisualProgram {
inline bool supportsDiagram(const QString &controller) {
    return controller == "EV3" || controller == "SPIKE" || controller == "E6" || controller == "M6" || controller == "E7" || VexIQ::isController(controller);
}

inline bool validSpikeProfile(const QString &profile) {
    return profile == "lego-prime" || profile == "pybricks-prime" || profile == "pybricks-essential";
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
