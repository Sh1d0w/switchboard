#include "browsercontrol.h"
#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QPointer>
#include <QRegularExpression>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString errorOf(const QByteArray &body) {
    return QJsonDocument::fromJson(body).object().value("error").toString().trimmed();
}

// the contract's key table (switchboard-core: internal/sidecar/browserinput.go): character keys…
bool characterCode(const QString &code) {
    static const QSet<QString> named{"Minus", "Equal", "BracketLeft", "BracketRight", "Backslash", "Semicolon", "Quote", "Backquote",
                                     "Comma", "Period", "Slash", "IntlBackslash", "Space"};
    return (code.size() == 4 && code.startsWith("Key")) || (code.size() == 6 && code.startsWith("Digit")) || named.contains(code);
}

// a modifier's code without its side (ShiftLeft and ShiftRight are one key's two places)
QString sideless(const QString &code) {
    for (const char *m : {"Shift", "Control", "Alt", "Meta"})
        if (code.startsWith(QLatin1String(m)))
            return QLatin1String(m);
    return code;
}

// one printable character (a surrogate pair is one)
bool printable(const QString &s) {
    if (s.isEmpty() || s.size() > 2)
        return false;
    const uint c = s.size() == 2 ? QChar::surrogateToUcs4(s[0], s[1]) : s[0].unicode();
    if (s.size() == 2 && !(s[0].isHighSurrogate() && s[1].isLowSurrogate()))
        return false;
    return c == ' ' || (QChar::isPrint(c) && c >= 0x20);
}
} // namespace

BrowserControl::BrowserControl(QObject *parent) : QObject(parent) {
    m_flush.setSingleShot(true);
    connect(&m_flush, &QTimer::timeout, this, &BrowserControl::flush);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &BrowserControl::idleChanged);
}

int BrowserControl::idleLeft() const {
    if (!on())
        return 0;
    return std::max(0, m_idle - int((nowMs() - m_idleAt) / 1000));
}

void BrowserControl::setState(const QString &s) {
    if (s == m_state)
        return;
    m_state = s;
    if (on())
        m_tick.start();
    else
        m_tick.stop();
    emit changed();
    emit idleChanged();
}

void BrowserControl::setError(const QString &e) {
    if (e == m_error)
        return;
    m_error = e;
    emit changed();
}

// POST …/browser/control: the answer's status and JSON to `done` (none once this is gone)
void BrowserControl::control(const QJsonObject &body, std::function<void(int, const QJsonObject &)> done) {
    if (!m_send)
        return done(0, {});
    QPointer<BrowserControl> self(this);
    m_send("control", QJsonDocument(body).toJson(QJsonDocument::Compact), [self, done](int status, const QByteArray &answer) {
        if (self)
            done(status, QJsonDocument::fromJson(answer).object());
    });
}

void BrowserControl::take() {
    if (m_state != QLatin1String("off"))
        return;
    if (m_viewer.isEmpty())
        return setError(tr("Wait for the page's picture, then take control."));
    setError({});
    setState("taking");
    const QJsonObject body{{"action", "take"}, {"viewer", m_viewer}};
    const int take = ++m_takes;
    control(body, [this, take](int status, const QJsonObject &o) {
        if (take != m_takes || m_state != QLatin1String("taking")) {
            // (the view moved on while the server was taking it: hidden, ended, another chat. A
            // hold it gave all the same isn't kept)
            if (status == 200 && !o.value("control").toString().isEmpty())
                control({{"action", "release"}, {"control", o.value("control").toString()}}, [](int, const QJsonObject &) {});
            return;
        }
        if (status == 200 && !o.value("control").toString().isEmpty()) {
            m_token = o.value("control").toString();
            m_goneAt = goneAtForTests = 0;
            ++m_hold;
            m_inFlight = false;
            m_seq = 0;
            m_at = QPointF(-1, -1); // (the page is told where the pointer is again)
            m_idle = o.value("idle_s").toInt(idleFull);
            m_idleAt = m_takenAt = nowMs();
            m_held = m_cYou = true;
            m_ended.clear();
            m_queue = {};
            setState("on");
            return;
        }
        setState("off");
        setError(status == 0 ? tr("The server didn't answer. Try again.") : o.value("error").toString().trimmed().isEmpty() ? tr("Couldn't take control (%1).").arg(status) : o.value("error").toString().trimmed());
    });
}

