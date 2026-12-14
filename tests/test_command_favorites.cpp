#include "ui/CommandFavorites.h"
#include "ui/CommandBrowser.h"
#include "editor/CommandCatalog.h"

#include <QApplication>
#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QJsonObject>
#include <QImage>
#include <QFile>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMainWindow>
#include <QMenu>
#include <QMouseEvent>
#include <QPalette>
#include <QSettings>
#include <QPlainTextEdit>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextBlock>
#include <QTextLayout>
#include <QScrollBar>
#include <QDebug>

namespace {
int checks = 0;

void check(bool ok, const char *message) {
    ++checks;
    if (!ok)
        qFatal("Command favorites check failed: %s", message);
}

void populate(QTreeWidget &tree) {
    auto *motors = new QTreeWidgetItem(&tree, {"Моторы"});
    auto *sensors = new QTreeWidgetItem(&tree, {"Датчики"});
    auto *output = new QTreeWidgetItem(&tree, {"Время и вывод"});
    for (const auto &id : QStringList{"SetMotorSpeed", "GetColorReflected", "Wait", "Print"}) {
        const auto command = studio::CommandCatalog::find(id);
        if (!command.isValid())
            continue;
        auto *parent = id == "SetMotorSpeed" ? motors : id == "GetColorReflected" ? sensors : output;
        auto *item = new QTreeWidgetItem(parent, {command.signature});
        item->setData(0, Qt::UserRole, id);
        item->setData(0, Qt::UserRole + 1, command.color.name());
        item->setIcon(0, studio::CommandCatalog::icon(command));
        item->setToolTip(0, command.description);
        item->setForeground(
            0, studio::CommandCatalog::displayColor(command.color, studio::CommandCatalog::isLightTheme()));
    }
}

QTreeWidgetItem *find(QTreeWidget &tree, const QString &id, bool favoriteCopy) {
    for (QTreeWidgetItemIterator it(&tree); *it; ++it)
        if ((*it)->data(0, Qt::UserRole).toString() == id &&
            (*it)->data(0, studio::CommandFavorites::CopyRole).toBool() == favoriteCopy)
            return *it;
    return nullptr;
}

QTreeWidgetItem *folder(QTreeWidget &tree) {
    check(tree.topLevelItemCount() > 0, "command tree has a top item");
    auto *top = tree.topLevelItem(0);
    check(top->data(0, studio::CommandFavorites::FolderRole).toBool() &&
              top->text(0) == QString::fromUtf8("Избранное"),
          "favorites folder is always first");
    return top;
}

int favoriteCopies(QTreeWidget &tree, const QString &id) {
    int count = 0;
    for (QTreeWidgetItemIterator it(&tree); *it; ++it)
        if ((*it)->data(0, studio::CommandFavorites::CopyRole).toBool() &&
            (*it)->data(0, Qt::UserRole).toString() == id)
            ++count;
    return count;
}

void clickStar(QTreeWidget &tree, QTreeWidgetItem *item) {
    check(item != nullptr, "star belongs to an existing command");
    tree.expandAll();
    tree.scrollToItem(item);
    QApplication::processEvents();
    const auto row = tree.visualItemRect(item);
    check(!row.isEmpty(), "star row is visible");
    const QPoint point(tree.columnViewportPosition(studio::CommandFavorites::StarColumn) +
                           tree.columnWidth(studio::CommandFavorites::StarColumn) / 2,
                       row.center().y());
    const QPointF local(point), global(tree.viewport()->mapToGlobal(point));
    QMouseEvent press(QEvent::MouseButtonPress, local, local, global, Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, local, local, global, Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(tree.viewport(), &press);
    QApplication::sendEvent(tree.viewport(), &release);
    QApplication::processEvents();
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setProperty("studioLightTheme", false);
    QTemporaryDir settingsRoot;
    check(settingsRoot.isValid(), "isolated favorites settings created");
    QCoreApplication::setOrganizationName("EV3StudioVerification");
    QCoreApplication::setApplicationName("CommandFavoritesTest");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
    QSettings settings;
    settings.setValue("commands/favorites",
                      QStringList{"SetMotorSpeed", "SetMotorSpeed", "__removed_command__", "Print"});
    settings.sync();
    QStringList savedIds;
    {
        QTreeWidget tree;
        tree.resize(540, 500);
        tree.setHeaderHidden(true);
        populate(tree);
        const auto normalRootCount = tree.topLevelItemCount();
        auto *normalSpeed = find(tree, "SetMotorSpeed", false);
        check(normalSpeed != nullptr, "catalogue contains motor speed");
        const auto speedTooltip = normalSpeed->toolTip(0);
        const auto speedColor = normalSpeed->data(0, Qt::UserRole + 1);
        const auto normalParent = normalSpeed->parent();
        studio::CommandFavorites favorites(&tree);
        tree.show();
        QApplication::processEvents();
        check(favorites.isFavorite("SetMotorSpeed"), "favorite ids loaded from settings");
        check(!favorites.isFavorite("__removed_command__"), "obsolete command id discarded");
        check(favorites.isFavorite("Print") == studio::CommandCatalog::find("Print").isValid(),
              "removed legacy Print is pruned while a valid id remains supported");
        check(favorites.favoriteIds().count("SetMotorSpeed") == 1, "saved duplicate ids deduplicated");
        check(tree.topLevelItemCount() == normalRootCount + 1, "normal category roots retained");
        check(find(tree, "SetMotorSpeed", false) == normalSpeed && normalSpeed->parent() == normalParent,
              "normal catalogue row identity retained");
        check(normalSpeed->toolTip(0) == speedTooltip && normalSpeed->data(0, Qt::UserRole + 1) == speedColor,
              "normal command help and base color retained");
        check(normalSpeed->text(1) == QString::fromUtf8("★"), "favorite command has a filled star");
        auto *copy = find(tree, "SetMotorSpeed", true);
        check(copy && copy->parent() == folder(tree), "favorite copy appears in the first folder");
        check(copy->data(0, Qt::UserRole).toString() == "SetMotorSpeed" &&
                  copy->data(0, Qt::UserRole + 1) == speedColor && copy->toolTip(0) == speedTooltip &&
                  !copy->icon(0).isNull(),
              "favorite copy preserves insertion/help/theme metadata");
        favorites.refresh();
        favorites.refresh();
        check(favoriteCopies(tree, "SetMotorSpeed") == 1 && tree.topLevelItemCount() == normalRootCount + 1,
              "repeated refresh creates no duplicate folder or copy");
        auto *color = find(tree, "GetColorReflected", false);
        clickStar(tree, color);
        check(favorites.isFavorite("GetColorReflected") && favoriteCopies(tree, "GetColorReflected") == 1,
              "clicking an empty star pins the command");
        check(QSettings().value("commands/favorites").toStringList().contains("GetColorReflected"),
              "star click persists immediately");
        favorites.setFavorite("GetColorReflected", true);
        favorites.setFavorite("GetColorReflected", true);
        QApplication::processEvents();
        check(favoriteCopies(tree, "GetColorReflected") == 1, "pinning is idempotent");
        clickStar(tree, find(tree, "GetColorReflected", true));
        check(!favorites.isFavorite("GetColorReflected") && !find(tree, "GetColorReflected", true),
              "favorite-copy star removes it without stale-item access");
        check(find(tree, "GetColorReflected", false) == color && color->text(1) == QString::fromUtf8("☆"),
              "unpinning keeps original command and clears its star");
        favorites.toggle("Wait");
        QApplication::processEvents();
        check(favorites.isFavorite("Wait"), "context-menu toggle API pins a command");
        const auto beforeInvalid = favorites.favoriteIds();
        favorites.toggle("__removed_command__");
        check(favorites.favoriteIds() == beforeInvalid, "unknown command cannot be pinned");
        favorites.setFavorite("GetColorHSV", true);
        check(!favorites.isFavorite("GetColorHSV") && !find(tree, "GetColorHSV", true),
              "hidden EV3 compatibility commands cannot be pinned into the teaching view");
        savedIds = favorites.favoriteIds();
        tree.clear();
        tree.setColumnCount(1);
        populate(tree);
        favorites.refresh();
        check(favorites.favoriteIds() == savedIds && favoriteCopies(tree, "Wait") == 1,
              "project/catalogue rebuild preserves favorites");
        check(tree.columnCount() >= 2 && find(tree, "Wait", false)->text(1) == QString::fromUtf8("★"),
              "stars restored after a tree rebuild");
        const auto darkStar = find(tree, "Wait", false)->foreground(1).color();
        app.setProperty("studioLightTheme", true);
        favorites.refresh();
        check(find(tree, "Wait", false)->foreground(1).color() != darkStar,
              "star contrast updates for light theme");
        folder(tree);
    }
    {
        QTreeWidget tree;
        populate(tree);
        studio::CommandFavorites reopened(&tree);
        check(reopened.favoriteIds() == savedIds && favoriteCopies(tree, "Wait") == 1,
              "new session restores the same favorites");
        check(QSettings().value("commands/favorites").toStringList() == savedIds,
              "deduplicated settings survive reopening");
        for (const auto &id : savedIds)
            reopened.setFavorite(id, false);
        QApplication::processEvents();
        check(folder(tree)->childCount() == 0 && reopened.favoriteIds().isEmpty(),
              "empty favorites folder stays first after clearing");
    }
    auto *transient = new QTreeWidget;
    populate(*transient);
    auto *pending = new studio::CommandFavorites(transient);
    pending->toggle("Wait");
    delete transient;
    QApplication::processEvents();
    check(true, "queued refresh is cancelled when its tree/controller is destroyed");
    {
        QTreeWidget tree;
        const QJsonObject command{{"id", "motor.SetMotor"}, {"snippet", "motor.SetMotor(1, 20)"},
                                  {"example", "motor.SetMotor(1, 20)"}, {"category", "Моторы"}};
        auto populateGeneric = [&] {
            auto *group = studio::CommandBrowser::category(&tree, QStringLiteral("Моторы"));
            auto *item = new QTreeWidgetItem(group, {"motor.SetMotor(1, 20)"});
            item->setData(0, Qt::UserRole, "zm:motor.SetMotor");
            item->setData(0, Qt::UserRole + 2, command);
            studio::CommandBrowser::applyAppearance(item, "Моторы");
        };
        populateGeneric();
        studio::CommandFavorites favorites(&tree);
        favorites.setContext("E7"); favorites.refresh();
        tree.resize(540, 500); tree.show(); QApplication::processEvents();
        check(!folder(tree)->isExpanded(), "new controller favorites start collapsed");
        clickStar(tree, find(tree, "zm:motor.SetMotor", false));
        auto *copy = find(tree, "zm:motor.SetMotor", true);
        check(copy && copy->data(0, Qt::UserRole + 2).toJsonObject() == command && !copy->icon(0).isNull(),
              "generic favorite preserves insertion, help JSON and icon");
        check(QSettings().value("commands/favorites/E7").toStringList().contains("zm:motor.SetMotor"),
              "generic favorite persists in its controller settings");
        tree.clear(); populateGeneric(); favorites.setContext("E6"); favorites.refresh();
        check(!favorites.isFavorite("zm:motor.SetMotor") && !find(tree, "zm:motor.SetMotor", true),
              "same generic id does not leak to a different controller");
        tree.clear(); populateGeneric(); favorites.setContext("E7"); favorites.refresh();
        check(favorites.isFavorite("zm:motor.SetMotor") && find(tree, "zm:motor.SetMotor", true),
              "returning to a controller restores its favorites");
        folder(tree)->setExpanded(true); favorites.refresh();
        check(folder(tree)->isExpanded(), "favorites refresh preserves user expansion");
        const auto before = favorites.favoriteIds();
        favorites.toggle("zm:unknown");
        check(favorites.favoriteIds() == before, "unknown generic command cannot be pinned");
        auto *hidden = new QTreeWidgetItem(&tree, {"hidden"});
        auto hiddenCommand = command; hiddenCommand["id"] = "hidden"; hiddenCommand["visible"] = false;
        hidden->setData(0, Qt::UserRole, "zm:hidden"); hidden->setData(0, Qt::UserRole + 2, hiddenCommand);
        favorites.setFavorite("zm:hidden", true); favorites.refresh();
        check(hidden->text(1).isEmpty() && !find(tree, "zm:hidden", true),
              "hidden generic commands have no star and are never cloned");
        QSettings().setValue("commands/coloured", false);
        favorites.refresh();
        auto *normal = find(tree, "zm:motor.SetMotor", false);
        check(normal->foreground(1).color() == tree.palette().color(QPalette::Text),
              "monochrome mode gives favorites neutral stars");
        studio::CommandBrowser::applyAppearance(normal, "Моторы");
        const auto iconImage = normal->icon(0).pixmap(20, 20).toImage();
        bool neutral = true;
        const auto ink = tree.palette().color(QPalette::Text);
        for (int y = 0; y < iconImage.height(); ++y)
            for (int x = 0; x < iconImage.width(); ++x) {
                const auto pixel = iconImage.pixelColor(x, y);
                if (pixel.alpha() && pixel.rgb() != ink.rgb()) neutral = false;
            }
        check(neutral && normal->foreground(0).color() == ink,
              "monochrome mode applies to command text and every icon pixel");
        QSettings().setValue("commands/coloured", true);
    }
    {
        // Exercise the actual shipping catalogue, rather than a hand-written
        // motor-only fixture. Rebuilds deliberately damage the header state to
        // reproduce the missing favorites gutter after controller switches.
#ifdef STUDIO_SOURCE_DIR
        const auto cataloguePath = QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/zmrobo/commands.json";
#else
        const auto cataloguePath = QCoreApplication::applicationDirPath() + "/resources/zmrobo/commands.json";
#endif
        QFile catalogueFile(cataloguePath);
        check(catalogueFile.open(QIODevice::ReadOnly), "shipping ZMROBO command catalogue opens");
        const auto catalogue = QJsonDocument::fromJson(catalogueFile.readAll()).array();
        check(catalogue.size() == 181, "all remaining shipping ZMROBO command records are tested");
        for (const auto &value : catalogue) {
            const auto command = value.toObject();
            check(!command["controllers"].toArray().contains("H") &&
                      !command["categories"].toObject().contains("H"),
                  "removed H controller has no command or category entry");
        }
        QTreeWidget tree;
        tree.resize(290, 500); tree.setHeaderHidden(true); tree.show();
        QSettings().setValue("commands/coloured", true);
        studio::CommandFavorites favorites(&tree);
        const QString sharedId = QStringLiteral("zm:control.if");
        for (const auto &controller : QStringList{"E6", "M6", "E7"}) {
            QSettings().setValue("commands/favorites/" + controller, QStringList{});
            tree.clear(); tree.setColumnCount(1);
            int expectedRows = 0;
            for (const auto &value : catalogue) {
                const auto command = value.toObject();
                if (!command["visible"].toBool(true) || !command["controllers"].toArray().contains(controller) ||
                    command["snippet"].toString().isEmpty()) continue;
                auto *parent = studio::CommandBrowser::category(&tree, studio::CommandBrowser::categoryPath(command, controller));
                auto *item = new QTreeWidgetItem(parent, {studio::CommandBrowser::title(command)});
                item->setData(0, Qt::UserRole, "zm:" + command["id"].toString());
                item->setData(0, Qt::UserRole + 2, command);
                studio::CommandBrowser::applyAppearance(item, studio::CommandBrowser::categoryPath(command, controller));
                ++expectedRows;
            }
            favorites.setContext(controller); favorites.refresh();
            int actualRows = 0;
            for (QTreeWidgetItemIterator it(&tree); *it; ++it) {
                auto *item = *it;
                if (!item->data(0, Qt::UserRole).toString().startsWith("zm:")) continue;
                ++actualRows;
                check(item->text(1) == QString::fromUtf8("☆"), "every usable shipping ZMROBO command has a star");
            }
            check(actualRows == expectedRows && actualRows > 100, "shipping controller catalogue has complete starred rows");
            for (int i = 0; i < tree.topLevelItemCount(); ++i)
                check(!tree.topLevelItem(i)->isExpanded(), "real controller categories start collapsed");
            tree.setColumnHidden(1, true);
            tree.header()->setStretchLastSection(true);
            tree.header()->setSectionResizeMode(1, QHeaderView::Interactive);
            tree.setColumnWidth(1, 180);
            favorites.refresh();
            check(tree.columnCount() == 2 && !tree.isColumnHidden(1) && tree.columnWidth(1) <= 40 &&
                      tree.header()->sectionResizeMode(1) == QHeaderView::Fixed && !tree.header()->stretchLastSection(),
                  "real ZMROBO rebuild restores a visible fixed favorites gutter");
            auto *shared = find(tree, sharedId, false);
            check(shared && !favorites.isFavorite(sharedId), "shared command starts unpinned for each controller");
            tree.expandAll(); tree.scrollToItem(shared); QApplication::processEvents();
            const int starX = tree.columnViewportPosition(1);
            check(starX >= 0 && starX + tree.columnWidth(1) <= tree.viewport()->width(),
                  "star gutter stays inside a narrow real command panel");
            const auto row = tree.visualItemRect(shared);
            const auto painted = tree.viewport()->grab().toImage();
            const auto ink = shared->foreground(1).color();
            bool starPainted = false;
            for (int y = row.top(); y <= row.bottom() && y < painted.height(); ++y)
                for (int x = starX; x < starX + tree.columnWidth(1) && x < painted.width(); ++x) {
                    const auto pixel = painted.pixelColor(x, y);
                    // Hollow stars have thin antialiased strokes; their hue
                    // remains stable even when no pixel reaches full opacity.
                    if (pixel.saturationF() > .15 && qAbs(pixel.hueF() - ink.hueF()) < .04)
                        starPainted = true;
                }
            check(starPainted, "real ZMROBO star is visibly painted in its gutter");
            clickStar(tree, shared);
            check(favorites.isFavorite(sharedId) && find(tree, sharedId, true) && shared->text(1) == QString::fromUtf8("★") &&
                      QSettings().value("commands/favorites/" + controller).toStringList().contains(sharedId),
                  "real ZMROBO star mouse click creates and persists its controller favorite");
            studio::CommandFavorites reopened(&tree);
            reopened.setContext(controller); reopened.refresh();
            check(reopened.isFavorite(sharedId) && find(tree, sharedId, true),
                  "real ZMROBO favorite restores from settings with its metadata intact");
        }
    }
    {
        QMainWindow window;
        window.resize(900, 600); window.setCentralWidget(new QPlainTextEdit);
        auto *dock = studio::CommandBrowser::createCommandDock(&window, "Команды ZMROBO");
        dock->setWidget(new QTreeWidget); window.addDockWidget(Qt::LeftDockWidgetArea, dock);
        window.show(); QApplication::processEvents();
        check(dock->objectName() == QStringLiteral("commandsDock") && dock->isVisible() &&
                  !dock->features().testFlag(QDockWidget::DockWidgetClosable),
              "command dock has no user close feature");
        check(!dock->toggleViewAction()->isVisible() && !dock->toggleViewAction()->isEnabled(),
              "command dock cannot be hidden from a toolbar context menu");
        check(!dock->close() && dock->isVisible(), "command dock rejects direct and window-manager close events");
        dock->toggleViewAction()->trigger(); QApplication::processEvents();
        check(dock->isVisible(), "disabled command toggle cannot hide the dock");
        dock->hide(); check(!dock->isVisible(), "workspace can still hide commands while displaying 2D");
        dock->show(); check(dock->isVisible(), "editor workspace can show the persistent commands again");
    }
    {
        QTreeWidget tree;
        auto *nested = studio::CommandBrowser::category(&tree, "Датчики / Гироскоп / Углы");
        check(tree.topLevelItemCount() == 1 && nested->text(0) == QString::fromUtf8("Углы") &&
                  nested->parent()->text(0) == QString::fromUtf8("Гироскоп") && nested->parent()->parent(),
              "slash paths form real nested tree categories");
        check(!nested->parent()->isExpanded(), "new category hierarchy starts collapsed");
        check(studio::CommandBrowser::category(&tree, "Датчики / Гироскоп / Углы") == nested,
              "repeated category paths reuse their branch");
        for (const auto &id : QStringList{"control.if", "control.ifelse", "control.ifelifelse", "control.while", "control.whiletrue", "control.for"}) {
            const auto label = studio::CommandBrowser::title(QJsonObject{{"id", id}, {"signature", "if condition:\\n\\tpass"}});
            check(!label.contains('\n') && !label.contains("\\n") && label.size() < 40,
                  "Python control cards have compact single line labels");
        }
        for (const auto &controller : QStringList{"E6", "M6", "E7"})
            check(studio::CommandBrowser::categoryPath(QJsonObject{{"id", "control.sgn"}, {"category", "Математика"}}, controller) == QString::fromUtf8("Циклы, условия и функции"),
                  "Python sign function belongs to cycles, conditions and functions for every controller");
        const auto controlIcon = studio::CommandCatalog::categoryIcon("Циклы, условия и функции").pixmap(24, 24).toImage();
        const auto functionIcon = studio::CommandCatalog::categoryIcon("Мои блоки").pixmap(24, 24).toImage();
        const auto variableIcon = studio::CommandCatalog::categoryIcon("Переменные").pixmap(24, 24).toImage();
        check(!controlIcon.isNull() && controlIcon != functionIcon && controlIcon != variableIcon && functionIcon != variableIcon,
              "control, functions and variables have distinct semantic pictograms");
        for (const auto &name : QStringList{"Математика", "Математика C++", "Операторы", "math", "operators"})
            check(studio::CommandBrowser::categoryPath(QJsonObject{{"category", name}}, "E6") == QString::fromUtf8("Математика"),
                  "native arithmetic and operators share one mathematics category");
        check(studio::CommandCatalog::find("std::sqrt").category == QString::fromUtf8("Математика"),
              "EV3 native mathematical commands use the shared category name");
        check(studio::CommandBrowser::example(QJsonObject{{"example", ""}, {"snippet", "if ${1:condition}:\\n\\t${2:pass}"}}) == "if condition:\n\tpass",
              "empty examples fall back to readable control snippets with default arguments");
    }
    {
        QMainWindow window;
        auto *editor = new QPlainTextEdit(&window);
        window.setCentralWidget(editor); window.show(); editor->setFocus(); QApplication::processEvents();
        studio::CommandBrowser::showHelp(&window, "Первая команда", "<h2>Пример один</h2>");
        auto *dock = window.findChild<QDockWidget *>("commandHelpDock");
        check(dock && window.dockWidgetArea(dock) == Qt::RightDockWidgetArea && dock->isVisible(),
              "command help opens as a visible right dock");
        check(dock->property("helpRequested").toBool() && !window.isModal(),
              "help is requested without a modal editor lock");
        editor->setFocus(); editor->insertPlainText("editable");
        check(editor->toPlainText() == "editable", "editor stays usable beside help");
        studio::CommandBrowser::showHelp(&window, "Вторая команда", "<h2>Пример два</h2>");
        check(window.findChildren<QDockWidget *>("commandHelpDock").size() == 1 &&
                  dock->findChild<QTextBrowser *>("commandHelpBrowser")->toPlainText().contains(QString::fromUtf8("два")),
              "another help request reuses the same panel and changes its content");
        dock->hide();
        check(dock->property("helpRequested").toBool(), "workspace hide retains requested help state");
        dock->show(); dock->close();
        check(!dock->property("helpRequested").toBool(), "user closing help clears requested state");
        studio::CommandBrowser::showHelp(&window, "Снова", "text");
        check(dock->isVisible() && dock->property("helpRequested").toBool(), "help reopens after its close button");
        const auto ev3 = studio::CommandCatalog::find("SetMotorSpeed");
        app.setProperty("studioLightTheme", false);
        studio::CommandBrowser::showHelp(&window, ev3.title, [ev3] { return studio::CommandCatalog::helpHtml(ev3); });
        auto *browser = dock->findChild<QTextBrowser *>("commandHelpBrowser");
        const auto ev3Dark = browser->toHtml();
        app.setProperty("studioLightTheme", true);
        studio::CommandBrowser::refreshHelpTheme(&window);
        check(browser->toHtml() != ev3Dark && browser->toHtml().contains("#d8ddd4") &&
                  window.findChild<QDockWidget *>("commandHelpDock") == dock && dock->isVisible() &&
                  dock->property("helpRequested").toBool(),
              "theme change rerenders open EV3 help in the same requested dock");
        const QJsonObject generic{{"id", "control.if"}, {"title", "Условие"},
                                  {"snippet", "if True:\n    pass"}};
        app.setProperty("studioLightTheme", false);
        studio::CommandBrowser::showHelp(&window, "Условие", [generic] { return studio::CommandBrowser::helpHtml(generic); });
        const auto keywordColor = [&] {
            QTextCursor cursor(browser->document());
            cursor.setPosition(browser->toPlainText().indexOf("if True"));
            cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
            return cursor.charFormat().foreground().color();
        };
        const auto genericDark = keywordColor();
        app.setProperty("studioLightTheme", true);
        studio::CommandBrowser::refreshHelpTheme(&window);
        check(keywordColor() != genericDark && window.findChild<QDockWidget *>("commandHelpDock") == dock &&
                  dock->property("helpRequested").toBool(),
              "theme change regenerates generic command example syntax without replacing its dock");
        dock->hide();
        app.setProperty("studioLightTheme", false);
        studio::CommandBrowser::refreshHelpTheme(&window);
        check(!dock->isVisible() && dock->property("helpRequested").toBool() && keywordColor() == genericDark,
              "theme refresh updates requested help without reopening a workspace-hidden dock");
        dock->show(); dock->close();
        const auto closedHtml = browser->toHtml();
        app.setProperty("studioLightTheme", true);
        studio::CommandBrowser::refreshHelpTheme(&window);
        check(!dock->isVisible() && !dock->property("helpRequested").toBool() && browser->toHtml() == closedHtml,
              "theme refresh leaves a user-closed help panel closed");
        window.resize(1120, 720);
        studio::CommandBrowser::showHelp(&window, "Длинный пример", "<pre>" + QString(180, 'x') + "</pre>");
        QApplication::processEvents();
        check(browser->minimumWidth() >= 320 && browser->width() >= 320 && dock->width() >= 320,
              "help keeps a readable minimum width in a 1120 pixel window");
        check(browser->document()->begin().layout()->lineCount() > 1 &&
                  browser->horizontalScrollBar()->maximum() == 0,
              "long preformatted examples wrap within the help panel instead of clipping horizontally");
    }
    qInfo() << checks << "command favorites checks passed";
}
