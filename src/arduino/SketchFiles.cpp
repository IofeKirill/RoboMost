#include "SketchFiles.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>

namespace studio::arduino {
namespace {
QString fail(QString *error, const QString &text) {
    if (error) *error = text;
    return {};
}

QString mainTab(const CircuitDocument &document, QString *error) {
    QString primary;
    QSet<QString> names;
    qint64 bytes = 0;
    for (auto it = document.sources.cbegin(); it != document.sources.cend(); ++it) {
        const auto key = it.key().normalized(QString::NormalizationForm_C).toCaseFolded();
        if (!CircuitDocument::validSourceName(it.key()) || names.contains(key))
            return fail(error, "Проверь имя вкладки: " + it.key());
        names.insert(key);
        if (primary.isEmpty() && it.key().endsWith(".ino", Qt::CaseInsensitive)) primary = it.key();
        bytes += it.value().toUtf8().size();
        if (bytes > 16 * 1024 * 1024) return fail(error, "Исходники скетча превышают 16 МБ.");
    }
    if (primary.isEmpty()) return fail(error, "В проекте Arduino нет основной вкладки .ino.");
    return primary;
}

QString sketchName(QString name, const QString &primary, const CircuitDocument &document) {
    name.replace(QRegularExpression("[^a-zA-Z0-9_]"), "_");
    if (name.remove(QRegularExpression("^_+$")).isEmpty()) name = "RoboMostSketch";
    if (name.front().isDigit()) name.prepend("Sketch_");
    const auto base = name.left(48);
    name = base;
    for (int n = 2; ; ++n) {
        bool collision = false;
        for (const auto &key : document.sources.keys())
            if (key != primary && key.compare(name + ".ino", Qt::CaseInsensitive) == 0) collision = true;
        if (!collision) return name;
        name = base + "_" + QString::number(n);
    }
}

QString publish(const CircuitDocument &document, const QString &main, const QDir &parent,
                const QString &name, QString *error) {
    if (!QDir().mkpath(parent.path())) return fail(error, "Не удалось создать папку скетча.");
    QTemporaryDir temp(parent.filePath(".robomost-sketch-XXXXXX"));
    if (!temp.isValid()) return fail(error, "Не удалось подготовить файлы скетча.");
    for (auto it = document.sources.cbegin(); it != document.sources.cend(); ++it) {
        const auto filename = it.key() == main ? name + ".ino" : it.key();
        QSaveFile output(QDir(temp.path()).filePath(filename));
        const auto data = it.value().toUtf8();
        if (!output.open(QIODevice::WriteOnly) || output.write(data) != data.size() || !output.commit())
            return fail(error, output.errorString());
    }
    const auto target = parent.filePath(name);
    if (!QDir().rename(temp.path(), target)) return fail(error, "Не удалось сохранить папку скетча.");
    return QDir(target).filePath(name + ".ino");
}
}

QString exportSketch(const CircuitDocument &document, const QString &directory, QString *error) {
    const auto main = mainTab(document, error);
    if (main.isEmpty()) return {};
    const QDir parent(directory);
    const auto base = sketchName(QFileInfo(main).completeBaseName().left(42), main, document);
    auto name = base;
    for (int n = 2; parent.exists(name); ++n)
        name = sketchName(base.left(42) + "_" + QString::number(n), main, document);
    return publish(document, main, parent, name, error);
}

QString stageSketch(const CircuitDocument &document, const QString &cache, QString *error) {
    const auto main = mainTab(document, error);
    if (main.isEmpty()) return {};
    QJsonObject sources;
    for (auto it = document.sources.cbegin(); it != document.sources.cend(); ++it) sources[it.key()] = it.value();
    const auto hash = QCryptographicHash::hash(QJsonDocument(sources).toJson(QJsonDocument::Compact),
                                               QCryptographicHash::Sha256).toHex();
    const QDir parent(QDir(cache).filePath(QString::fromLatin1(hash)));
    const auto name = sketchName("RobotSketch", main, document);
    const auto cached = parent.filePath(name + "/" + name + ".ino");
    if (QFileInfo(cached).isFile()) return cached;
    const auto output = publish(document, main, parent, name, error);
    return output.isEmpty() && QFileInfo(cached).isFile() ? cached : output;
}
}
