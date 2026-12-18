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
        bool pending = false; // a text made by deltas whose stored version hasn't come (history has none yet)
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
    // Artifacts that are gone (the user deleted them, here or elsewhere, which no transcript
    // records): their cards stay, marked deleted, as after an agent's delete.
    void markArtifactsDeleted(const QStringList &ids);
    Q_INVOKABLE qint64 originAt(int row) const { return row >= 0 && row < m_items.size() ? m_items.at(row).origin : 0; }
    // A row's kind ("" past either end): pull request rows next to each other draw as one card.
    Q_INVOKABLE QString kindAt(int row) const { return row >= 0 && row < m_items.size() ? m_items.at(row).kind : QString(); }
    // A work row opened to its steps and lines (meta "open"), kept by its first step or line,
    // so it stays open when the transcript is rebuilt.
    Q_INVOKABLE void setWorkOpen(int row, bool open);
    // An advice card opened to all of it (meta "open"), kept by the event that made it,
    // so it stays open when the transcript is rebuilt.
    Q_INVOKABLE void setAdviceOpen(int row, bool open);
    // The user's messages its agent hasn't taken yet (their user_message events: the chat
    // record's "queued"): those bubbles show "Queued" (meta queued) until the agent takes them
    // mid-turn (interjected) or a turn starts with them.
    void setQueued(const QVariantList &events);
    // whether any of these user_message events is still Queued
    bool stillQueued(const QVariantList &events) const;

    // Tidy (the default): the agent's tool calls and thinking fold into one "work" row per
    // run of steps, showing what it is doing now and, once done, a summary. Off, every
    // call and thought gets its own row (the debug view). Takes effect on the next load().
    // Tidy also demotes the agent's narration: a short line of text whose next stored row in
    // the turn is the agent's own tool call ("pytest installed. Running the tests now.") joins
    // the work row (meta "log": its steps and lines in order; "caption": the newest line)
    // instead of being a message. The turn's answer, a long or structured text, and a text right
    // before a question, the chat's own report or a new agent stay messages; a turn's last line
    // with nothing said after it is its answer again. The chat's own report is a card (other
    // agents' messages fold into the run); a short line right after its own report or question,
    // at the turn's end, shows as a dim line under that card (meta "said_after"). History and
    // live build the same rows (switchboard-core: docs/site/reference/client-contract.md, "Narration").
    void setTidy(bool tidy) { m_tidy = tidy; }
    bool tidy() const { return m_tidy; }
    // Short and plain enough to be narration: at most 280 characters (trimmed), no list,
    // heading, table, quote or code block, and not a question (ends in "?").
    static bool narration(const QString &text);
    // Can this tool call make a row of its own (a card, an approval, a line)? A Switchboard
    // tool that might: it neither folds nor keeps the text before it (its row, which may come
    // before or after the call, decides).
    static bool mayMakeRow(const QString &kind, const QString &title);
    bool tailWorking() const { return m_tailWorking; }
    // The helpers started since the user's last message: (chat id, card status).
    QList<QPair<QString, QString>> currentHelpers() const;

    // What a tool call does, in words ("Searching the code"), and what it acts on.
    static QString stage(const QString &kind, const QString &title, const QString &input = QString());
    static QStringList stageWords(); // every word stage() may say: the status pill is sized for them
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
    // How long a command has run: "45s" under a minute, "2m 10s", "1h 5m" (CHAT-019)
    static QString runTime(qint64 ms);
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
    void reindexFrom(int row); // (rows from row on: their places changed)
    void indexRow(int row);
    void updateTail();
    void dropAll(bool live);
    // narration (tidy): the newest text, until what follows it decides. Only stored events
    // decide (history has no progress or deltas): a call's progress folds the text for now, and
    // its stored call confirms that; a stored row or the turn's end coming first undoes it.
    void decideText(bool fold, bool live);
    bool settleTurn(bool live);         // (whether a row changed)
    int foldText(int row, bool live);   // (the note's number)
    int unfoldNote(int n, bool live, bool *joined = nullptr); // the note a message again, where it was (its row)
    void undoProvisional(bool live);
    void syncDeferred(bool live); // (the queued set changed: interrupt_deferred lines' "waiting")
    void dropDeadText(const QString &except, bool live);
    void rekey(const Item &w, const QString &was);
    int findNote(int n, int *at = nullptr) const;
    void insertAt(int row, Item item, bool live);
    bool streamingTail() const;
    int m_text = -1;          // the agent's newest text whose place isn't decided yet (its row)
    bool m_textJoins = false; // it closed the turn's open work row (a fold opens it again)
    QString m_said;           // the card of the chat's own question or report this turn ("kind:key")
    int m_prov = -1;          // a note folded by a call's progress, until its stored call (live)
    int m_lastNote = -1;      // the turn's newest note (its answer, if nothing follows it)
    QHash<QString, QString> m_held; // white space the agent streamed, by message id: no row until it says something
    int m_notes = 0;          // notes numbered as they fold
    bool m_tidy = true;
    bool m_tailWorking = false;

    QVector<Item> m_items;
    // Compaction summaries: an agent message with one of these texts is shown inside its
    // compaction row, not as an answer (events may arrive in either order).
    QSet<QString> m_summaries;
    void removeRow(int row, bool live = true); // (live: signalled; a replay rebuilds in one reset)
    QSet<int> m_pendingRows; // rows with streamed text not yet signalled
    QTimer m_flush;
    QHash<QString, int> m_index; // kind:key -> row
    QSet<qint64> m_queued;       // user_message events still waiting for the agent (setQueued)
    // Documents' previews by the file's sha, as the latest attachment_preview said (the card's
    // own payload says what it was when it was sent): a card made after its event still gets it.
    QHash<QString, QVariantMap> m_previews;
    QVariantMap withPreview(QVariantMap file) const; // (the file's newest preview put in)
    bool applyPreview(const QString &sha, const QVariantMap &preview, bool live);
    qint64 m_maxId = 0;          // newest stored event applied (events arrive by history and stream)
    qint64 m_origin = 0;         // the event being applied (its rows' origin)
    QSet<QString> m_open;        // work rows opened (workId)
    QSet<QString> m_adviceOpen;  // advice cards opened (the event that made them, by id)
    static QString workId(const Item &w);
};
