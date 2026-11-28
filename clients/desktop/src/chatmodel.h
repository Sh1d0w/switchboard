#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QVector>

// The transcript of one chat, built from Switchboard events. Streaming text deltas
// append to the row they belong to (one dataChanged per delta), so a long answer
// streams without re-laying out the whole list.
class ChatModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Role { KindRole = Qt::UserRole + 1, TextRole, TitleRole, StatusRole, DetailRole, StreamingRole, TimeRole, MetaRole, FreshRole };

    struct Item {
        QString kind;   // user | assistant | reasoning | tool | agent | system | media | artifact | question | error
        QString key;    // message id or tool call id, for in-place updates
        QString text;
        QString title;
        QString status;
        QString detail;
        bool streaming = false;
        qint64 arrived = 0; // ms since epoch when it arrived live; 0 = loaded from history
        qint64 ts = 0;
        QVariantMap meta;
    };

    explicit ChatModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : m_items.size(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void clear();
    // Applies one event; returns true if it changed the transcript.
    bool apply(const QVariantMap &event);
    // Replaces everything with a replayed history (one model reset).
    void load(const QVariantList &events);
    const QVector<Item> &items() const { return m_items; }
    // The run ended: no row is streaming any more (e.g. the agent died mid-answer).
    void endStreaming();
    // Applies batched streaming updates now (tests; normally a ~30 fps timer).
    void flushPending();

signals:
    void countChanged();

private:
    bool applyInto(const QVariantMap &event, bool live);
    int find(const QString &kind, const QString &key) const;
    void append(Item item, bool live);
    void update(int row, bool live);

    QVector<Item> m_items;
    // Compaction: the summary message that follows a compaction is shown inside it.
    QString m_compactionKey;          // a compaction waiting for its summary
    QHash<QString, int> m_summaryRow; // summary message id -> its compaction row
    QSet<int> m_pendingRows; // rows with streamed text not yet signalled
    QTimer m_flush;
    QHash<QString, int> m_index; // kind:key -> row
    qint64 m_maxId = 0;          // newest stored event applied (events arrive by history and stream)
};