void BrowserControl::handBack(const QString &why) {
    if (m_token.isEmpty() && m_state == QLatin1String("taking")) { // (a take on its way: its answer is handed back)
        ++m_takes;
        setState("off");
        return;
    }
    if (m_token.isEmpty() || m_state == QLatin1String("releasing"))
        return;
    const QString token = m_token;
    m_token.clear();
    ++m_hold;
    m_goneAt = goneAtForTests = 0;
    ++m_takes; // (a reconnect's take again, on its way: its answer isn't this hold's any more)
    m_inFlight = false;
    m_queue = {};
    m_keys.clear();
    m_buttons.clear();
    m_flush.stop();
    m_held = m_cYou = false; // (this app's hold, over: a C says if another viewer's comes)
    m_ended = why.isEmpty() ? tr("you handed it back") : why;
    m_error.clear();
    setState("releasing");
    control({{"action", "release"}, {"control", token}}, [this](int, const QJsonObject &) {
        if (m_state == QLatin1String("releasing"))
            setState("off");
    });
}

void BrowserControl::lost(const QString &why) {
    m_token.clear();
    ++m_hold;
    m_goneAt = goneAtForTests = 0;
    ++m_takes;
    m_inFlight = false;
    m_queue = {};
    m_keys.clear();
    m_buttons.clear();
    m_flush.stop();
    m_held = m_cYou = false; // (this app's hold, over: a C says if another viewer's comes)
    m_ended = why;
    m_error.clear(); // (a 429's words were about the hold that's over)
    setState("off");
    emit changed();
}

void BrowserControl::setViewer(const QString &viewer) {
    if (viewer.isEmpty() || viewer == m_viewer)
        return;
    m_viewer = viewer;
    if (m_token.isEmpty())
        setError({}); // (a refused take's words were about the stream before)
    // a reconnect's stream (within 10 s, the hold is kept): taken again with the token
    if (m_token.isEmpty() || m_state == QLatin1String("releasing"))
        return;
    // gone longer than the server keeps a hold for its stream: it ended there (the agent was told
    // it has its browser back), and a take with the old token would be answered with a new hold,
    // one the user didn't ask for
    const qint64 goneAt = goneAtForTests ? goneAtForTests : m_goneAt;
    if (goneAt > 0 && nowMs() - goneAt > goneMs)
        return lost(tr("your view of the browser closed"));
    setState("taking");
    const int take = ++m_takes;
    control({{"action", "take"}, {"viewer", viewer}, {"control", m_token}}, [this, take](int status, const QJsonObject &o) {
        if (take != m_takes || m_state != QLatin1String("taking"))
            return;
        if (status == 200 && !o.value("control").toString().isEmpty()) {
            m_token = o.value("control").toString(); // (the same one; another if the hold lapsed just now: never left behind)
            m_goneAt = goneAtForTests = 0;
            // the server counts again from a take, so a message of before it, still to be tried
            // again with its old seq, is dropped here: sent now, it would put the server's count
            // past every message that follows
            ++m_hold;
            m_inFlight = false;
            m_seq = 0;
            m_idle = o.value("idle_s").toInt(idleFull);
            m_idleAt = m_takenAt = nowMs();
            m_held = m_cYou = true;
            setState("on");
            schedule();
            return;
        }
        lost(o.value("error").toString().trimmed().isEmpty() ? tr("the connection to the browser dropped") : o.value("error").toString().trimmed());
    });
}

void BrowserControl::streamGone() {
    if (!m_token.isEmpty() && m_goneAt == 0)
        m_goneAt = nowMs();
}

void BrowserControl::setFrame(qint64 n, int width, int height) {
    if (n != m_n && m_n >= 0) {
        m_queue = {}; // (made on the picture before: never sent to another page)
        // the server lets go of every key and button held on the old picture: their ups aren't sent
        m_keys.clear();
        m_buttons.clear();
    }
    m_n = n;
    m_w = width;
    m_h = height;
}

