#include "threadmodel.h"

static const QHash<int, QByteArray> kRoles = {
    {ThreadModel::RowTypeRole, "rowType"}, {ThreadModel::KeyRole, "key"},          {ThreadModel::ProjectRole, "projectId"},
    {ThreadModel::IdRole, "threadId"},     {ThreadModel::TitleRole, "title"},      {ThreadModel::StateRole, "agentState"},
    {ThreadModel::DepthRole, "depth"},     {ThreadModel::UnreadRole, "unread"},    {ThreadModel::AttentionRole, "attention"},
    {ThreadModel::CountRole, "count"},     {ThreadModel::WorkingRole, "working"},  {ThreadModel::ExpandedRole, "expanded"},
    {ThreadModel::KindRole, "kind"},       {ThreadModel::ModelRole, "modelId"},
    {ThreadModel::HelpersRole, "helpers"}, {ThreadModel::UnsavedRole, "unsaved"},
    {ThreadModel::PendingRole, "pendingId"}, {ThreadModel::DetailRole, "detail"}, {ThreadModel::SinceRole, "since"},
};

QHash<int, QByteArray> ThreadModel::roleNames() const { return kRoles; }

QVariant ThreadModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_rows.size() || !kRoles.contains(role))
        return {};
    const QVariant v = m_rows.at(index.row()).toMap().value(QString::fromLatin1(kRoles.value(role)));
    switch (role) { // typed defaults, so QML required properties never see undefined
    case DepthRole: case CountRole: case WorkingRole: case AttentionRole: case HelpersRole: return v.toInt();
    case UnreadRole: case ExpandedRole: case UnsavedRole: return v.toBool();
    case SinceRole: return v.toDouble(); // (ms since the epoch: past an int)
    default: return v.isValid() ? v : QVariant(QString());
    }
}

static QString keyOf(const QVariant &v) { return v.toMap().value("key").toString(); }

// Rows are matched by key. Rows that left are removed and new ones inserted, each with its
// own signal, so delegates (and the archive search field's focus) survive; changed rows get
// dataChanged. Only a reorder of rows present in both lists resets the model.
void ThreadModel::update(const QVariantList &rows) {
    QHash<QString, int> newIndex;
    for (int i = 0; i < rows.size(); ++i)
        newIndex.insert(keyOf(rows[i]), i);
    int last = -1;
    for (const QVariant &r : std::as_const(m_rows)) {
        const int at = newIndex.value(keyOf(r), -1);
        if (at < 0)
            continue;
        if (at < last) { // reordered
            beginResetModel();
            m_rows = rows;
            endResetModel();
            return;
        }
        last = at;
    }
    for (int i = int(m_rows.size()) - 1; i >= 0; --i)
        if (!newIndex.contains(keyOf(m_rows[i]))) {
            beginRemoveRows({}, i, i);
            m_rows.removeAt(i);
            endRemoveRows();
        }
    // m_rows is now an ordered subsequence of rows: a mismatch at i is a new row.
    for (int i = 0; i < rows.size(); ++i) {
        if (i < m_rows.size() && keyOf(m_rows[i]) == keyOf(rows[i])) {
            if (m_rows[i] != rows[i]) {
                m_rows[i] = rows[i];
                emit dataChanged(index(i), index(i));
            }
            continue;
        }
        beginInsertRows({}, i, i);
        m_rows.insert(i, rows[i]);
        endInsertRows();
    }
}
