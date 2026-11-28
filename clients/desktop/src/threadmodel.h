#pragma once

#include <QAbstractListModel>
#include <QVariantMap>

// The sidebar's chat tree. update() diffs against the current rows: unchanged order
// means per-row dataChanged (status lamps animate, scroll position stays); inserts and
// removals use proper row signals so ListView transitions run.
class ThreadModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { IdRole = Qt::UserRole + 1, TitleRole, RoleRole, KindRole, StatusRole, ModelRole, DepthRole, UnreadRole, ParentRole };
    explicit ThreadModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void update(const QVariantList &rows);
    const QVariantList &rows() const { return m_rows; }

private:
    QVariantList m_rows;
};
