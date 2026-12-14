#pragma once

#include <QString>
#include <QByteArray>
#include <QJsonArray>

namespace studio::E6CProgram {
QString starter();
QString debugSource(const QString &path, const QString &language, QString *error);
QJsonArray commands(const QString &board = "E6");
QString convert(const QString &python, QString *error, const QString &board = "E6");
QString simulatorLauncher(const QString &path, const QString &source, QString *error, const QString &board = "E6", const QString &language = {});
QByteArray build(const QString &path, const QString &output, QString *error, const QString &board = "E6");
}
