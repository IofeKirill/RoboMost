#pragma once

#include <QColor>
#include <QIcon>
#include <QList>
#include <QString>
#include <QStringList>

namespace studio {

struct CommandInfo {
    QString id;
    QString category;
    QString title;
    QString signature;
    QString snippet;
    QString description;
    QString parameters;
    QString returns;
    QString example;
    QString notes;
    QColor color;
    // Display group stays «Датчики»; subtype retains the device color and icon.
    QString subtype;
    // Stable second level under «Датчики»; empty for non-sensor commands.
    QString sensorGroup;

    bool isValid() const {
        return !id.isEmpty();
    }
};

class CommandCatalog {
  public:
    static const QList<CommandInfo> &all();
    // Teaching palettes use visible(); all()/find() keep legacy source compatible.
    static const QList<CommandInfo> &visible();
    static bool isVisible(const QString &id);
    // A missing id yields an empty record rather than a dangling reference.
    static CommandInfo find(const QString &id);
    static QString helpHtml(const CommandInfo &command);
    static QString helpHtml(const CommandInfo &command, bool lightTheme);
    static QString highlightedCode(const QString &source);
    static QString highlightedCode(const QString &source, bool lightTheme);
    static bool isLightTheme();
    static QColor displayColor(const QColor &color, bool lightTheme);
    static QStringList completionWords();
    static QColor categoryColor(const QString &category);
    static QIcon icon(const CommandInfo &command, int pixels = 20);
    static QIcon categoryIcon(const QString &category, int pixels = 20);
};

} // namespace studio
