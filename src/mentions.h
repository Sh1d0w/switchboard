#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickTextDocument>
#include <QSyntaxHighlighter>
#include <QVariantList>
#include <QVariantMap>

class QTextDocument;

// @model mentions in a text box: the tokens a message carries ("@Claude Opus 5.5", or
// "@Claude Opus 5.5 · Work" when two accounts have a model of that name), where they are,
// and their look. The text stays plain: the tokens are coloured by this highlighter on the
// box's document, never written into it as markup.
//
//   Mentions { id: mentions; document: input.textDocument; known: backend.models.map(m => m.id) }
//
// In the composer it follows the document's edits: a token moves with the text around it;
// any edit inside one (or one that runs into it, as a letter typed straight after it) makes
// it plain text again and drops it. Backspace and Delete take a token out whole
// (deleteRange). In the transcript it is given the message's mentions (no places: setMentions
// finds them, longest first) and only colours them.
//
// A mention: {model_id, text, start}. The helpers below are pure (and static: the tests call
// them directly); the Q_INVOKABLE ones are their QML face.
//
// It also knows the artifact links a message holds, [Title](artifact:<id>) (what "#" puts in:
// ArtifactPicker.qml). Those are plain text found in the text itself (no list to keep): with
// artifactLinks on they are coloured (the title as a token, the link part muted), Backspace and
// Delete take one out whole, and linkAt says which one is under a place (the bubble opens it).
class Mentions : public QSyntaxHighlighter {
    Q_OBJECT
    Q_PROPERTY(QQuickTextDocument *document READ quickDocument WRITE setQuickDocument NOTIFY documentChanged)
    Q_PROPERTY(QVariantList mentions READ mentions WRITE setMentions NOTIFY mentionsChanged)
    // the models that still exist: a token for any other is drawn as gone
    Q_PROPERTY(QStringList known READ known WRITE setKnown NOTIFY lookChanged)
    Q_PROPERTY(bool checkKnown READ checkKnown WRITE setCheckKnown NOTIFY lookChanged) // (off until the models are loaded)
    Q_PROPERTY(QColor tint READ tint WRITE setTint NOTIFY lookChanged)
    Q_PROPERTY(QColor fill READ fill WRITE setFill NOTIFY lookChanged)
    Q_PROPERTY(QColor goneTint READ goneTint WRITE setGoneTint NOTIFY lookChanged)
    Q_PROPERTY(QColor goneFill READ goneFill WRITE setGoneFill NOTIFY lookChanged)
    // a gone token gets a wavy underline in this colour (the composer: it won't send); none when transparent
    Q_PROPERTY(QColor goneUnderline READ goneUnderline WRITE setGoneUnderline NOTIFY lookChanged)
    // artifact links in the text are coloured, and go whole (off: they're plain text)
    Q_PROPERTY(bool artifactLinks READ artifactLinks WRITE setArtifactLinks NOTIFY lookChanged)
    Q_PROPERTY(QColor linkMuted READ linkMuted WRITE setLinkMuted NOTIFY lookChanged) // the "(artifact:…)" part
    // artifact links are shown as chips (the transcript): only the title, on the token's fill,
    // with room before it for the kind's icon (chipGap, in pixels; the bubble draws the icon
    // there); the brackets are see-through and "(artifact:…)" takes no room (a one-pixel font,
    // its letters drawn back over each other). The text itself
    // is unchanged, so a selection copies the link as it was typed.
    Q_PROPERTY(bool linkChips READ linkChips WRITE setLinkChips NOTIFY lookChanged)
    Q_PROPERTY(qreal chipGap READ chipGap WRITE setChipGap NOTIFY lookChanged)
    // Hex colours in the text get a swatch (HexColors::inPlainText). The last digit of each is
    // given swatchRoom pixels of room after it, where
    // the text item draws the swatch (swatchList says where they are; swatchesMoved when the
    // layout may have moved them). The text itself is unchanged.
    Q_PROPERTY(bool swatches READ swatches WRITE setSwatches NOTIFY lookChanged)
    Q_PROPERTY(qreal swatchRoom READ swatchRoom WRITE setSwatchRoom NOTIFY lookChanged)
    Q_PROPERTY(QVariantList swatchList READ swatchList NOTIFY swatchesChanged) // [{start, end, color}]

public:
    explicit Mentions(QObject *parent = nullptr);