void BrowserControl::takeC(const QVariantMap &c) {
    const bool held = c.value("held").toBool(), you = c.value("you").toBool();
    const QString reason = c.value("reason").toString().trimmed();
    m_held = held;
    m_cYou = held && you;
    if (c.contains("idle_s")) {
        m_idle = c.value("idle_s").toInt();
        m_idleAt = nowMs();
    }
    // this app's hold is over: the record says why (a record written before the take can still
    // come just after it: one without a reason counts only once the take is 3 s old)
    if (!m_token.isEmpty() && m_state == QLatin1String("on") && !you && (!reason.isEmpty() || nowMs() - m_takenAt > 3000)) {
        lost(!reason.isEmpty() ? reason : held ? tr("another viewer is in control") : tr("control ended"));
        m_held = held; // (another viewer's hold, if the record says one)
        emit changed();
        return;
    }
    // a reason goes only to the stream that held control (once): it's why this app's ended, the
    // server's own words, better than a 409's ("you're not in control") that can come first
    if (!reason.isEmpty() && m_token.isEmpty())
        m_ended = reason;
    else if (held && !you && m_token.isEmpty())
        m_ended.clear(); // (another viewer's hold says the rest)
    emit changed();
    emit idleChanged();
}

void BrowserControl::streamEnded(const QString &reason) {
    m_held = m_cYou = false;
    m_viewer.clear();
    if (!m_token.isEmpty())
        return lost(reason);
    if (m_state == QLatin1String("taking")) { // (a take on its way: its answer is handed back)
        ++m_takes;
        setState("off");
    }
    emit changed();
}

// ---- the user's input: nothing unless this app holds control ----

void BrowserControl::queue(const QJsonObject &ev, bool mergeMove) {
    if (!holding())
        return;
    if (mergeMove && !m_queue.isEmpty()) {
        const QJsonObject last = m_queue.last().toObject();
        if (last.value("type") == ev.value("type") && last.value("type") == QLatin1String("move")) {
            m_queue[m_queue.size() - 1] = ev;
            return schedule();
        }
        if (last.value("type") == QLatin1String("wheel") && ev.value("type") == QLatin1String("wheel") && last.value("mods") == ev.value("mods")) {
            QJsonObject sum = ev;
            sum["dx"] = std::clamp(last.value("dx").toDouble() + ev.value("dx").toDouble(), -10000.0, 10000.0);
            sum["dy"] = std::clamp(last.value("dy").toDouble() + ev.value("dy").toDouble(), -10000.0, 10000.0);
            m_queue[m_queue.size() - 1] = sum;
            return schedule();
        }
    }
    m_queue.append(ev);
    schedule();
}

void BrowserControl::schedule() {
    if (m_inFlight || m_flush.isActive() || m_queue.isEmpty() || !on())
        return;
    m_flush.start(int(std::max<qint64>(0, gapMs - (nowMs() - m_lastSent))));
}

void BrowserControl::flush() {
    if (m_inFlight || m_queue.isEmpty() || !on() || !m_send)
        return;
    QJsonArray events;
    while (!m_queue.isEmpty() && events.size() < eventsMax) {
        events.append(m_queue.first());
        m_queue.removeFirst();
    }
    QJsonObject msg{{"control", m_token}, {"seq", double(m_seq + 1)}, {"m", double(m_n)}, {"events", events}};
    QByteArray bytes = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    while (bytes.size() > messageMax && events.size() > 1) { // (the rest goes in the next)
        m_queue.prepend(events.last());
        events.removeLast();
        msg["events"] = events;
        bytes = QJsonDocument(msg).toJson(QJsonDocument::Compact);
    }
    if (bytes.size() > messageMax) { // (one event past it: can't be, text is 16 KB at most)
        setError(tr("That was too much at once to send."));
        return schedule();
    }
    ++m_seq;
    sentForTests << msg;
    m_inFlight = true;
    m_lastSent = nowMs();
    m_idle = idleFull; // (each message starts the 5 minutes again)
    m_idleAt = m_lastSent;
    emit idleChanged();
    QPointer<BrowserControl> self(this);
    const int hold = m_hold;
    m_send("input", bytes, [self, bytes, hold](int status, const QByteArray &body) {
        if (self && self->m_hold == hold) // (else an older hold's: nothing of it counts)
            self->answered(status, body, bytes, 0);
    });
}

