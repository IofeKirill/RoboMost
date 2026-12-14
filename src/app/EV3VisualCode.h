#pragma once

#include <QJsonObject>
#include <QString>

namespace studio::EV3VisualCode {
QString languageName(const QString &language);
QString generate(const QString &source, const QJsonObject &robot, const QString &language, QString *error);
}
