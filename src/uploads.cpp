#include "uploads.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <algorithm>

QList<int> ChunkedUpload::retryDelays{1000, 2000, 5000, 10000};
int ChunkedUpload::laterDelay = 30000;

static QString tr(const char *s) { return QCoreApplication::translate("ChunkedUpload", s); }

// a limit as the chip says it: whole gigabytes and megabytes without ".0"
static QString limitText(qint64 bytes) {
    auto one = [](double v) {
        const QString s = QString::number(v, 'f', 1);
        return s.endsWith(QLatin1String(".0")) ? s.chopped(2) : s;
    };
    if (bytes >= qint64(1) << 30)
        return tr("%1 GB").arg(one(double(bytes) / double(qint64(1) << 30)));
    return tr("%1 MB").arg(one(double(bytes) / double(1 << 20)));
}

QString ChunkedUpload::refusal(int status, qint64 maxFile) {
    if (status == 413)
        return tr("Too large (max %1)").arg(limitText(maxFile));
    if (status == 507)
        return tr("Not enough disk space on the server");
    return tr("Upload failed");
}

ChunkedUpload::ChunkedUpload(const QString &threadId, const QString &filePath, const QString &name, qint64 size, qint64 maxFile, Send send,
                             QObject *parent)
    : QObject(parent), m_threadId(threadId), m_path(filePath), m_name(name), m_size(size), m_maxFile(maxFile), m_send(std::move(send)),
      m_file(filePath) {
    m_wait.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, [this] {
        if (m_id.isEmpty())
            create();
        else
            askOffset();
    });
    m_clock.start();
}

ChunkedUpload::~ChunkedUpload() {
    // (a create under way is left to land: its answer names the upload to delete)
    if (m_reply && !(m_creating && m_state == State::Cancelled))
        m_reply->abort();
}

void ChunkedUpload::setState(State s) {
    if (s == State::Sending && m_sendingSince < 0)
        m_sendingSince = m_clock.elapsed();
    if (s == State::Waiting) { // (the time left starts again with the connection)
        m_sendingSince = -1;
        m_samples.clear();
    }
    if (s != m_state) {
        m_state = s;
        emit changed();
    }
}

void ChunkedUpload::start() {
    if (m_state != State::Queued)
        return;
    if (!m_file.open(QIODevice::ReadOnly) || m_file.size() != m_size)
        return fail(tr("Can't read this file."));
    setState(State::Sending);
    create();
}

void ChunkedUpload::cancel() {
    if (m_state == State::Done || m_state == State::Failed || m_state == State::Cancelled)
        return;
    setState(State::Cancelled);
    m_wait.stop();
    m_file.close();
    // a create under way isn't stopped: the server may have made the upload already, and only
    // its answer names it (it is deleted when the answer comes, create())
    if (m_reply && !m_creating)
        m_reply->abort();
    if (!m_id.isEmpty()) // (the partial file goes at once; the sweep would take a day)
        m_send("DELETE", "/uploads/" + m_id, {}, 30000, {});
}

void ChunkedUpload::fail(const QString &error) {
    m_wait.stop();
    m_file.close();
    setState(State::Failed);
    // a final no: the partial file on the server goes now (a 507 mid-way above all: its room is
    // what ran out); for an unknown id it's a no-op (switchboard-core: interface-changes, 2.2)
    if (!m_id.isEmpty())
        m_send("DELETE", "/uploads/" + m_id, {}, 30000, {});
    emit finished(error, {});
}

void ChunkedUpload::retry() {
    setState(State::Waiting);
    const int delay = m_tries < retryDelays.size() ? retryDelays.at(m_tries) : laterDelay;
    ++m_tries;
    m_wait.start(delay);
}

void ChunkedUpload::restartOnce() {
    if (m_restarted)
        return fail(tr("Upload failed"));
    m_restarted = true;
    m_id.clear();
    m_offset = 0;
    emit changed();
    create();
}

