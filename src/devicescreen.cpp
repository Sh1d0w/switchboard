#include "devicescreen.h"

#include "backend.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QClipboard>
#include <QGuiApplication>
#include <QImageReader>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QPainter>
#include <QPainterPath>
#include <QThreadPool>
#include <QtEndian>
#include <algorithm>
#include <cmath>

// ---------- the records ----------

bool ScreenRecords::feed(const QByteArray &bytes, QList<Record> *out) {
    if (m_broken)
        return false;
    m_buf += bytes;
    qsizetype at = 0;
    while (m_buf.size() - at >= 5) {
        const quint32 len = qFromBigEndian<quint32>(m_buf.constData() + at + 1);
        if (len > quint32(maxRecord)) {
            m_broken = true;
            m_buf.clear();
            return false;
        }
        if (m_buf.size() - at - 5 < qsizetype(len))
            break;
        out->append({m_buf.at(at), m_buf.mid(at + 5, len)});
        at += 5 + len;
    }
    if (at > 0)
        m_buf.remove(0, at);
    return true;
}

// ---------- the browser's action log ----------

QString ScreenActions::clean(const QString &in, int max) {
    QString out;
    out.reserve(qMin(in.size(), qsizetype(max) + 1));
    for (const QChar c : in) {
        if (out.size() >= max) {
            if (out.back().isHighSurrogate())
                out.chop(1); // (never half a character)
            out += QChar(0x2026);
            break;
        }
        // (line breaks, tabs and other control or format characters: a space, so a line stays one line)
        const auto cat = c.category();
        out += c.isSpace() || cat == QChar::Other_Control || cat == QChar::Other_Format || cat == QChar::Separator_Line
                       || cat == QChar::Separator_Paragraph
                   ? QChar(' ')
                   : c;
    }
    return out.simplified();
}

ScreenActions::Action ScreenActions::parse(const QByteArray &payload, bool *ok) {
    Action a;
    const QJsonDocument doc = QJsonDocument::fromJson(payload);
    *ok = doc.isObject();
    if (!*ok)
        return a;
    const QJsonObject o = doc.object();
    const auto str = [&](const char *k, int max) { const QJsonValue v = o.value(QLatin1String(k)); return v.isString() ? clean(v.toString(), max) : QString(); };
    const auto num = [&](const char *k) {
        const QJsonValue v = o.value(QLatin1String(k));
        const double d = v.isDouble() ? v.toDouble() : -1;
        return std::isfinite(d) && d >= 0 && d < 1e6 ? d : -1; // (a point in a frame: never negative, never huge)
    };
    const QJsonValue t = o.value("t");
    a.t = t.isDouble() && std::isfinite(t.toDouble()) && t.toDouble() > 0 ? qint64(t.toDouble()) : 0;
    a.kind = str("kind", 32);
    a.by = str("by", 16);
    a.text = str("text", maxText);
    a.url = str("url", maxText);
    a.x = num("x");
    a.y = num("y");
    if (a.x < 0 || a.y < 0)
        a.x = a.y = -1;
    return a;
}

void ScreenActions::append(const QList<Action> &list) {
    if (list.isEmpty())
        return;
    // (more than the cap at once: only the newest are kept)
    const qsizetype take = qMin(list.size(), qsizetype(cap));
    const qsizetype over = m_rows.size() + take - cap;
    if (over > 0) {
        beginRemoveRows({}, 0, int(over) - 1);
        m_rows.remove(0, over);
        endRemoveRows();
    }
    beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + take) - 1);
    for (qsizetype i = list.size() - take; i < list.size(); ++i) {
        Action a = list[i];
        if (a.seq == 0)
            a.seq = takeSeq();
        m_rows.append(a);
    }
    endInsertRows();
    emit countChanged();
}

void ScreenActions::clear() {
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    endResetModel();
    emit countChanged();
}

QVariantMap ScreenActions::get(int i) const {
    if (i < 0 || i >= m_rows.size())
        return {};
    const Action &a = m_rows[i];
    QVariantMap m{{"t", double(a.t)}, {"kind", a.kind}, {"by", a.by}, {"text", a.text}, {"url", a.url}, {"seq", a.seq}};
    if (a.hasPoint()) {
        m.insert("x", a.x);
        m.insert("y", a.y);
    }
    return m;
}

