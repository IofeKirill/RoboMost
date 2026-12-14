#include "PersonalFields.h"
#include "UserPaths.h"
#include "../sim/FieldLibrary.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace studio { namespace PersonalFields {
QList<Entry> all() {
    QList<Entry> entries;
    const QDir dir(UserPaths::fieldDirectory());
    for (const auto &file : dir.entryInfoList({"*.xml", "*.XML", "*.ev3field"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase)) {
        QString error;
        const auto scene = FieldLibrary::loadFile(file.absoluteFilePath(), &error);
        if (scene.isEmpty()) continue;
        entries.append({scene["fieldProfile"].toObject()["title"].toString(file.completeBaseName()), file.absoluteFilePath()});
    }
    return entries;
}
bool remove(const QString &path, QString *error) {
    const QFileInfo info(path);
    if (!UserPaths::ownsField(path) || !info.isFile() ||
        !QStringList{"xml", "ev3field"}.contains(info.suffix(), Qt::CaseInsensitive)) {
        if (error) *error = QString::fromUtf8("Файл полигона недоступен: ") + info.fileName();
        return false;
    }
    QFile file(info.absoluteFilePath());
    if (file.remove()) return true;
    if (error) *error = file.errorString();
    return false;
}
bool save(QJsonObject scene, const QString &existingPath, const QString &title,
          QString *savedPath, QJsonObject *savedScene, QString *error) {
    if (!UserPaths::ensureFieldDirectory(error)) return false;
    QString path = existingPath;
    if (!path.isEmpty() && (!UserPaths::ownsField(path) || QFileInfo(path).suffix().compare("xml", Qt::CaseInsensitive) != 0)) path.clear();
    const auto base = UserPaths::safeFileName(title);
    if (path.isEmpty()) {
        path = QDir(UserPaths::fieldDirectory()).filePath(base + ".xml");
        for (int i = 2; QFileInfo::exists(path) || QFileInfo(path).isSymLink(); ++i)
            path = QDir(UserPaths::fieldDirectory()).filePath(base + " — " + QString::number(i) + ".xml");
    }
    auto profile = scene["fieldProfile"].toObject();
    if (!profile.value("id").toString().startsWith("user:")) profile["sourceProfile"] = scene["fieldProfile"];
    profile["id"] = "user:" + QFileInfo(path).fileName();
    profile["title"] = QFileInfo(path).completeBaseName();
    profile["mode"] = "polygons";
    profile["myFile"] = QFileInfo(path).fileName();
    scene["fieldProfile"] = profile;
    scene["training"] = true;
    scene["fieldLocked"] = false;
    scene = FieldLibrary::fieldOnly(scene);
    if (!FieldLibrary::saveXml(path, scene, error)) return false;
    if (savedPath) *savedPath = path;
    if (savedScene) *savedScene = scene;
    return true;
}
}}