void ChunkedUpload::create() {
    const QByteArray body = QJsonDocument(QJsonObject{{"name", m_name}, {"size", double(m_size)}}).toJson(QJsonDocument::Compact);
    QPointer<ChunkedUpload> self(this);
    static const QRegularExpression upId(QStringLiteral("^up_[0-9a-f]{32}$")); // (it becomes a path)
    m_creating = true;
    m_reply = m_send("POST", "/threads/" + m_threadId + "/uploads", body, 60000, [self, send = m_send](int status, const QVariant &json, bool reached) {
        if (self)
            self->m_creating = false;
        if (!self || self->m_state == State::Cancelled) {
            // cancelled while it was being made: it would count as an upload in progress (and
            // hold its room) until the server's sweep a day later
            const QString made = json.toMap().value("id").toString();
            if ((status == 200 || status == 201) && upId.match(made).hasMatch())
                send("DELETE", "/uploads/" + made, {}, 30000, {});
            return;
        }
        if (status == 507) // (no room on the server: final, not a hiccup)
            return self->fail(refusal(status, self->m_maxFile));
        if (!reached || status >= 500)
            return self->retry();
        if (status != 200 && status != 201)
            return self->fail(refusal(status, self->m_maxFile));
        const QVariantMap m = json.toMap();
        self->m_id = m.value("id").toString();
        if (!upId.match(self->m_id).hasMatch()) {
            self->m_id.clear();
            return self->fail(tr("Upload failed"));
        }
        self->m_offset = std::clamp<qint64>(m.value("offset").toLongLong(), 0, self->m_size);
        if (const qint64 chunk = m.value("chunk").toLongLong(); chunk > 0)
            self->m_chunk = std::clamp<qint64>(chunk, 256 * 1024, 32 * 1024 * 1024);
        self->m_tries = 0;
        self->setState(State::Sending);
        self->sendChunk();
    });
}

void ChunkedUpload::sendChunk() {
    if (m_state != State::Sending)
        return; // (cancelled by whoever heard changed just before)
    if (m_offset >= m_size)
        return complete();
    const qint64 n = std::min(m_chunk, m_size - m_offset);
    QByteArray bytes;
    if (!m_file.seek(m_offset) || (bytes = m_file.read(n)).size() != n)
        return fail(tr("Can't read this file."));
    const qint64 at = m_offset;
    QPointer<ChunkedUpload> self(this);
    m_reply = m_send("PATCH", "/uploads/" + m_id + "?offset=" + QString::number(at), bytes, 120000,
                     [self, at](int status, const QVariant &json, bool reached) {
                         if (!self || self->m_state == State::Cancelled)
                             return;
                         const QVariantMap m = json.toMap();
                         if (status == 200) {
                             self->m_offset = std::clamp<qint64>(m.value("offset").toLongLong(), 0, self->m_size);
                             self->m_tries = 0;
                             self->setState(State::Sending);
                             self->sample(self->m_offset);
                             emit self->changed();
                             return self->sendChunk();
                         }
                         if (status == 409 && m.contains("offset")) {
                             const qint64 theirs = std::clamp<qint64>(m.value("offset").toLongLong(), 0, self->m_size);
                             // where this chunk began: another request still writes the upload
                             // (a torn one the server hasn't let go of): wait, then ask
                             if (theirs == at)
                                 return self->retry();
                             self->m_offset = theirs; // the server has more (or less): from there
                             emit self->changed();
                             return self->sendChunk();
                         }
                         if (status == 404)
                             return self->restartOnce();
                         if (status == 507) // (the server re-checks its free space each chunk: final)
                             return self->fail(refusal(status, self->m_maxFile));
                         // a network error, a 5xx (500, 503 "stalled") or a 409 without an
                         // offset: wait, ask where it is, go on from there
                         if (!reached || status >= 500 || status == 409)
                             return self->retry();
                         self->fail(refusal(status, self->m_maxFile));
                     });
    if (m_reply) // (the bar moves within a chunk too)
        connect(m_reply, &QNetworkReply::uploadProgress, this, [this, at](qint64 sent, qint64) {
            if (m_state != State::Sending || m_offset != at)
                return;
            sample(at + sent);
            if (m_clock.elapsed() - m_shown >= 100) { // (a few times a second: it fires every few KB)
                m_shown = m_clock.elapsed();
                emit changed();
            }
        });
}