void BrowserControl::answered(int status, const QByteArray &body, const QByteArray &sent, int tries) {
    if (status == 0 && tries < 3 && on()) { // (not reached: the same message again, its seq kept: never done twice)
        QPointer<BrowserControl> self(this);
        const int hold = m_hold;
        QTimer::singleShot(250 * (tries + 1), this, [self, sent, tries, hold] {
            if (!self || self->m_hold != hold)
                return;
            if (!self->on()) { // (being taken again after a reconnect: not sent with its old seq)
                self->m_inFlight = false;
                return;
            }
            self->m_send("input", sent, [self, sent, tries, hold](int st, const QByteArray &b) {
                if (self && self->m_hold == hold)
                    self->answered(st, b, sent, tries + 1);
            });
        });
        return;
    }
    m_inFlight = false;
    const QString err = errorOf(body);
    if (status == 204 || status == 200) {
        if (!m_error.isEmpty())
            setError({});
    } else if (status == 409) { // not in control any more: stop sending, say so
        return lost(err.isEmpty() ? tr("you're not in control") : err);
    } else if (status == 0) {
        setError(tr("The server isn't answering: what you did last may not have reached the page."));
    } else { // 429 too fast, too much text; 400 a message it can't take: dropped, said
        setError(err.isEmpty() ? tr("The page didn't take that (%1).").arg(status) : err);
    }
    schedule();
}

void BrowserControl::move(double x, double y, int mods) {
    // (Qt Quick repeats a hover where the pointer rests, once a frame: the page has it already)
    if (!holding() || (QPointF(x, y) == m_at && mods == m_atMods))
        return;
    m_at = QPointF(x, y);
    m_atMods = mods;
    QJsonObject ev{{"type", "move"}, {"x", x}, {"y", y}};
    if (mods)
        ev["mods"] = mods;
    queue(ev, true);
}

void BrowserControl::button(bool down, double x, double y, const QString &button, int count, int mods) {
    if (!holding())
        return;
    if (down)
        m_buttons.insert(button, QPointF(x, y));
    else if (!m_buttons.remove(button))
        return; // (its down wasn't sent)
    m_at = QPointF(x, y);
    QJsonObject ev{{"type", down ? "down" : "up"}, {"x", x}, {"y", y}, {"button", button}};
    if (count > 1)
        ev["count"] = std::min(count, 3);
    if (mods)
        ev["mods"] = mods;
    queue(ev);
}

void BrowserControl::wheel(double x, double y, double dx, double dy, int mods) {
    if (!holding() || (dx == 0 && dy == 0))
        return;
    QJsonObject ev{{"type", "wheel"}, {"x", x}, {"y", y}, {"dx", std::clamp(dx, -10000.0, 10000.0)}, {"dy", std::clamp(dy, -10000.0, 10000.0)}};
    if (mods)
        ev["mods"] = mods;
    queue(ev, true);
}

void BrowserControl::key(bool down, const QString &code, const QString &key, int mods, bool repeat) {
    if (!holding() || code.isEmpty())
        return;
    if (down)
        m_keys.insert(code);
    else if (!m_keys.remove(code))
        return; // (its down wasn't sent)
    QJsonObject ev{{"type", "key"}, {"down", down}, {"code", code}};
    if (!key.isEmpty() && characterCode(code))
        ev["key"] = key;
    if (mods)
        ev["mods"] = mods;
    if (repeat && down)
        ev["repeat"] = true;
    queue(ev);
}

void BrowserControl::text(const QString &text) {
    if (!holding() || text.isEmpty())
        return;
    if (text.toUtf8().size() > textMax)
        return setError(tr("Too long to type at once: 16 KB at most."));
    queue({{"type", "text"}, {"text", text}});
}

QString BrowserControl::paste(const QString &text) {
    if (!holding())
        return tr("Take control first.");
    if (text.isEmpty())
        return tr("The clipboard has no text.");
    const QJsonObject ev{{"type", "text"}, {"text", text}, {"paste", true}};
    // (16 KB of UTF-8 a text event; a message, 128 KB as sent, holds it whatever its escapes)
    if (text.toUtf8().size() > textMax) {
        const QString why = tr("Too long to paste: 16 KB at most at once.");
        setError(why);
        return why;
    }
    queue(ev);
    return {};
}

