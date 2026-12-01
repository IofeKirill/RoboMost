#include "CommandFavorites.h"
#include "CommandBrowser.h"
#include "../editor/CommandCatalog.h"

#include <QHeaderView>
#include <QFontMetrics>
#include <QApplication>
#include <QJsonObject>
#include <QMap>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>

namespace studio {
namespace {
QStringList cleaned(const QStringList &saved, bool ev3) {
    QStringList ids;
    for (const auto &id : saved)
        if (!ids.contains(id) && (ev3 ? CommandCatalog::find(id).isValid() :
                                  id.startsWith("zm:") && id.size() > 3))
            ids.append(id);
    return ids;
}
} // namespace

CommandFavorites::CommandFavorites(QTreeWidget *tree, QObject *parent)
    : QObject(parent ? parent : tree), m_tree(tree) {
    reload();
    if (!tree)
        return;
    configureColumns();
    connect(tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int column) {
        if (column == StarColumn && item)
            toggle(item->data(0, Qt::UserRole).toString());
    });
    refresh();
}

QStringList CommandFavorites::favoriteIds() const {
    return m_ids;
}

void CommandFavorites::configureColumns() {
    if (!m_tree) return;
    m_tree->setColumnCount(qMax(m_tree->columnCount(), StarColumn + 1));
    // Catalogue rebuilds may recreate header sections or restore a saved hidden
    // section. Configure the star gutter every time, including controller changes.
    m_tree->setColumnHidden(StarColumn, false);
    auto *header = m_tree->header();
    const int gutter = qMax(28, QFontMetrics(m_tree->font()).horizontalAdvance(QChar(0x2605)) + 12);
    // A hidden header still enforces its platform section minimum (42 px on
    // some styles). The icon-only gutter uses its own logical-pixel size.
    header->setMinimumSectionSize(qMin(header->minimumSectionSize(), gutter));
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->setSectionResizeMode(StarColumn, QHeaderView::Fixed);
    header->resizeSection(StarColumn, gutter);
    if (header->visualIndex(StarColumn) != header->count() - 1)
        header->moveSection(header->visualIndex(StarColumn), header->count() - 1);
}

void CommandFavorites::setContext(const QString &controller) {
    const auto context = controller.isEmpty() ? QStringLiteral("EV3") : controller;
    if (m_controller == context) return;
    m_controller = context;
    reload();
}

QString CommandFavorites::settingsKey() const {
    return m_controller == "EV3" ? QStringLiteral("commands/favorites") :
        QStringLiteral("commands/favorites/") + m_controller;
}

bool CommandFavorites::canFavorite(const QString &id) const {
    if (id.isEmpty()) return false;
    if (m_controller == "EV3") return CommandCatalog::isVisible(id);
    if (!m_tree || !id.startsWith("zm:")) return false;
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it) {
        auto *item = *it;
        if (item->data(0, CopyRole).toBool() || item->data(0, Qt::UserRole).toString() != id) continue;
        const auto command = item->data(0, Qt::UserRole + 2).toJsonObject();
        return !command["snippet"].toString().isEmpty() && command["visible"].toBool(true);
    }
    return false;
}

bool CommandFavorites::isFavorite(const QString &id) const {
    return m_ids.contains(id);
}

void CommandFavorites::reload() {
    QSettings settings;
    settings.sync();
    const auto saved = settings.value(settingsKey()).toStringList();
    const auto ids = cleaned(saved, m_controller == "EV3");
    if (saved != ids) {
        settings.setValue(settingsKey(), ids);
        settings.sync();
    }
    if (m_ids != ids) {
        m_ids = ids;
        emit favoritesChanged(m_ids);
    }
}