QVariant ScreenActions::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const Action &a = m_rows[index.row()];
    switch (role) {
    case TRole: return double(a.t);
    case KindRole: return a.kind;
    case ByRole: return a.by;
    case TextRole: return a.text;
    case XRole: return a.x;
    case YRole: return a.y;
    case UrlRole: return a.url;
    case SeqRole: return a.seq;
    case HasPointRole: return a.hasPoint();
    }
    return {};
}

QHash<int, QByteArray> ScreenActions::roleNames() const {
    return {{TRole, "t"}, {KindRole, "kind"}, {ByRole, "by"}, {TextRole, "text"}, {XRole, "x"}, {YRole, "y"}, {UrlRole, "url"}, {SeqRole, "seq"}, {HasPointRole, "hasPoint"}};
}

// ---------- the view ----------

DeviceScreen::DeviceScreen(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, [this] {
        if (m_active)
            open();
    });
    // take control's messages go beside the stream, with the client header (Backend::postBrowser)
    m_control.setSender([this](const QString &route, const QByteArray &body, BrowserControl::Answer answer) {
        if (!m_backend)
            return answer(0, {});
        m_backend->postBrowser(m_threadId, route, body, answer);
    });
    connect(&m_control, &BrowserControl::changed, this, &DeviceScreen::controlChanged);
    m_clickGone.setSingleShot(true);
    connect(&m_clickGone, &QTimer::timeout, this, [this] { setClick({}); });
    m_wait.setSingleShot(true);
    m_wait.setInterval(200);
    connect(&m_wait, &QTimer::timeout, this, [this] {
        if (m_active && !m_reply)
            open();
    });
}

DeviceScreen::~DeviceScreen() {
    ++m_decodeGen;
    m_control.handBack(); // (the window closed while in control: handed back at once, not after 10 s)
    stop();
}

QObject *DeviceScreen::server() const { return m_backend.data(); }

void DeviceScreen::setServer(QObject *s) {
    Backend *b = qobject_cast<Backend *>(s);
    if (b == m_backend)
        return;
    m_control.handBack(); // (through the server it was taken on)
    m_control.streamEnded({});
    stop();
    m_backend = b;
    emit serverChanged();
    if (m_active)
        open();
}

void DeviceScreen::setThreadId(const QString &id) {
    if (id == m_threadId)
        return;
    m_control.handBack();
    m_control.streamEnded({});
    stop();
    // (a picture of the chat before, still being decoded or waiting to be, never lands in this one)
    ++m_decodeGen;
    m_nextJpeg.clear();
    m_threadId = id;
    m_image = QImage();
    m_metaN = m_shownN = -1;
    m_meta.clear();
    m_actions.clear();
    m_frameAt = 0;
    setClick({});
    m_retries = 0;
    m_ended = false;
    emit threadIdChanged();
    emit metaChanged();
    emit frameChanged();
    emit pictureChanged();
    update();
    if (m_active)
        open();
    else
        setState("idle");
}

void DeviceScreen::setKind(const QString &k) {
    const QString kind = k == "browser" ? k : QStringLiteral("android");
    if (kind == m_kind)
        return;
    m_kind = kind;
    emit kindChanged();
    // (another screen: from the start, as another chat's)
    const QString id = m_threadId;
    m_threadId.clear();
    setThreadId(id);
}

void DeviceScreen::setClick(const QVariantMap &c) {
    if (c == m_click)
        return;
    m_click = c;
    if (c.isEmpty())
        m_clickGone.stop();
    else
        m_clickGone.start(clickHoldMs);
    emit lastClickChanged();
}

void DeviceScreen::setActive(bool on) {
    if (on == m_active)
        return;
    m_active = on;
    emit activeChanged();
    if (on) { // (shown again: from the start, the last picture kept until a new one comes)
        m_retries = 0;
        m_ended = false;
        open();
    } else {
        m_control.handBack(); // (hidden or minimised: nothing of it can be seen, so it isn't held)
        stop();
        setState("idle");
    }
}

