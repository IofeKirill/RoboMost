#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QList>
#include <QStringList>

namespace studio {
struct FieldPreset {
    QString id, title, category, description, ruleText;
    bool taskOnly = false;
    bool mutableVariants = false;
    QStringList variants;
};

class FieldLibrary {
  public:
    static QList<FieldPreset> all(const QString &mode = QStringLiteral("polygons"));
    static QJsonObject load(const QString &id, int variant = 1,
                            const QString &mode = QStringLiteral("polygons"), QString *error = nullptr);
    // Portable ZM projects include importedPrograms metadata; source paths are
    // never opened or executed by this importer.
    static QJsonObject loadFile(const QString &path, QString *error = nullptr,
                                QStringList *warnings = nullptr);
    // Retain current robot constructions and program context during a field-only
    // import, optionally applying source poses and participant aliases.
    static QJsonObject withRobots(const QJsonObject &imported, const QJsonArray &currentRobots,
                                  bool takeSourceStarts = true);
    // An independent field carries geometry and start poses, without a robot roster.
    static QJsonObject fieldOnly(const QJsonObject &scene);
    static bool saveXml(const QString &path, const QJsonObject &scene, QString *error = nullptr);
    static QString resourceDirectory();
    static QString fileFilter();
    // Real field limits around the course, in the existing world coordinate system.
    // Objects, starts and task/rule coordinates are never translated or scaled.
    // Empty fields and explicitly positioned background images keep their extent.
    static QJsonObject compactBounds(const QJsonObject &scene, double margin = .15);
    // Recompute rear-edge starts after merging the user's EV3 construction into the tennis field.
    static void alignTennisStarts(QJsonObject &scene);
};
} // namespace studio