void CommandFavorites::setFavorite(const QString &id, bool favorite) {
    if (!canFavorite(id) && !(m_ids.contains(id) && !favorite))
        return;
    reload();
    if (m_ids.contains(id) == favorite)
        return;
    if (favorite)
        m_ids.append(id);
    else
        m_ids.removeAll(id);
    QSettings settings;
    settings.setValue(settingsKey(), m_ids);
    settings.sync();
    emit favoritesChanged(m_ids);
    queueRefresh();
}

void CommandFavorites::toggle(const QString &id) {
    reload();
    setFavorite(id, !m_ids.contains(id));
}

void CommandFavorites::queueRefresh() {
    if (m_refreshQueued)
        return;
    m_refreshQueued = true;
    // Removing a favorite copy must not destroy the item during its itemClicked signal.
    QTimer::singleShot(0, this, [this] {
        m_refreshQueued = false;
        refresh();
    });
}

void CommandFavorites::updateStar(QTreeWidgetItem *item) const {
    const auto id = item->data(0, Qt::UserRole).toString();
    if (!canFavorite(id)) {
        item->setText(StarColumn, {});
        return;
    }
    const bool selected = m_ids.contains(id);
    const auto text = selected ? tr("Убрать из избранного") : tr("Добавить в избранное");
    item->setText(StarColumn, selected ? QStringLiteral("★") : QStringLiteral("☆"));
    item->setTextAlignment(StarColumn, Qt::AlignCenter);
    item->setForeground(StarColumn, !CommandBrowser::coloured() ? QApplication::palette().color(QPalette::Text) :
                        CommandCatalog::isLightTheme() ? QColor("#956600") : QColor("#e5bb55"));
    item->setToolTip(StarColumn, text);
    item->setData(StarColumn, Qt::AccessibleTextRole, text);
}

void CommandFavorites::refresh() {
    reload();
    if (!m_tree)
        return;
    configureColumns();
    QSignalBlocker blocked(m_tree);
    const auto current = m_tree->currentItem();
    const bool restoreCopy = current && current->data(0, CopyRole).toBool();
    const auto selectedId = current ? current->data(0, Qt::UserRole).toString() : QString{};
    QMap<QString, QTreeWidgetItem *> originals;
    QTreeWidgetItemIterator it(m_tree);
    while (*it) {
        auto *item = *it;
        if (!item->data(0, CopyRole).toBool()) {
            const auto id = item->data(0, Qt::UserRole).toString();
            if (canFavorite(id))
                originals.insert(id, item);
            updateStar(item);
        }
        ++it;
    }
    bool expanded = false;
    for (int index = m_tree->topLevelItemCount() - 1; index >= 0; --index) {
        const auto item = m_tree->topLevelItem(index);
        if (item->data(0, FolderRole).toBool()) {
            expanded = item->isExpanded();
            delete m_tree->takeTopLevelItem(index);
        }
    }
    auto *group = new QTreeWidgetItem(QStringList{tr("Избранное")});
    group->setData(0, FolderRole, true);
    CommandBrowser::applyAppearance(group, QStringLiteral("Избранное"), QColor("#e5bb55"));
    auto font = group->font(0);
    font.setBold(true);
    group->setFont(0, font);
    group->setToolTip(
        0, tr("Нажми звёздочку у команды, чтобы добавить её сюда. Избранное сохраняется отдельно для каждого контроллера."));
    m_tree->insertTopLevelItem(0, group);
    QTreeWidgetItem *selectedCopy = nullptr;
    for (const auto &id : m_ids) {
        auto *original = originals.value(id, nullptr);
        if (!original)
            continue; // Do not revive commands hidden or absent in this catalogue view.
        auto *copy = original->clone();
        copy->setData(0, CopyRole, true);
        group->addChild(copy);
        copy->setHidden(false);
        updateStar(copy);
        if (id == selectedId)
            selectedCopy = copy;
    }
    group->setExpanded(expanded);
    if (restoreCopy)
        m_tree->setCurrentItem(selectedCopy ? selectedCopy : originals.value(selectedId, nullptr));
}
} // namespace studio