void ChunkedUpload::complete() {
    setState(State::Finishing);
    QPointer<ChunkedUpload> self(this);
    // (the server hashes the whole file before it answers: seconds for gigabytes)
    m_reply = m_send("POST", "/uploads/" + m_id + "/complete", {}, 120000, [self](int status, const QVariant &json, bool reached) {
        if (!self || self->m_state == State::Cancelled)
            return;
        const QVariantMap m = json.toMap();
        if (status == 200 || status == 201) {
            self->m_file.close();
            self->m_offset = self->m_size;
            self->setState(State::Done);
            emit self->finished({}, m);
            return;
        }
        if (status == 409 && m.contains("offset") && m.value("offset").toLongLong() < self->m_size) { // not all of it there: the rest
            self->m_offset = std::clamp<qint64>(m.value("offset").toLongLong(), 0, self->m_size);
            self->setState(State::Sending);
            return self->sendChunk();
        }
        // (404: the upload, or its chat, is gone: final, as any 4xx but 409)
        if (status == 507)
            return self->fail(refusal(status, self->m_maxFile));
        // a network error or a timeout (the server may still be hashing), a 5xx, or a 409
        // "another request is writing this upload" (a complete still running): wait, ask
        // where it is, complete again (the server answers a repeated complete the same)
        if (!reached || status >= 500 || status == 409)
            return self->retry();
        self->fail(refusal(status, self->m_maxFile));
    });
}

void ChunkedUpload::askOffset() {
    QPointer<ChunkedUpload> self(this);
    m_reply = m_send("GET", "/uploads/" + m_id, {}, 30000, [self](int status, const QVariant &json, bool reached) {
        if (!self || self->m_state == State::Cancelled)
            return;
        if (status == 404)
            return self->restartOnce();
        if (!reached || status != 200)
            return self->retry();
        self->m_offset = std::clamp<qint64>(json.toMap().value("offset").toLongLong(), 0, self->m_size);
        self->setState(State::Sending);
        emit self->changed();
        self->sendChunk();
    });
}

void ChunkedUpload::sample(qint64 sent) {
    const qint64 now = m_clock.elapsed();
    m_samples.append({now, sent});
    // a 10 s window (and the sample just before it, as its start)
    while (m_samples.size() > 2 && now - m_samples.at(1).first > 10000)
        m_samples.removeFirst();
}

double ChunkedUpload::secondsLeft() const {
    if (m_state != State::Sending || m_sendingSince < 0 || m_samples.size() < 2)
        return -1;
    const qint64 now = m_clock.elapsed();
    if (now - m_sendingSince < 5000)
        return -1;
    const auto &first = m_samples.first(), &last = m_samples.last();
    const double secs = double(last.first - first.first) / 1000.0;
    const qint64 bytes = last.second - first.second;
    if (secs <= 0 || bytes <= 0)
        return -1;
    return double(m_size - last.second) / (double(bytes) / secs);
}

QVariantMap ChunkedUpload::info() const {
    static const char *names[] = {"queued", "sending", "waiting", "finishing", "done", "failed", "cancelled"};
    const qint64 sent = m_samples.isEmpty() ? m_offset : std::max(m_offset, m_samples.last().second);
    return {{"state", QString::fromLatin1(names[int(m_state)])}, {"sent", double(std::min(sent, m_size))}, {"total", double(m_size)},
            {"eta", secondsLeft()}};
}
