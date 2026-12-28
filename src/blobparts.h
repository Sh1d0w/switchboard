#pragma once

#include <QFile>
#include <QIODevice>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QPointF>
#include <QVariantList>
#include <QWaitCondition>
#include <memory>

// A blob on its way into the attachment cache, readable while it arrives: which bytes are here,
// and who waits for which (Backend's download writes it on the main thread, a player's own
// threads read it). The file is <path>.part, as long as what came of it, so the next download
// goes on from its length. Bytes past a gap (a jump ahead in a video) can't be in such a file: it
// is <path>.sparse while there are any, and goes back to its first part when it is put aside.
class BlobParts : public QObject {
    Q_OBJECT
public:
    explicit BlobParts(const QString &path) : m_path(path) {}
    ~BlobParts() override { putAside(); }

    // the download's side (main thread)
    bool open();
    bool restart(); // nothing of it here any more
    bool write(qint64 at, const QByteArray &bytes);
    void setTotal(qint64 total);
    bool finish(); // all of it is here: the file gets its name
    // the rest won't come. A read of it waits on (the media backend drops the frames it still has
    // when one fails): the player gives up when it has shown what is here, and refuses it
    void putAside();

    qint64 total() const;    // -1 until the server said
    qint64 received() const; // bytes here, wherever they are
    // the stretches here, x to y as fractions of it (a tiny one, such as a file's index, left out)
    QVariantList spans() const;
    bool complete() const;
    qint64 missingFrom(qint64 at) const; // the first byte at or after `at` that isn't here
    qint64 hereFrom(qint64 at) const;    // the next one that is (-1: none)
    // where the reader that began to wait last is stuck (-1: none waits), and where one last read to
    qint64 wantedAt() const;
    qint64 readTo() const;

    // a reader (any thread), waiting for what isn't here yet
    struct Reader {
        qint64 at = 0;       // where it reads next
        qint64 waiting = -1; // where it is stuck
        quint64 turn = 0;
        bool refused = false;
    };
    void addReader(Reader *r);
    void removeReader(Reader *r);
    qint64 read(Reader *r, qint64 at, char *data, qint64 max); // 0 at the end, -1 when refused
    void refuse(Reader *r); // its waiting read and all later ones fail at once
    Reader state(const Reader *r) const;

signals:
    void totalKnown();
    void wanted(); // (a reader began to wait)

private:
    qint64 missing(qint64 at) const;
    bool renamed(const QString &suffix);

    const QString m_path;
    mutable QMutex m_lock;
    QWaitCondition m_arrived;
    QFile m_file;
    QMap<qint64, qint64> m_here; // start → end, apart from each other
    QList<Reader *> m_readers;
    qint64 m_total = -1, m_readTo = 0;
    quint64 m_turns = 0;
    bool m_sparse = false, m_open = false;
};

// A blob as a device to play from while it downloads. Its reads wait for bytes that aren't here:
// abort() before anything that joins the player's threads.
class BlobStream : public QIODevice {
    Q_OBJECT
public:
    explicit BlobStream(std::shared_ptr<BlobParts> parts); // (its size is known: BlobParts::total)
    ~BlobStream() override;
    void abort() { m_parts->refuse(&m_reader); }
    BlobParts::Reader state() const { return m_parts->state(&m_reader); }
    qint64 size() const override { return m_parts->total(); }

protected:
    qint64 readData(char *data, qint64 max) override;
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    const std::shared_ptr<BlobParts> m_parts;
    BlobParts::Reader m_reader;
};