QString BrowserControl::pasteClipboard() {
    return paste(QGuiApplication::clipboard()->text());
}

void BrowserControl::nav(const QString &to) {
    if (to == QLatin1String("back") || to == QLatin1String("forward") || to == QLatin1String("reload"))
        queue({{"type", "nav"}, {"to", to}});
}

QString BrowserControl::go(const QString &typed) {
    if (!holding())
        return tr("Take control first.");
    QString why;
    const QString url = address(typed, &why);
    if (url.isEmpty())
        return why;
    queue({{"type", "go"}, {"url", url}});
    return {};
}

void BrowserControl::answerDialog(bool accept, const QString &text) {
    QJsonObject ev{{"type", "dialog"}, {"accept", accept}};
    if (!text.isEmpty())
        ev["text"] = clipped(text, urlMax); // (a prompt's answer: 4 KB of UTF-8 at most)
    queue(ev);
}

void BrowserControl::releaseHeld() {
    if (!holding()) {
        m_keys.clear();
        m_buttons.clear();
        return;
    }
    const QStringList keys(m_keys.begin(), m_keys.end());
    for (const QString &code : keys)
        key(false, code, {}, 0, false);
    const QStringList buttons(m_buttons.keyBegin(), m_buttons.keyEnd());
    for (const QString &b : buttons) {
        const QPointF at = m_buttons.value(b);
        button(false, at.x(), at.y(), b, 1, 0);
    }
}

QString BrowserControl::clipped(const QString &text, int bytes) {
    const QByteArray utf8 = text.toUtf8();
    if (utf8.size() <= bytes)
        return text;
    int end = std::max(0, bytes);
    while (end > 0 && (uchar(utf8[end]) & 0xC0) == 0x80) // (not inside a character)
        --end;
    return QString::fromUtf8(utf8.constData(), end);
}

// ---- Qt's events as the contract's ----

int BrowserControl::modsOf(Qt::KeyboardModifiers m) {
    return (m & Qt::AltModifier ? Alt : 0) | (m & Qt::ControlModifier ? Ctrl : 0) | (m & Qt::MetaModifier ? Meta : 0) | (m & Qt::ShiftModifier ? Shift : 0);
}

// Linux's input event codes (XKB keycodes are these + 8): the physical key, whatever the layout
QString BrowserControl::codeOfScan(quint32 xkb) {
    if (xkb < 8)
        return {};
    const quint32 ev = xkb - 8;
    static const QHash<quint32, QString> table = [] {
        QHash<quint32, QString> t{{1, "Escape"}, {12, "Minus"}, {13, "Equal"}, {14, "Backspace"}, {15, "Tab"}, {26, "BracketLeft"}, {27, "BracketRight"},
                                  {28, "Enter"}, {29, "ControlLeft"}, {39, "Semicolon"}, {40, "Quote"}, {41, "Backquote"}, {42, "ShiftLeft"}, {43, "Backslash"},
                                  {51, "Comma"}, {52, "Period"}, {53, "Slash"}, {54, "ShiftRight"}, {56, "AltLeft"}, {57, "Space"}, {86, "IntlBackslash"},
                                  {87, "F11"}, {88, "F12"}, {96, "Enter"}, {97, "ControlRight"}, {102, "Home"}, {103, "ArrowUp"}, {104, "PageUp"},
                                  {105, "ArrowLeft"}, {106, "ArrowRight"}, {107, "End"}, {108, "ArrowDown"}, {109, "PageDown"}, {110, "Insert"},
                                  {111, "Delete"}, {125, "MetaLeft"}, {126, "MetaRight"}};
        const char *digits = "1234567890";
        for (int i = 0; i < 10; ++i)
            t.insert(2 + i, QStringLiteral("Digit") + QLatin1Char(digits[i]));
        const char *rows[] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
        const quint32 starts[] = {16, 30, 44};
        for (int r = 0; r < 3; ++r)
            for (int i = 0; rows[r][i]; ++i)
                t.insert(starts[r] + i, QStringLiteral("Key") + QLatin1Char(rows[r][i]));
        for (int i = 0; i < 10; ++i)
            t.insert(59 + i, QStringLiteral("F%1").arg(i + 1));
        return t;
    }();
    return table.value(ev);
}

