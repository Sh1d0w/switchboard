#include "threadmodel.h"

static const QHash<int, QByteArray> kRoles = {
    {ThreadModel::RowTypeRole, "rowType"}, {ThreadModel::KeyRole, "key"},          {ThreadModel::ProjectRole, "projectId"},
    {ThreadModel::IdRole, "threadId"},     {ThreadModel::TitleRole, "title"},      {ThreadModel::StateRole, "state"},
    {ThreadModel::DepthRole, "depth"},     {ThreadModel::UnreadRole, "unread"},    {ThreadModel::AttentionRole, "attention"},
    {ThreadModel::CountRole, "count"},     {ThreadModel::WorkingRole, "working"},  {ThreadModel::ExpandedRole, "expanded"},
    {ThreadModel::KindRole, "kind"},       {ThreadModel::ModelRole, "modelId"},    {ThreadModel::HiddenRole, "hidden"},
};

QHash<int, QByteArray> ThreadModel::roleNames() const { return kRoles; }

QVariant ThreadModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size() || !kRoles.contains(role))
        return {};
    const QVariant v = m_rows.at(index.row()).toMap().value(QString::fromLatin1(kRoles.value(role)));
    switch (role) { // typed defaults, so QML required properties never see undefined
    case DepthRole: case CountRole: case WorkingRole: case AttentionRole: return v.toInt();
    case UnreadRole: case ExpandedRole: case HiddenRole: return v.toBool();
    default: return v.isValid() ? v : QVariant(QString());
    }
}

static QString keyOf(const QVariant &v) { return v.toMap().value("key").toString(); }

void ThreadModel::update(const QVariantList &rows) {
    bool sameOrder = rows.size() == m_rows.size();
    for (int i = 0; sameOrder && i < rows.size(); ++i)
        sameOrder = keyOf(rows[i]) == keyOf(m_rows[i]);
    auto refresh = [&] {
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i] != m_rows[i]) {
                m_rows[i] = rows[i];
                emit dataChanged(index(i), index(i));
            }
    };
    if (sameOrder) {
        refresh();
        return;
    }
    // A single row added or removed (a new helper, an archive toggle of one row): keep the
    // other delegates and let transitions run.
    const int diff = int(rows.size()) - int(m_rows.size());
    if (diff == 1 || diff == -1) {
        const QVariantList &longer = diff == 1 ? rows : m_rows, &shorter = diff == 1 ? m_rows : rows;
        int at = 0;
        while (at < shorter.size() && keyOf(longer[at]) == keyOf(shorter[at]))
            ++at;
        bool rest = true;
        for (int i = at; rest && i < shorter.size(); ++i)
            rest = keyOf(longer[i + 1]) == keyOf(shorter[i]);
        if (rest) {
            if (diff == 1) {
                beginInsertRows({}, at, at);
                m_rows.insert(at, rows[at]);
                endInsertRows();
            } else {
                beginRemoveRows({}, at, at);
                m_rows.removeAt(at);
                endRemoveRows();
            }
            refresh();
            return;
        }
    }
    beginResetModel();
    m_rows = rows;
    endResetModel();
}