    QQuickTextDocument *quickDocument() const { return m_quick; }
    void setQuickDocument(QQuickTextDocument *doc);
    void setTextDocument(QTextDocument *doc); // (the tests: a plain document)
    QVariantList mentions() const { return m_tokens; }
    // Places the given mentions in the text: ones with a start that still holds there keep
    // it; the rest are found by their text (every place, longest first). Unplaceable: dropped.
    void setMentions(const QVariantList &mentions);
    QStringList known() const { return m_known; }
    void setKnown(const QStringList &k);
    bool checkKnown() const { return m_checkKnown; }
    void setCheckKnown(bool on);
    QColor tint() const { return m_tint; }
    void setTint(const QColor &c) { setColor(m_tint, c); }
    QColor fill() const { return m_fill; }
    void setFill(const QColor &c) { setColor(m_fill, c); }
    QColor goneTint() const { return m_goneTint; }
    void setGoneTint(const QColor &c) { setColor(m_goneTint, c); }
    QColor goneFill() const { return m_goneFill; }
    void setGoneFill(const QColor &c) { setColor(m_goneFill, c); }
    QColor goneUnderline() const { return m_goneUnderline; }
    void setGoneUnderline(const QColor &c) { setColor(m_goneUnderline, c); }
    bool artifactLinks() const { return m_artifactLinks; }
    void setArtifactLinks(bool on);
    bool linkChips() const { return m_linkChips; }
    void setLinkChips(bool on);
    qreal chipGap() const { return m_chipGap; }
    void setChipGap(qreal gap);
    QColor linkMuted() const { return m_linkMuted; }
    void setLinkMuted(const QColor &c) { setColor(m_linkMuted, c); }
    bool swatches() const { return m_swatches; }
    void setSwatches(bool on);
    qreal swatchRoom() const { return m_swatchRoom; }
    void setSwatchRoom(qreal room);
    QVariantList swatchList() const { return m_swatchList; }

    // ---- pure helpers ----
    // An edit that made one text another: old[start, oldEnd) became new[start, oldEnd + delta).
    struct Edit {
        int start, oldEnd, delta;
    };
    static Edit editOf(const QString &oldText, const QString &newText, int hint);
    // The @ the cursor is typing a mention after: {at, query} (at -1: none). An @ opens one at
    // the start of the text, after a space or one of ( [ " ' — not after a letter or digit
    // (an address), not inside a `code span` on its line or a ``` fence, and not more than
    // 40 characters back; the query (from after the @ to the cursor) may hold spaces, not a
    // line break.
    // With trigger '#': the same rules for the artifact picker ("#" at the start, after a space
    // or an opening bracket or quote; "# heading" and "a#b" don't open it).
    static QVariantMap queryAt(const QString &text, int cursor, QChar trigger = QLatin1Char('@'));
    // The token for a model: "@" + its label; then " (" + its name + ")" when another model
    // of the same account has that label (name: its id within the account, always unique
    // there); then " · " + its account when another account has a model of that label.
    // Labels compare case-insensitively. Past 120 characters the label is cut and the model's
    // id, hashed, stands for its name (switchboard-core: client-contract.md, "@model mentions").
    static QString tokenFor(const QString &modelId, const QString &label, const QString &account, bool collides, const QString &name = QString());
    // A model's label as tokens show it: the user's own display name (caps.label_user) whole,
    // exactly as the server keeps it; else the vendor's name (without OpenRouter's "Vendor: "
    // prefix, spaces collapsed); else its name. Android's Mentions.label, value for value.
    static QString labelOf(const QVariantMap &model);
    // Whether token is whole at start of text: the same characters, standing as a word there, as
    // the server sees it ("@Opus 5" isn't whole in "@Opus 5.5" or "@Opus 5-mini").
    static bool holds(const QString &text, const QString &token, int start);
    // Every place each mention's text is whole in text, longest first and never overlapping:
    // [{model_id, text, start}], by start.
    static QVariantList locate(const QString &text, const QVariantList &mentions);
    // The mentions after an edit that made oldText newText (the edit starting at or after
    // hint, -1: anywhere): ones before it stay, ones after it move with it, ones it touched
    // are dropped, and so is any that no longer holds.
    static QVariantList follow(const QString &oldText, const QString &newText, int hint, const QVariantList &tokens);
    // What Backspace (backward) or Delete removes when it touches a token: {start, end} (start
    // -1 when it touches none: the key works as usual). A selection grows to the whole tokens
    // it overlaps.
    static QVariantMap deleteRangeFor(const QVariantList &tokens, int cursor, int selStart, int selEnd, bool backward);
    // What a message sends: [{model_id, text}] for the tokens whole in text, each text once.
    Q_INVOKABLE static QVariantList payloadFor(const QString &text, const QVariantList &tokens);
    // The pickers' matcher (the @ models, the # artifacts): the query's words, any case, a
    // lone "·" dropped; and how a text matches them: -1 when a word isn't in it (every word
    // must be, in any order, anywhere), else a rank, best first: 0 the text starts with the
    // query, 1 every word starts a word of the text, 2 a word is inside one.
    static QStringList wordsOf(const QString &query);
    static int matchRank(const QString &text, const QStringList &words);
    // The mention picker's rows: the models whose label, name or account has every word of
    // the query (matchRank), grouped by account in the accounts' order, at most cap:
    // [{id, provider_id, provider, kind, label, name, token, usable, reason, current}].
    static QVariantList rowsFor(const QVariantList &models, const QVariantList &providers, const QString &query, int cap = 50);

