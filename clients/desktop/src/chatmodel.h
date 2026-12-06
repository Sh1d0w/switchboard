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
    // The newest row is an open run of the agent's steps (the row itself shows the activity).
    Q_PROPERTY(bool tailWorking READ tailWorking NOTIFY tailWorkingChanged)

public:
    enum Role { KindRole = Qt::UserRole + 1, TextRole, TitleRole, StatusRole, DetailRole, StreamingRole, TimeRole, MetaRole, FreshRole };

    struct Item {
        QString kind;   // user | reviewreply | assistant | reasoning | tool | work | helper | agent | system | media | artifact | question | error
        QString key;    // message id or tool call id, for in-place updates
        QString text;
        QString title;
        QString status;
        QString detail;
        bool streaming = false;
        qint64 arrived = 0; // ms since epoch when it arrived live; 0 = loaded from history
        qint64 ts = 0;
        QVariantMap meta;
        QStringList aliases; // a work row's other index keys ("tool:<id>", "reasoning:<id>")
        qint64 origin = 0;   // the stored event that made the row (0: one streamed live)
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
    // Rows by the stored event that made them: the view finds the rows it showed again after
    // the model is rebuilt (older history added above them). -1 / 0 when there is none.
    Q_INVOKABLE int rowOf(qint64 origin) const;
    Q_INVOKABLE qint64 originAt(int row) const { return row >= 0 && row < m_items.size() ? m_items.at(row).origin : 0; }

    // Tidy (the default): the agent's tool calls and thinking fold into one "work" row per
    // run of steps, showing what it is doing now and, once done, a summary. Off, every
    // call and thought gets its own row (the debug view). Takes effect on the next load().
    void setTidy(bool tidy) { m_tidy = tidy; }
    bool tidy() const { return m_tidy; }
    bool tailWorking() const { return m_tailWorking; }
    // The helpers started since the user's last message: (chat id, card status).
    QList<QPair<QString, QString>> currentHelpers() const;

    // What a tool call does, in words ("Searching the code"), and what it acts on.
    static QString stage(const QString &kind, const QString &title, const QString &input = QString());
    static QString subject(const QString &kind, const QString &title, const QString &input = QString());
    // Connected tool servers' names by the name agents type ("jira" → "Jira"), for the stage
    // words of switchboard_mcp_call ("Using Jira").
    static void setMcpNames(const QVariantList &servers);
    static QString mcpName(const QString &slug);

    // A chat's timers (its agent asked to be woken later), as the transcript and the header's
    // chip say them. timeSpan: a stretch of time, "under a minute", "12m", "2h 5m" (to the nearest
    // minute). timerNext: when the timer fires next, from now ("in 12m"). timerRepeat: a
    // repeating one's "then every 10m · fired 2 of 12" ("" for a one-off).
    static QString timeSpan(qint64 ms);
    static QString timerNext(const QVariantMap &timer, qint64 now);
    static QString timerRepeat(const QVariantMap &timer);

signals:
    void countChanged();
    void tailWorkingChanged();

private:
    bool applyInto(const QVariantMap &event, bool live);
    int find(const QString &kind, const QString &key) const;
    void append(Item item, bool live);
    void update(int row, bool live);
    bool applyWork(const QString &type, const QVariantMap &p, qint64 ts, bool live);
    int openWorkRow(qint64 ts, bool live);
    void closeWork(bool live);
    void reindex();
    void updateTail();
    void dropAll(bool live);
    bool m_tidy = true;
    bool m_tailWorking = false;

    QVector<Item> m_items;
    // Compaction summaries: an agent message with one of these texts is shown inside its
    // compaction row, not as an answer (events may arrive in either order).
    QSet<QString> m_summaries;
    void removeRow(int row);
    QSet<int> m_pendingRows; // rows with streamed text not yet signalled
    QTimer m_flush;
    QHash<QString, int> m_index; // kind:key -> row
    qint64 m_maxId = 0;          // newest stored event applied (events arrive by history and stream)
    qint64 m_origin = 0;         // the event being applied (its rows' origin)
};