void DeviceScreen::setRadius(qreal r) {
    if (qFuzzyCompare(r, m_radius))
        return;
    m_radius = r;
    emit pictureChanged();
    update();
}

void DeviceScreen::restart() {
    m_retries = 0;
    m_ended = false;
    if (m_active)
        open();
}

void DeviceScreen::setState(const QString &s, const QString &message, int status, const QString &by) {
    if (s == m_state && message == m_message && status == m_status && by == m_endedBy)
        return;
    m_state = s;
    m_message = message;
    m_status = status;
    m_endedBy = by;
    emit stateChanged();
}

void DeviceScreen::open() {
    stop();
    if (!m_backend || m_threadId.isEmpty())
        return setState("idle");
    QString err;
    bool wait = false;
    QNetworkReply *r = m_backend->openScreen(m_threadId, &err, &wait, m_kind);
    if (!r) {
        if (wait) {
            setState(m_retries > 0 ? "reconnecting" : "connecting");
            m_wait.start();
            return;
        }
        endControl(tr("the browser's page can't be watched now"));
        return setState("error", err, 0);
    }
    m_reply = r;
    m_control.streamOpening();
    const int gen = ++m_gen;
    m_records.clear();
    m_gotRecord = m_gotFrame = false;
    setState(m_retries > 0 ? "reconnecting" : "connecting");
    connect(r, &QNetworkReply::readyRead, this, [this, gen] {
        if (gen == m_gen)
            onData();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, gen] {
        if (gen == m_gen)
            onFinished(r);
        r->deleteLater();
    });
}

// Ends the request (the window closed, hid or the chat changed): the server's count of viewers
// goes down with it.
void DeviceScreen::stop() {
    ++m_gen;
    m_retry.stop();
    m_wait.stop();
    if (QNetworkReply *r = m_reply) {
        m_reply = nullptr;
        r->abort();
        r->deleteLater();
    }
}

void DeviceScreen::onData() {
    if (!m_reply)
        return;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status != 200)
        return; // (an error's JSON: read whole when it finishes)
    QList<ScreenRecords::Record> recs;
    if (!m_records.feed(m_reply->readAll(), &recs)) {
        endControl(tr("the page's stream was broken"));
        stop();
        setState("error", m_kind == "browser" ? tr("The page's stream was broken.") : tr("The screen's stream was broken."), 0);
        return;
    }
    takeRecords(recs);
}

