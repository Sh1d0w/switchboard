#pragma once

#include <QByteArray>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

// Review notes on a video artifact (switchboard-core: docs/site/reference/client-contract.md,
// "Review notes"): the file the agent's switchboard_video reads (*.sbnotes.json) and the message
// that carries it, written byte for byte as the shared fixture has them (tests/video-notes/, a
// copy of switchboard-core: docs/site/reference/fixtures/video-notes.*), so the desktop, Android
// and the docs say the same thing.
//
// Numbers: times are seconds rounded to the millisecond, fractions of the frame to three
// decimals, written without trailing zeros (19.6, 38, 0.044). Percentages and tenths come from
// those thousandths by integer arithmetic, half up, so every client rounds alike.
namespace VideoReview {

// the contract's limits: notes a review, characters a note, the file's bytes, @model mentions
constexpr int maxNotes = 50;
constexpr int maxNoteChars = 2000;
constexpr int maxFileBytes = 256 * 1024;
constexpr int maxMentions = 10;

// a time as the viewer and the message write it: m:ss.t under an hour, h:mm:ss from one
QString clock(double seconds);
// a note made safe and exact: n set to its place (1-based), times on the frame grid (fps > 0)
// and the millisecond, in 0..duration (to only after at), the shape's coordinates clamped into
// the frame on three decimals, the text trimmed to maxNoteChars; the fields of other shapes null
QVariantMap cleanNote(const QVariantMap &note, int n, double duration, double fps = 0);
QVariantList cleanNotes(const QVariantList &notes, double duration, double fps = 0);
// the attachment's name: review-<the id's first 8, without "ar_">-v<N>.sbnotes.json
QString fileName(const QString &artifactId, int version);
// the file, compact JSON in the contract's key order. meta: artifact, version, title,
// duration, width, height, fps
QByteArray notesJson(const QVariantMap &meta, const QVariantList &notes);
// the message's text, readable without the file
QString message(const QVariantMap &meta, const QVariantList &notes);
// "box around the area 82–97% from the left, 4–15% from the top" (empty for no shape)
QString shapeWords(const QVariantMap &note);

} // namespace VideoReview