// where there is no scan code (another platform, a synthesised event): Qt's key, read as a US layout's
QString BrowserControl::codeOfKey(int k) {
    if (k >= Qt::Key_A && k <= Qt::Key_Z)
        return QStringLiteral("Key") + QChar(k);
    if (k >= Qt::Key_0 && k <= Qt::Key_9)
        return QStringLiteral("Digit") + QChar(k);
    if (k >= Qt::Key_F1 && k <= Qt::Key_F12)
        return QStringLiteral("F%1").arg(k - Qt::Key_F1 + 1);
    static const QHash<int, QString> named{
        {Qt::Key_Return, "Enter"}, {Qt::Key_Enter, "Enter"}, {Qt::Key_Tab, "Tab"}, {Qt::Key_Backtab, "Tab"}, {Qt::Key_Escape, "Escape"},
        {Qt::Key_Backspace, "Backspace"}, {Qt::Key_Delete, "Delete"}, {Qt::Key_Insert, "Insert"}, {Qt::Key_Up, "ArrowUp"}, {Qt::Key_Down, "ArrowDown"},
        {Qt::Key_Left, "ArrowLeft"}, {Qt::Key_Right, "ArrowRight"}, {Qt::Key_Home, "Home"}, {Qt::Key_End, "End"}, {Qt::Key_PageUp, "PageUp"},
        {Qt::Key_PageDown, "PageDown"}, {Qt::Key_Shift, "ShiftLeft"}, {Qt::Key_Control, "ControlLeft"}, {Qt::Key_Alt, "AltLeft"}, {Qt::Key_Meta, "MetaLeft"},
        {Qt::Key_Space, "Space"}, {Qt::Key_Minus, "Minus"}, {Qt::Key_Underscore, "Minus"}, {Qt::Key_Equal, "Equal"}, {Qt::Key_Plus, "Equal"},
        {Qt::Key_BracketLeft, "BracketLeft"}, {Qt::Key_BraceLeft, "BracketLeft"}, {Qt::Key_BracketRight, "BracketRight"}, {Qt::Key_BraceRight, "BracketRight"},
        {Qt::Key_Backslash, "Backslash"}, {Qt::Key_Bar, "Backslash"}, {Qt::Key_Semicolon, "Semicolon"}, {Qt::Key_Colon, "Semicolon"},
        {Qt::Key_Apostrophe, "Quote"}, {Qt::Key_QuoteDbl, "Quote"}, {Qt::Key_QuoteLeft, "Backquote"}, {Qt::Key_AsciiTilde, "Backquote"},
        {Qt::Key_Comma, "Comma"}, {Qt::Key_Less, "Comma"}, {Qt::Key_Period, "Period"}, {Qt::Key_Greater, "Period"}, {Qt::Key_Slash, "Slash"},
        {Qt::Key_Question, "Slash"}, {Qt::Key_Exclam, "Digit1"}, {Qt::Key_At, "Digit2"}, {Qt::Key_NumberSign, "Digit3"}, {Qt::Key_Dollar, "Digit4"},
        {Qt::Key_Percent, "Digit5"}, {Qt::Key_AsciiCircum, "Digit6"}, {Qt::Key_Ampersand, "Digit7"}, {Qt::Key_Asterisk, "Digit8"},
        {Qt::Key_ParenLeft, "Digit9"}, {Qt::Key_ParenRight, "Digit0"}};
    return named.value(k);
}