void DeviceScreen::takeRecords(const QList<ScreenRecords::Record> &recs) {
    int lastFrame = -1;
    qint64 lastFrameN = -1; // the n of the M it came after
    QList<ScreenActions::Action> acts;
    // a new connection's first record: the server sends the log's last 200 again to a viewer that
    // joins, so the log so far goes (kept until now, so a reconnect doesn't blank it)
    if (!m_gotRecord && !recs.isEmpty()) {
        m_actions.clear();
        setClick({});
    }
    const auto flushActions = [&] {
        m_actions.append(acts);
        acts.clear();
    };
    for (int i = 0; i < recs.size(); ++i) {
        const auto &rec = recs[i];
        switch (rec.type) {
        case 'M': {
            const QVariantMap m = QJsonDocument::fromJson(rec.payload).toVariant().toMap();
            if (m_kind == QLatin1String("browser") && !m.isEmpty()) {
                // (input names the picture shown, not the newest M: until a frame of this M's is
                // drawn, what the user clicks is still the picture before it; decoded())
                m_metaN = m.value("n").toLongLong();
                if (m_image.isNull() || m_shownN < 0)
                    m_control.setFrame(m_metaN, m.value("width").toInt(), m.value("height").toInt());
                if (m.contains("viewer")) // (a stream's first M: take control names it)
                    m_control.setViewer(m.value("viewer").toString());
            }
            if (!m.isEmpty() && m != m_meta) {
                // (another page: the last click's ring was on the one before)
                if (m.value("url") != m_meta.value("url"))
                    setClick({});
                m_meta = m;
                emit metaChanged();
                emit pictureChanged();
                update();
            }
            break;
        }
        case 'F':
            if (rec.payload.size() > 8) {
                lastFrame = i; // (several at once: only the newest is decoded)
                lastFrameN = m_metaN;
                m_gotFrame = true;
                m_frameAt = qFromBigEndian<qint64>(rec.payload.constData());
                if (!m_click.isEmpty() && m_frameAt - qint64(m_click.value("t").toDouble()) > clickShownMs)
                    setClick({});
            }
            break;
        case 'A': {
            bool ok = false;
            ScreenActions::Action a = ScreenActions::parse(rec.payload, &ok);
            if (!ok)
                break; // (not an object: skipped)
            a.seq = m_actions.takeSeq();
            acts << a;
            // (a backlog's old click isn't news, even where a still page's frame is as old)
            const bool old = m_gotFrame ? m_frameAt - a.t > clickShownMs
                                        : QDateTime::currentMSecsSinceEpoch() + (m_backend ? m_backend->clockOffset() : 0) - a.t > clickHoldMs;
            if (a.kind == "click" && a.hasPoint() && !old)
                setClick({{"x", a.x}, {"y", a.y}, {"t", double(a.t)}, {"by", a.by}, {"seq", a.seq}});
            break;
        }
        case 'K':
            break;
        case 'C': // who holds the browser (take control)
            if (m_kind == QLatin1String("browser")) {
                const QVariantMap c = QJsonDocument::fromJson(rec.payload).toVariant().toMap();
                if (!c.isEmpty())
                    m_control.takeC(c);
            }
            break;
        case 'E': {
            flushActions();
            const QVariantMap e = QJsonDocument::fromJson(rec.payload).toVariant().toMap();
            m_ended = true;
            m_control.streamEnded(e.value("reason").toString());
            if (lastFrame >= 0)
                decode(recs[lastFrame].payload.mid(8), lastFrameN);
            stop();
            setState("ended", e.value("reason").toString(), 0, e.value("by").toString());
            return;
        }
        default:
            break; // (a record a later server adds: skipped)
        }
    }
    flushActions();
    if (!recs.isEmpty()) {
        if (!m_gotRecord) {
            m_gotRecord = true;
            m_retries = 0; // (a connection that worked: a later loss starts its tries again)
        }
        setState("live");
    }
    if (lastFrame >= 0)
        decode(recs[lastFrame].payload.mid(8), lastFrameN);
}

void DeviceScreen::onFinished(QNetworkReply *r) {
    const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError error = r->error();
    if (status == 200 && r->bytesAvailable() > 0) { // (the last bytes, an E among them)
        QList<ScreenRecords::Record> recs;
        if (m_records.feed(r->readAll(), &recs))
            takeRecords(recs);
        if (m_ended)
            return;
    }
    m_reply = nullptr;
    if (m_ended || !m_active)
        return;
    if (status != 0 && status != 200) { // refused before the stream: its words, no retry
        const QString serverError = QJsonDocument::fromJson(r->readAll()).object().value("error").toString();
        endControl(tr("the browser's page can't be watched now")); // (a reconnect refused: nothing of it is seen here)
        return setState("error", words(status, serverError, m_kind), status);
    }
    // the connection went without an E (a timeout, the server restarting): tried again
    if (m_retries < retryDelays.size()) {
        m_control.streamGone();
        m_retry.start(retryDelays.value(m_retries++));
        setState("reconnecting");
        return;
    }
    Q_UNUSED(error)
    endControl(tr("the connection to the browser's page was lost"));
    setState("error", m_kind == "browser" ? tr("Lost the connection to the browser's page.") : tr("Lost the connection to the device's screen."), 0);
}

