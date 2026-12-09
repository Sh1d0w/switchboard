#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantList>

// A list for a Repeater or ListView whose rows come from a JS array that is rebuilt on every
// update (backend.rawThreads.filter(...), a reply's rows): bound straight to the array, the
// view drops and remakes every delegate each time, so a hovered row loses its light and fades
// it back in, a tooltip closes and a press is lost while agents work. Here the rows are
// matched by a key: a row that stays keeps its delegate (its modelData is updated in place,
// and only when it differs), and only rows that really come, go or move are touched.
//   Repeater { model: KeyedModel { key: "id"; rows: page.activeChats.slice(0, 8) }
//              delegate: Row_ { required property var modelData } }
// key: the field that names a row, or several joined ("project_id,repo,number"); rows without
// one, and a second row with a key already seen, are keyed by their place.
class KeyedModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QVariantList rows READ rows WRITE setRows NOTIFY rowsChanged)
    Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keyChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    enum Role { DataRole = Qt::UserRole + 1, KeyRole };
    explicit KeyedModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
            return {};
        return role == DataRole ? m_rows[index.row()] : role == KeyRole ? QVariant(m_keys[index.row()]) : QVariant();
    }
    QHash<int, QByteArray> roleNames() const override { return {{DataRole, "modelData"}, {KeyRole, "rowKey"}}; }

    QVariantList rows() const { return m_rows; }
    QString key() const { return m_key; }
    int count() const { return int(m_rows.size()); }
    void setKey(const QString &key) {
        if (key == m_key)
            return;
        m_key = key;
        m_fields = key.split(',', Qt::SkipEmptyParts);
        emit keyChanged();
        const QVariantList now = m_rows; // (a copy: setRows edits m_rows while it reads its argument)
        setRows(now);
    }
    void setRows(const QVariantList &rows) {
        const int before = count();
        QStringList want;
        want.reserve(rows.size());
        QSet<QString> seen;
        for (int i = 0; i < rows.size(); ++i) {
            QString k = keyOf(rows[i]);
            if (k.isEmpty() || seen.contains(k))
                k = QStringLiteral("\x1f#%1").arg(i);
            seen.insert(k);
            want << k;
        }
        for (int i = int(m_keys.size()) - 1; i >= 0; --i) // what's gone first, so the rest don't count as moved
            if (!seen.contains(m_keys[i])) {
                beginRemoveRows({}, i, i);
                m_keys.removeAt(i);
                m_rows.removeAt(i);
                endRemoveRows();
            }
        for (int i = 0; i < want.size(); ++i) {
            if (i < m_keys.size() && m_keys[i] == want[i]) {
                if (m_rows[i] != rows[i]) {
                    m_rows[i] = rows[i];
                    emit dataChanged(index(i), index(i), {DataRole});
                }
                continue;
            }
            const int from = int(m_keys.indexOf(want[i], i + 1));
            if (from > i) {
                beginMoveRows({}, from, from, {}, i);
                m_keys.move(from, i);
                m_rows.move(from, i);
                endMoveRows();
                if (m_rows[i] != rows[i]) {
                    m_rows[i] = rows[i];
                    emit dataChanged(index(i), index(i), {DataRole});
                }
            } else {
                beginInsertRows({}, i, i);
                m_keys.insert(i, want[i]);
                m_rows.insert(i, rows[i]);
                endInsertRows();
            }
        }
        emit rowsChanged();
        if (count() != before)
            emit countChanged();
    }

signals:
    void rowsChanged();
    void keyChanged();
    void countChanged();

private:
    QString keyOf(const QVariant &row) const {
        if (m_fields.isEmpty()) // (a list of plain values: the value names it)
            return row.metaType().id() == QMetaType::QVariantMap ? QString() : row.toString();
        const QVariantMap m = row.toMap();
        QStringList parts;
        bool any = false;
        for (const QString &f : m_fields) {
            const QString v = m.value(f).toString();
            any = any || !v.isEmpty();
            parts << v;
        }
        return any ? parts.join(QChar(0x1f)) : QString();
    }

    QVariantList m_rows;
    QStringList m_keys;
    QString m_key;
    QStringList m_fields;
};
