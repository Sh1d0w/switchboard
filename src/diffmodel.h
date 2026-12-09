#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>

// One file's unified diff as the rows the Changes panel shows, with each line's number in
// the old and the new file, and the anchors review comments use: a side (new or old), a
// line range in that side's file, and the code those lines hold.
//   DiffModel { patch: file.patch }  ->  rows: [{kind, text, old, new, h, oi, ni}]
// h is the row's hunk; oi / ni its index among that hunk's old / new side lines (-1 when not
// on that side), so each side of each hunk can be syntax-coloured as one piece of code
// (sideHunks: the colouring starts afresh at every hunk) and its lines shown per row.
class DiffModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString patch READ patch WRITE setPatch NOTIFY rowsChanged)
    Q_PROPERTY(QVariantList rows READ rows NOTIFY rowsChanged)

public:
    struct Row {
        QString kind; // hunk | add | del | ctx | meta ("\ No newline at end of file")
        QString text; // the line without its +/-/space (a hunk: its header)
        int oldLine = 0; // 0 when the row has none on that side
        int newLine = 0;
        int hunk = -1;
        int oldIndex = -1; // among its hunk's old side lines (sideHunks("old")[hunk])
        int newIndex = -1;
    };

    explicit DiffModel(QObject *parent = nullptr) : QObject(parent) {}

    QString patch() const { return m_patch; }
    void setPatch(const QString &patch);
    QVariantList rows() const { return m_variant; }
    const QVector<Row> &items() const { return m_rows; }

    static QVector<Row> parse(const QString &patch);

    // A comment on rows from..to (either order): {side, line_start, line_end, snippet, row}.
    // The side is that of the row it ends on (where the box opens), and the range keeps to
    // it: rows only on the other side are left out (a context row is on both). {} when no
    // row in the range can take a comment.
    Q_INVOKABLE QVariantMap anchor(int from, int to) const;
    // The row a side's line is on, -1 when the diff doesn't show it.
    Q_INVOKABLE int rowFor(const QString &side, int line) const;
    // Each hunk's old or new side lines, joined: the code to colour, hunk by hunk.
    Q_INVOKABLE QStringList sideHunks(const QString &side) const;
    // Whether a row takes a comment (a code line, not a hunk header).
    Q_INVOKABLE bool commentable(int row) const;
    // The first row of the next / previous hunk after / before row (-1: none).
    Q_INVOKABLE int nextHunk(int row, int step) const;

signals:
    // The rows are about to be replaced (the branch moved): the view notes where it is.
    void aboutToReset();
    void rowsChanged();

private:
    QString m_patch;
    QVector<Row> m_rows;
    QVariantList m_variant;
};