// A refusal before the stream, in words; the server's own where it gives some, as a sentence
// (capitalised, one full stop). Android says the same (DeviceWords.screenError). 404 is no such
// chat or no device in it (the server's "this chat has no such resource").
QString DeviceScreen::words(int status, const QString &serverError, const QString &kind) {
    const auto sentence = [](QString s) {
        s = s.trimmed();
        if (s.isEmpty())
            return s;
        s[0] = s[0].toUpper();
        return s.endsWith('.') || s.endsWith('!') || s.endsWith('?') ? s : s + '.';
    };
    if (kind == "browser") {
        switch (status) {
        case 404: return tr("This chat has no browser now.");
        case 409: return tr("The browser isn't running. The agent starts it when it opens a page.");
        case 503: return sentence(serverError.isEmpty() ? tr("the browser's machine isn't answering") : serverError);
        }
    }
    switch (status) {
    case 404: return tr("This chat has no Android device now.");
    case 409: return tr("The device isn't running. The agent starts it when it needs it.");
    case 429: return sentence(serverError.isEmpty() ? tr("4 are watching already") : serverError);
    case 503: return sentence(serverError.isEmpty() ? tr("the device's machine isn't answering") : serverError);
    case 426: return tr("This app and the server can't work together until one of them is updated.");
    }
    return sentence(serverError.isEmpty() ? tr("couldn't open the screen (HTTP %1)").arg(status) : serverError);
}

// A frame's picture, or none: not a JPEG, or one that says it is larger than any screen (its
// size is read before its pixels, so a few bytes can't ask for gigabytes).
QImage DeviceScreen::decodeFrame(const QByteArray &jpeg) {
    QBuffer in;
    in.setData(jpeg);
    if (!in.open(QIODevice::ReadOnly))
        return {};
    QImageReader reader(&in, "jpeg");
    const QSize size = reader.size();
    if (!size.isValid() || size.width() > maxFrameSide || size.height() > maxFrameSide)
        return {};
    QImage img = reader.read();
    if (!img.isNull())
        img = img.convertToFormat(QImage::Format_RGB32);
    return img;
}

// This app's hold of the browser can't go on (nothing of its page is seen here any more): handed
// back at once, with why, instead of after the server's 10 s without this stream.
void DeviceScreen::endControl(const QString &why) {
    m_control.handBack(why);
    m_control.streamEnded(why);
}

void DeviceScreen::decode(const QByteArray &jpeg, qint64 n) {
    if (m_decoding) {
        m_nextJpeg = jpeg; // (the newest wins)
        m_nextN = n;
        return;
    }
    m_decoding = true;
    const int gen = m_decodeGen;
    QPointer<DeviceScreen> self(this);
    QThreadPool::globalInstance()->start([jpeg, gen, n, self] {
        const QImage img = decodeFrame(jpeg);
        // (back on the GUI thread, where the view lives; it may have gone meanwhile)
        QMetaObject::invokeMethod(QCoreApplication::instance(), [img, gen, n, self] {
            if (self)
                self->decoded(img, gen, n);
        }, Qt::QueuedConnection);
    });
}

void DeviceScreen::decoded(const QImage &img, int gen, qint64 n) {
    m_decoding = false;
    if (gen == m_decodeGen && !img.isNull()) {
        const bool resized = img.size() != m_image.size();
        m_image = img;
        m_shownN = n;
        if (m_kind == QLatin1String("browser")) // (the picture shown from now on: input is for it)
            m_control.setFrame(n, img.width(), img.height());
        ++m_frames;
        m_lastFrameAt = QDateTime::currentMSecsSinceEpoch();
        emit frameChanged();
        if (resized)
            emit pictureChanged();
        update();
    }
    if (!m_nextJpeg.isEmpty()) {
        const QByteArray next = m_nextJpeg;
        m_nextJpeg.clear();
        decode(next, m_nextN);
    }
}

// The picture's place: the frame (else M's size until one comes) fitted, never past 2x, centred.
QRectF DeviceScreen::picture() const {
    QSizeF s = m_image.size();
    if (s.isEmpty())
        s = QSizeF(m_meta.value("width").toDouble(), m_meta.value("height").toDouble());
    if (s.isEmpty() || width() <= 0 || height() <= 0)
        return {};
    const qreal k = std::min({width() / s.width(), height() / s.height(), 2.0});
    const QSizeF d(s.width() * k, s.height() * k);
    return QRectF(QPointF((width() - d.width()) / 2, (height() - d.height()) / 2), d);
}

