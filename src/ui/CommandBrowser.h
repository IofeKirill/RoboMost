#pragma once

#include <QColor>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <functional>

class QMainWindow;
class QDockWidget;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;

namespace studio::CommandBrowser {

bool coloured();
// The command catalogue is part of the editor and can only be hidden by a
// workspace change, never by a user close/toggle action.
QDockWidget *createCommandDock(QMainWindow *window, const QString &title);
QPushButton *createScopeButton(QWidget *parent);
bool isBasicTextCommand(const QString &platform, const QString &id);
QString categoryPath(const QJsonObject &command, const QString &controller);
QString title(const QJsonObject &command);
QString example(const QJsonObject &command);
QJsonArray withReference(const QJsonArray &commands, const QString &path);
QTreeWidgetItem *category(QTreeWidget *tree, const QString &path, bool inheritSectionColour = false);
void applyAppearance(QTreeWidgetItem *item, const QString &path, const QColor &color = {});
QString helpHtml(const QJsonObject &command);
void showHelp(QMainWindow *window, const QString &title, const QString &html);
void showHelp(QMainWindow *window, const QString &title, std::function<QString()> renderHtml);
bool isHelpVisible(const QMainWindow *window);
void alignHelpWithCommands(QMainWindow *window);
void refreshHelpTheme(QMainWindow *window);
void clearHelp(QMainWindow *window);

} // namespace studio::CommandBrowser
