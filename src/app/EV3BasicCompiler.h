#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace studio::EV3BasicCompiler {
struct BrickProgram {
    QByteArray bytecode;
    QString nativePath;
    QJsonObject robot;
};

QString starter();
QJsonArray catalog();
QString validatePortNames(const QJsonObject &names);
QString translate(const QString &source, const QString &path, const QJsonObject &robot, QString *error);
QString prepareSource(const QString &source, const QString &buildDirectory, const QJsonObject &robot, QString *error);
BrickProgram prepareBrick(const QString &source, const QString &buildDirectory, const QJsonObject &robot,
                          bool tryBytecode, QString *error);
}