void DeviceScreen::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) {
    QQuickPaintedItem::geometryChange(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        emit pictureChanged();
}

void DeviceScreen::paint(QPainter *p) {
    if (m_image.isNull())
        return;
    const QRectF r = picture();
    if (r.isEmpty())
        return;
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->setRenderHint(QPainter::Antialiasing);
    QPainterPath clip;
    clip.setFillRule(Qt::WindingFill);
    clip.addRoundedRect(r, m_radius, m_radius);
    if (m_squareTop)
        clip.addRect(QRectF(r.topLeft(), QSizeF(r.width(), r.height() / 2)));
    p->setClipPath(clip);
    p->drawImage(r, m_image);
}

// ---- take control: the user's input, only while this app holds the browser ----

void DeviceScreen::controlChanged() {
    const bool on = m_kind == QLatin1String("browser") && m_control.on();
    setAcceptedMouseButtons(on ? Qt::LeftButton | Qt::MiddleButton | Qt::RightButton : Qt::NoButton);
    setAcceptHoverEvents(on);
    setFlag(ItemAcceptsInputMethod, on);
    if (!on && hasActiveFocus())
        setFocus(false); // (handed back: the keyboard leaves the page too)
    setActiveFocusOnTab(on);
    // (only as it's taken: a record comes every 5 s, and the keyboard may be in the address field)
    if (on && !m_controlled)
        forceActiveFocus(Qt::OtherFocusReason);
    m_controlled = on;
}

QPointF DeviceScreen::framePoint(QPointF at) const {
    const QRectF r = picture();
    // (the frame shown: a newer M's size is its own frames', which aren't drawn yet)
    const double fw = !m_image.isNull() ? m_image.width() : m_meta.value("width").toDouble();
    const double fh = !m_image.isNull() ? m_image.height() : m_meta.value("height").toDouble();
    if (r.isEmpty() || fw <= 0 || fh <= 0)
        return {-1, -1};
    const double x = std::clamp((at.x() - r.x()) * fw / r.width(), 0.0, fw);
    const double y = std::clamp((at.y() - r.y()) * fh / r.height(), 0.0, fh);
    return {std::round(x * 10) / 10, std::round(y * 10) / 10};
}

static QString buttonName(Qt::MouseButton b) {
    return b == Qt::LeftButton ? QStringLiteral("left") : b == Qt::RightButton ? QStringLiteral("right") : b == Qt::MiddleButton ? QStringLiteral("middle") : QString();
}

bool DeviceScreen::event(QEvent *e) {
    // while in control, the keys are the page's: the window's shortcuts (Esc closes it) wait,
    // but for the app's own hand back
    if (e->type() == QEvent::ShortcutOverride && m_control.on()) {
        auto *k = static_cast<QKeyEvent *>(e);
        const bool handBack = k->key() == Qt::Key_Escape && (k->modifiers() & Qt::ControlModifier) && (k->modifiers() & Qt::AltModifier);
        if (!handBack) {
            e->accept();
            return true;
        }
    }
    return QQuickPaintedItem::event(e);
}

void DeviceScreen::mousePressEvent(QMouseEvent *e) {
    const QString b = buttonName(e->button());
    if (!m_control.on() || b.isEmpty() || !picture().contains(e->position()))
        return e->ignore();
    forceActiveFocus(Qt::MouseFocusReason);
    m_clickCount = 1;
    const QPointF p = framePoint(e->position());
    m_control.button(true, p.x(), p.y(), b, 1, BrowserControl::modsOf(e->modifiers()));
    e->accept();
}

void DeviceScreen::mouseDoubleClickEvent(QMouseEvent *e) {
    const QString b = buttonName(e->button());
    if (!m_control.on() || b.isEmpty() || !picture().contains(e->position()))
        return e->ignore();
    m_clickCount = 2;
    const QPointF p = framePoint(e->position());
    m_control.button(true, p.x(), p.y(), b, 2, BrowserControl::modsOf(e->modifiers()));
    e->accept();
}

void DeviceScreen::mouseMoveEvent(QMouseEvent *e) {
    if (!m_control.on())
        return e->ignore();
    const QPointF p = framePoint(e->position());
    m_control.move(p.x(), p.y(), BrowserControl::modsOf(e->modifiers()));
    e->accept();
}

void DeviceScreen::mouseReleaseEvent(QMouseEvent *e) {
    const QString b = buttonName(e->button());
    if (!m_control.on() || b.isEmpty())
        return e->ignore();
    const QPointF p = framePoint(e->position());
    m_control.button(false, p.x(), p.y(), b, m_clickCount, BrowserControl::modsOf(e->modifiers()));
    m_clickCount = 1;
    e->accept();
}

void DeviceScreen::hoverMoveEvent(QHoverEvent *e) {
    if (!m_control.on() || !picture().contains(e->position()))
        return e->ignore();
    const QPointF p = framePoint(e->position());
    m_control.move(p.x(), p.y(), BrowserControl::modsOf(e->modifiers()));
    e->accept();
}

// Any device's wheel: a mouse's, a touchpad's, and Hyprland's notches, which arrive tagged as a
// touchpad (no phase, 120 a notch)
void DeviceScreen::wheelEvent(QWheelEvent *e) {
    if (!m_control.on() || !picture().contains(e->position()))
        return e->ignore();
    const QRectF r = picture();
    const double css = m_meta.value("css_width").toDouble();
    const double perPx = css > 0 && r.width() > 0 ? css / r.width() : 1.0;
    const QPointF d = BrowserControl::wheelDelta(e->angleDelta(), e->pixelDelta(), e->phase(), perPx);
    const QPointF p = framePoint(e->position());
    m_control.wheel(p.x(), p.y(), d.x(), d.y(), BrowserControl::modsOf(e->modifiers()));
    e->accept();
}

bool DeviceScreen::handleKey(QKeyEvent *e, bool down) {
    if (!m_control.on())
        return false;
    const Qt::KeyboardModifiers m = e->modifiers();
    if (down && e->key() == Qt::Key_Escape && (m & Qt::ControlModifier) && (m & Qt::AltModifier)) {
        m_control.handBack(); // (the app's own: never sent)
        return true;
    }
    // paste: the user's clipboard, read only now, sent as text
    const bool ctrlOnly = (m & Qt::ControlModifier) && !(m & (Qt::AltModifier | Qt::MetaModifier));
    if ((e->key() == Qt::Key_V && ctrlOnly && !(m & Qt::ShiftModifier)) || (e->key() == Qt::Key_Insert && (m & Qt::ShiftModifier) && !(m & Qt::ControlModifier))) {
        if (down && !e->isAutoRepeat())
            m_control.paste(QGuiApplication::clipboard()->text());
        return true;
    }
    const QString platform = QGuiApplication::platformName();
    const bool xkb = platform.startsWith(QLatin1String("wayland")) || platform == QLatin1String("xcb");
    const QVariantMap k = BrowserControl::keyOf(e, xkb);
    if (k.contains("code")) {
        if (!down && e->isAutoRepeat())
            return true; // (a held key's repeat: only its downs, marked)
        m_control.key(down, k.value("code").toString(), k.value("key").toString(), BrowserControl::modsOf(m), down && e->isAutoRepeat());
    } else if (k.contains("text") && down) {
        m_control.text(k.value("text").toString());
    }
    return true;
}

void DeviceScreen::keyPressEvent(QKeyEvent *e) {
    if (!handleKey(e, true))
        return e->ignore();
    e->accept();
}

void DeviceScreen::keyReleaseEvent(QKeyEvent *e) {
    if (!handleKey(e, false))
        return e->ignore();
    e->accept();
}

// an input method's result (a dead key's letter, a composed character): typed as it is
void DeviceScreen::inputMethodEvent(QInputMethodEvent *e) {
    if (!m_control.on())
        return e->ignore();
    if (!e->commitString().isEmpty())
        m_control.text(e->commitString());
    e->accept();
}

QVariant DeviceScreen::inputMethodQuery(Qt::InputMethodQuery q) const {
    switch (q) {
    case Qt::ImEnabled:
        return m_control.on();
    case Qt::ImCursorRectangle:
        return QRectF(picture().center(), QSizeF(1, 16));
    case Qt::ImHints:
        return int(Qt::ImhNoPredictiveText | Qt::ImhSensitiveData);
    default:
        return QQuickPaintedItem::inputMethodQuery(q);
    }
}

void DeviceScreen::focusOutEvent(QFocusEvent *e) {
    m_control.releaseHeld(); // (the window or the view lost the keys: their ups, sent)
    QQuickPaintedItem::focusOutEvent(e);
}
