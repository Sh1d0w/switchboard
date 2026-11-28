#include "threadmodel.h"

QHash<int, QByteArray> ThreadModel::roleNames() const {
    return {{IdRole, "threadId"}, {TitleRole, "title"}, {RoleRole, "role"}, {KindRole, "kind"}, {StatusRole, "status"},
            {ModelRole, "modelId"}, {DepthRole, "depth"}, {UnreadRole, "unread"}, {ParentRole, "parentId"}};
}

QVariant ThreadModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size())
        return {};
    const QVariantMap t = m_rows.at(index.row()).toMap();
    switch (role) {
    case IdRole: return t.value("id");
    case TitleRole: return t.value("title");
    case RoleRole: return t.value("role");
    case KindRole: return t.value("kind");
    case StatusRole: return t.value("status");
    case ModelRole: return t.value("model_id");
    case DepthRole: return t.value("depth").toInt();
    case UnreadRole: return t.value("unread").toBool();
    case ParentRole: return t.value("parent_id");
    }
    return {};
}

static QString idOf(const QVariant &v) { return v.toMap().value("id").toString(); }

void ThreadModel::update(const QVariantList &rows) {
    // Same ids in the same order: only changed rows are signalled.
    bool sameOrder = rows.size() == m_rows.size();
    for (int i = 0; sameOrder && i < rows.size(); ++i)
        sameOrder = idOf(rows[i]) == idOf(m_rows[i]);
    if (sameOrder) {
        for (int i = 0; i < rows.size(); ++i) {
            if (rows[i] != m_rows[i]) {
                m_rows[i] = rows[i];
                emit dataChanged(index(i), index(i));
            }
        }
        return;
    }
    // One row added (the common case: a new chat or helper): insert it in place.
    if (rows.size() == m_rows.size() + 1) {
        int at = 0;
        while (at < m_rows.size() && idOf(rows[at]) == idOf(m_rows[at]))
            ++at;
        bool rest = true;
        for (int i = at; rest && i < m_rows.size(); ++i)
            rest = idOf(rows[i + 1]) == idOf(m_rows[i]);
        if (rest) {
            beginInsertRows({}, at, at);
            m_rows.insert(at, rows[at]);
            endInsertRows();
            for (int i = 0; i < rows.size(); ++i)
                if (rows[i] != m_rows[i]) {
                    m_rows[i] = rows[i];
                    emit dataChanged(index(i), index(i));
                }
            return;
        }
    }
    beginResetModel();
    m_rows = rows;
    endResetModel();
}
