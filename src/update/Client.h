#pragma once
class QAction;
class QMenu;
class QWidget;
namespace studio::updates {
QAction *versionAction(QWidget *window);
void addVersionAction(QMenu *menu, QWidget *window);
}