QVariantMap BrowserControl::keyOf(const QKeyEvent *e, bool xkb) {
    const int k = e->key();
    // a dead key gives nothing by itself: its letter comes as committed text; AltGr is a layout's
    // level, not a key the page should hold (its character comes with the next key)
    if ((k >= Qt::Key_Dead_Grave && k <= Qt::Key_Dead_Longsolidusoverlay) || k == Qt::Key_AltGr || k == Qt::Key_Multi_key)
        return {};
    const QString text = e->text();
    QString code = xkb && e->nativeScanCode() ? codeOfScan(e->nativeScanCode()) : QString();
    // The physical key, unless what it gave is another kind of key: a virtual keyboard (wtype, an
    // on-screen keyboard, a password manager's auto-type) puts any key on any keycode, Escape's
    // included, and a layout may remap one. A character on a
    // keycode that isn't a character's types the character; Tab or Enter on a letter's is Tab or
    // Enter. (A letter key that gives no Latin key, a Cyrillic layout's Ctrl+C, stays the letter.)
    if (!code.isEmpty()) {
        const QString byKey = codeOfKey(k);
        const bool gives = printable(text) || (k >= 0x20 && k < 0x7f);
        if (!characterCode(code) && gives)
            code = byKey; // (none: its character, below)
        else if (!byKey.isEmpty() && !characterCode(byKey) && sideless(byKey) != sideless(code))
            code = byKey;
    }
    if (code.isEmpty())
        code = codeOfKey(k);
    if (!code.isEmpty()) {
        QVariantMap out{{"code", code}};
        if (characterCode(code)) {
            QString ch = printable(text) ? text : QString();
            if (ch.isEmpty() && k >= Qt::Key_A && k <= Qt::Key_Z) // (with Ctrl the text is a control character)
                ch = (e->modifiers() & Qt::ShiftModifier) ? QString(QChar(k)) : QString(QChar(k)).toLower();
            else if (ch.isEmpty() && k >= 0x20 && k < 0x7f)
                ch = QString(QChar(k)).toLower();
            if (!ch.isEmpty())
                out["key"] = ch;
        }
        return out;
    }
    if (printable(text)) // (a key outside the table that gives a character)
        return {{"text", text}};
    return {};
}

QPointF BrowserControl::wheelDelta(QPoint angle, QPoint pixels, Qt::ScrollPhase phase, double cssPerPx) {
    QPointF d;
    if (phase == Qt::NoScrollPhase && !angle.isNull() && angle.x() % 120 == 0 && angle.y() % 120 == 0)
        d = QPointF(-angle.x() / 120.0 * 100, -angle.y() / 120.0 * 100); // a notch (a mouse; Hyprland tags them TouchPad, with pixels too)
    else if (!pixels.isNull())
        d = QPointF(-pixels.x() * cssPerPx, -pixels.y() * cssPerPx);
    else
        d = QPointF(-angle.x() / 120.0 * 100, -angle.y() / 120.0 * 100);
    return QPointF(std::clamp(std::round(d.x()), -10000.0, 10000.0), std::clamp(std::round(d.y()), -10000.0, 10000.0));
}

QString BrowserControl::address(const QString &typed, QString *why) {
    QString s = typed.trimmed();
    if (s.isEmpty()) {
        *why = tr("Type an address.");
        return {};
    }
    static const QRegularExpression withScheme("^([A-Za-z][A-Za-z0-9+.-]*)://");
    static const QRegularExpression otherScheme("^(javascript|data|file|blob|about|mailto|view-source|chrome|chrome-extension|ftp|ws|wss|tel|sms):",
                                                QRegularExpression::CaseInsensitiveOption);
    const auto m = withScheme.match(s);
    if (m.hasMatch()) {
        const QString scheme = m.captured(1).toLower();
        if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
            *why = tr("Only http and https addresses open here.");
            return {};
        }
    } else if (otherScheme.match(s).hasMatch()) {
        *why = tr("Only http and https addresses open here.");
        return {};
    } else {
        s = QStringLiteral("https://") + s;
    }
    const QUrl url(s, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty() || s.contains(QRegularExpression("\\s"))) {
        *why = tr("That isn't an address.");
        return {};
    }
    // (the server refuses them too: a sign-in goes through the page, never the address)
    if (!url.userName().isEmpty() || !url.password().isEmpty() || url.authority().contains(QLatin1Char('@'))) {
        *why = tr("An address with a user name or password can't be opened here.");
        return {};
    }
    if (s.toUtf8().size() > urlMax) {
        *why = tr("That address is too long (4 KB at most).");
        return {};
    }
    return s;
}