    // ---- artifact links ----
    // The artifact links in text, in order: [{id, title, start, end, titleEnd}] (end: after the
    // closing parenthesis; titleEnd: after "]"). The forms the server notes for the agent
    // (core artifactLinkRe): [Title](artifact:ar_<10 hex>), also artifact://<id>/; the title
    // on one line, at most 300 characters.
    static QVariantList linksIn(const QString &text);
    // The link for an artifact, as the server writes one (core ArtifactLink) and the canvas
    // comment does: the title with [ ] as ( ), on one line, at most 120 characters with "…";
    // the id when it has none.
    static QString linkFor(const QString &title, const QString &id);
    // What a link of linksIn() says: the artifact's own title ([{id, title}]), else (it isn't
    // among them) the link's wording, else its id.
    static QString linkName(const QVariantMap &link, const QVariantList &artifacts);
    // text with each artifact link as its name alone, for a one-line preview.
    static QString named(const QString &text, const QVariantList &artifacts);
    // The artifact picker's rows: the artifacts whose title has every word of the query (the
    // @ picker's matchRank), best rank first, then newest (updated) first, at most cap:
    // [{id, title, kind, version, updated, link}]. Matched on the title as the row shows it (its
    // white space collapsed). The composer asks the backend, over its own list
    // (Backend::artifactRefRows).
    static QVariantList artifactRowsFor(const QVariantList &artifacts, const QString &query, int cap = 50);

    // ---- for QML ----
    Q_INVOKABLE QVariantMap query(const QString &text, int cursor) const; // queryAt, none on a token's own @
    // queryAt for "#": none inside an artifact link or a token, none for a query of digits alone ("#12")
    Q_INVOKABLE QVariantMap refQuery(const QString &text, int cursor) const;
    Q_INVOKABLE QVariantList linksOf(const QString &text) const { return linksIn(text); }
    // the id of the artifact link at a place in the document's text ("" none)
    Q_INVOKABLE QString linkAt(int position) const;
    // (the artifact links count as tokens here when artifactLinks is on)
    Q_INVOKABLE QVariantMap deleteRange(int cursor, int selStart, int selEnd, bool backward) const;
    Q_INVOKABLE QVariantList payload(const QString &text) const { return payloadFor(text, m_tokens); }
    Q_INVOKABLE QVariantList rows(const QVariantList &models, const QVariantList &providers, const QString &query, int cap = 50) const {
        return rowsFor(models, providers, query, cap);
    }
    // a token just put into the text at start
    Q_INVOKABLE void add(const QString &modelId, const QString &text, int start);
    Q_INVOKABLE void clear();

signals:
    void documentChanged();
    void mentionsChanged();
    void lookChanged();
    void chipsMoved(); // the links were coloured again: where their chips are may have changed
    void swatchesChanged();
    void swatchesMoved(); // the colours were laid out again: where their swatches are may have changed

protected:
    void highlightBlock(const QString &text) override;

private:
    void contentsChange(int position, int removed, int added);
    void setColor(QColor &slot, const QColor &c);
    void scheduleRehighlight(); // (once per pass of the event loop, however many changes)
    void changed(const QVariantList &tokens);
    bool isGone(const QString &modelId) const;
    void findSwatches(); // swatchList from the text as it is now

    QPointer<QQuickTextDocument> m_quick;
    QPointer<QTextDocument> m_doc;
    QString m_text; // the document's text as the tokens' places know it
    QVariantList m_tokens;
    QVariantList m_stash;   // the tokens of a text being replaced whole
    QVariantList m_pending; // mentions given that aren't in the text (yet)
    QVariantList m_dropped; // tokens an edit broke, where they were (undo brings them back)
    bool m_rehighlightQueued = false;
    QString m_stashText;
    QStringList m_known;
    bool m_checkKnown = false;
    bool m_artifactLinks = false;
    bool m_linkChips = false;
    bool m_chipsMovedQueued = false;
    qreal m_chipGap = 18;
    bool m_swatches = false;
    qreal m_swatchRoom = 16;
    QVariantList m_swatchList;
    bool m_swatchesMovedQueued = false;
    QColor m_linkMuted{"#787c99"};
    QColor m_tint{"#7aa2f7"}, m_fill{0x7a, 0xa2, 0xf7, 40}, m_goneTint{"#a9b1d6"}, m_goneFill{Qt::transparent}, m_goneUnderline{Qt::transparent};
};
