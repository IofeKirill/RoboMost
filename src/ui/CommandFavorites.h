#pragma once

#include <QObject>
#include <QPointer>
#include <QStringList>

class QTreeWidget;
class QTreeWidgetItem;

namespace studio {

// Adds a favorites view to an existing command catalogue without owning its normal rows.
class CommandFavorites final : public QObject {
    Q_OBJECT
  public:
    static constexpr int FolderRole = Qt::UserRole + 40;
    static constexpr int CopyRole = Qt::UserRole + 41;
    static constexpr int StarColumn = 1;

    explicit CommandFavorites(QTreeWidget *tree, QObject *parent = nullptr);
    // Switch after populating the controller's normal catalogue rows.
    void setContext(const QString &controller);
    QStringList favoriteIds() const;
    bool isFavorite(const QString &id) const;
    void setFavorite(const QString &id, bool favorite);
    void toggle(const QString &id);

  public slots:
    // Call after populating/rebuilding normal rows or changing the theme.
    void refresh();

  signals:
    void favoritesChanged(const QStringList &ids);

  private:
    QPointer<QTreeWidget> m_tree;
    QStringList m_ids;
    QString m_controller = QStringLiteral("EV3");
    bool m_refreshQueued = false;
    void configureColumns();
    void reload();
    void queueRefresh();
    void updateStar(QTreeWidgetItem *item) const;
    QString settingsKey() const;
    bool canFavorite(const QString &id) const;
};

} // namespace studio
