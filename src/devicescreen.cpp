#include "devicescreen.h"

#include "backend.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QImageReader>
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
        a.seq = ++m_seq;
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
    m_wait.setSingleShot(true);
    m_wait.setInterval(200);
    connect(&m_wait, &QTimer::timeout, this, [this] {
        if (m_active && !m_reply)
            open();
    });
}

DeviceScreen::~DeviceScreen() {
    ++m_decodeGen;
    stop();
}

QObject *DeviceScreen::server() const { return m_backend.data(); }

void DeviceScreen::setServer(QObject *s) {
    Backend *b = qobject_cast<Backend *>(s);
    if (b == m_backend)
        return;
    stop();
    m_backend = b;
    emit serverChanged();
    if (m_active)
        open();
}

void DeviceScreen::setThreadId(const QString &id) {
    if (id == m_threadId)
        return;
    stop();
    // (a picture of the chat before, still being decoded or waiting to be, never lands in this one)
    ++m_decodeGen;
    m_nextJpeg.clear();
    m_threadId = id;
    m_image = QImage();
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
        return setState("error", err, 0);
    }
    m_reply = r;
    const int gen = ++m_gen;
    m_records.clear();
    m_gotRecord = false;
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
        stop();
        setState("error", m_kind == "browser" ? tr("The page's stream was broken.") : tr("The screen's stream was broken."), 0);
        return;
    }
    takeRecords(recs);
}

void DeviceScreen::takeRecords(const QList<ScreenRecords::Record> &recs) {
    int lastFrame = -1;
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
                m_frameAt = qFromBigEndian<qint64>(rec.payload.constData());
                if (!m_click.isEmpty() && m_frameAt - qint64(m_click.value("t").toDouble()) > clickShownMs)
                    setClick({});
            }
            break;
        case 'A': {
            bool ok = false;
            const ScreenActions::Action a = ScreenActions::parse(rec.payload, &ok);
            if (!ok)
                break; // (not an object: skipped)
            acts << a;
            if (a.kind == "click" && a.hasPoint() && !(m_frameAt > 0 && m_frameAt - a.t > clickShownMs))
                setClick({{"x", a.x}, {"y", a.y}, {"t", double(a.t)}});
            break;
        }
        case 'K':
            break;
        case 'E': {
            flushActions();
            const QVariantMap e = QJsonDocument::fromJson(rec.payload).toVariant().toMap();
            m_ended = true;
            if (lastFrame >= 0)
                decode(recs[lastFrame].payload.mid(8));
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
        decode(recs[lastFrame].payload.mid(8));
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
        return setState("error", words(status, serverError, m_kind), status);
    }
    // the connection went without an E (a timeout, the server restarting): tried again
    if (m_retries < retryDelays.size()) {
        m_retry.start(retryDelays.value(m_retries++));
        setState("reconnecting");
        return;
    }
    Q_UNUSED(error)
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

void DeviceScreen::decode(const QByteArray &jpeg) {
    if (m_decoding) {
        m_nextJpeg = jpeg; // (the newest wins)
        return;
    }
    m_decoding = true;
    const int gen = m_decodeGen;
    QPointer<DeviceScreen> self(this);
    QThreadPool::globalInstance()->start([jpeg, gen, self] {
        const QImage img = decodeFrame(jpeg);
        // (back on the GUI thread, where the view lives; it may have gone meanwhile)
        QMetaObject::invokeMethod(QCoreApplication::instance(), [img, gen, self] {
            if (self)
                self->decoded(img, gen);
        }, Qt::QueuedConnection);
    });
}

void DeviceScreen::decoded(const QImage &img, int gen) {
    m_decoding = false;
    if (gen == m_decodeGen && !img.isNull()) {
        const bool resized = img.size() != m_image.size();
        m_image = img;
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
        decode(next);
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
    clip.addRoundedRect(r, m_radius, m_radius);
    p->setClipPath(clip);
    p->drawImage(r, m_image);
}
