#pragma once

#include <QAbstractListModel>
#include <QVariantMap>

// The sidebar as one flat list: project rows, their agents, an archive header, the archive
// search field and archived agents; pending spawns (refused at the agent limit) after a
// project's agents. update() diffs against the current rows by "key".
class ThreadModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role {
        RowTypeRole = Qt::UserRole + 1, KeyRole, ProjectRole, IdRole, TitleRole, StateRole, DepthRole,
        UnreadRole, AttentionRole, CountRole, WorkingRole, ExpandedRole, KindRole, ModelRole,
        HelpersRole, UnsavedRole, PendingRole, DetailRole, SinceRole
    };
    explicit ThreadModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_rows.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void update(const QVariantList &rows);
    const QVariantList &rows() const { return m_rows; }

private:
    QVariantList m_rows;
};
