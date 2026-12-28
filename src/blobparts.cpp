#include "blobparts.h"

#include <algorithm>

bool BlobParts::open() {
    QMutexLocker l(&m_lock);
    QFile::remove(m_path + ".sparse"); // (the app ended in the middle of one: what it holds isn't known)
    m_file.setFileName(m_path + ".part");
    if (!m_file.open(QIODevice::ReadWrite | QIODevice::Unbuffered))
        return false;
    m_open = true;
    if (m_file.size() > 0)
        m_here.insert(0, m_file.size());
    return true;
}

bool BlobParts::restart() {
    QMutexLocker l(&m_lock);
    m_here.clear();
    return m_file.resize(0);
}

bool BlobParts::renamed(const QString &suffix) {
    const QString to = m_path + suffix, from = m_path + (m_sparse ? ".sparse" : ".part");
    QFile::remove(to);
    return QFile::rename(from, to);
}

bool BlobParts::write(qint64 at, const QByteArray &bytes) {
    QMutexLocker l(&m_lock);
    if (!m_sparse && at > missing(0)) {
        if (!renamed(".sparse"))
            return false;
        m_sparse = true;
    }
    if (!m_file.seek(at) || m_file.write(bytes) != bytes.size())
        return false;
    qint64 from = at, to = at + bytes.size();
    auto it = m_here.upperBound(from);
    if (it != m_here.begin() && std::prev(it).value() >= from)
        --it;
    while (it != m_here.end() && it.key() <= to) {
        from = std::min(from, it.key());
        to = std::max(to, it.value());
        it = m_here.erase(it);
    }
    m_here.insert(from, to);
    m_arrived.wakeAll();
    return true;
}

void BlobParts::setTotal(qint64 total) {
    {
        QMutexLocker l(&m_lock);
        if (total < 0 || m_total == total)
            return;
        m_total = total;
    }
    emit totalKnown();
}

bool BlobParts::finish() {
    QMutexLocker l(&m_lock);
    if (!m_open || !renamed({}))
        return false;
    m_open = false;
    m_total = m_file.size();
    m_arrived.wakeAll();
    return true;
}

void BlobParts::putAside() {
    QMutexLocker l(&m_lock);
    if (m_open && !(m_sparse && !m_readers.isEmpty()))
        trim();
}

void BlobParts::giveWay() {
    QMutexLocker l(&m_lock);
    if (!m_open)
        return;
    if (!m_sparse || m_readers.isEmpty())
        return trim();
    m_open = false;
    QFile part(m_path + ".part");
    if (const qint64 first = missing(0); first > 0 && m_file.seek(0) && part.open(QIODevice::WriteOnly))
        for (qint64 left = first; left > 0;) {
            const QByteArray piece = m_file.read(std::min<qint64>(left, 1024 * 1024));
            if (piece.isEmpty() || part.write(piece) != piece.size())
                break;
            left -= piece.size();
        }
    QFile::remove(m_path + ".sparse"); // (the player has it open still)
}

void BlobParts::trim() {
    m_open = false;
    const qint64 first = missing(0);
    m_here.clear();
    if (first > 0)
        m_here.insert(0, first);
    if (first == 0) {
        QFile::remove(m_file.fileName());
        QFile::remove(m_path + ".sparse");
        return;
    }
    if (m_file.size() != first)
        m_file.resize(first);
    if (m_sparse)
        renamed(".part");
}

qint64 BlobParts::missing(qint64 at) const {
    auto it = m_here.upperBound(at);
    return it != m_here.begin() && std::prev(it).value() > at ? std::prev(it).value() : at;
}

qint64 BlobParts::total() const {
    QMutexLocker l(&m_lock);
    return m_total;
}

qint64 BlobParts::received() const {
    QMutexLocker l(&m_lock);
    qint64 n = 0;
    for (auto it = m_here.begin(); it != m_here.end(); ++it)
        n += it.value() - it.key();
    return n;
}

QVariantList BlobParts::spans() const {
    QMutexLocker l(&m_lock);
    QVariantList out;
    for (auto it = m_here.begin(); m_total > 0 && it != m_here.end(); ++it)
        if (it.value() - it.key() >= m_total / 100)
            out.append(QPointF(double(it.key()) / m_total, double(it.value()) / m_total));
    return out;
}

bool BlobParts::complete() const {
    QMutexLocker l(&m_lock);
    return m_total >= 0 && missing(0) >= m_total;
}

qint64 BlobParts::missingFrom(qint64 at) const {
    QMutexLocker l(&m_lock);
    return missing(at);
}

qint64 BlobParts::hereFrom(qint64 at) const {
    QMutexLocker l(&m_lock);
    if (missing(at) != at)
        return at;
    const auto it = m_here.lowerBound(at);
    return it == m_here.end() ? -1 : it.key();
}

qint64 BlobParts::wantedAt() const {
    QMutexLocker l(&m_lock);
    const Reader *last = nullptr;
    for (const Reader *r : m_readers)
        if (r->waiting >= 0 && missing(r->waiting) == r->waiting && (!last || r->turn > last->turn))
            last = r;
    return last ? last->waiting : -1;
}

qint64 BlobParts::readTo() const {
    QMutexLocker l(&m_lock);
    return m_readers.isEmpty() ? 0 : m_readTo;
}

void BlobParts::addReader(Reader *r) {
    QMutexLocker l(&m_lock);
    m_readers.append(r);
}

void BlobParts::removeReader(Reader *r) {
    QMutexLocker l(&m_lock);
    m_readers.removeAll(r);
}

void BlobParts::refuse(Reader *r) {
    QMutexLocker l(&m_lock);
    r->refused = true;
    m_arrived.wakeAll();
}

BlobParts::Reader BlobParts::state(const Reader *r) const {
    QMutexLocker l(&m_lock);
    return *r;
}

qint64 BlobParts::read(Reader *r, qint64 at, char *data, qint64 max) {
    QMutexLocker l(&m_lock);
    r->at = at;
    while (!r->refused && missing(at) == at) {
        if (m_total >= 0 && at >= m_total) {
            r->waiting = -1;
            return 0;
        }
        if (r->waiting < 0) {
            r->waiting = at;
            r->turn = ++m_turns;
            l.unlock();
            emit wanted();
            l.relock();
            continue;
        }
        m_arrived.wait(&m_lock);
    }
    r->waiting = -1;
    if (r->refused)
        return -1;
    if (!m_file.seek(at))
        return -1;
    const qint64 n = m_file.read(data, std::min(max, missing(at) - at));
    if (n > 0)
        m_readTo = r->at = at + n;
    return n > 0 ? n : -1;
}

BlobStream::BlobStream(std::shared_ptr<BlobParts> parts) : m_parts(std::move(parts)) {
    m_parts->addReader(&m_reader);
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
}

BlobStream::~BlobStream() { m_parts->removeReader(&m_reader); }

qint64 BlobStream::readData(char *data, qint64 max) { return m_parts->read(&m_reader, pos(), data, max); }
