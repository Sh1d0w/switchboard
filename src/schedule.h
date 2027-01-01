#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantMap>

// The automation editor's timetable logic, in one place the tests can reach: the presets
// (Once, Hourly, Daily, Weekdays, Weekly, Monthly, Cron) to and from a five-field cron
// expression, the timetable in words, and the short times the list shows. QML reaches it as
// the `schedule` context property. Cron weekdays are 0-6 from Sunday (7 is Sunday too).
class Schedule : public QObject {
    Q_OBJECT
public:
    explicit Schedule(QObject *parent = nullptr) : QObject(parent) {}

    // A timetable as the editor's controls hold it: {preset, minute, hour, every (hours, for
    // hourly), days (cron weekdays, sorted, for weekly), dom (day of month)}. A cron that no
    // preset makes reads as "cron"; onceAt > 0 is "once".
    Q_INVOKABLE static QVariantMap parse(const QString &cron, qint64 onceAt = 0);
    // The cron of a preset's controls ("" for once).
    Q_INVOKABLE static QString compose(const QVariantMap &s);
    // The timetable in words, e.g. "Weekdays at 09:00", "Every 2 hours at :15".
    Q_INVOKABLE QString describe(const QString &cron, qint64 onceAt = 0, const QString &tz = {}, qint64 nowMs = 0) const; // (nowMs 0: the clock)

    // 24-hour clock in this locale (else 12-hour with AM/PM)
    Q_INVOKABLE static bool use24h();
    Q_INVOKABLE static QString timeText(int hour, int minute);
    // This computer's IANA zone, and every zone this system knows (sorted)
    Q_INVOKABLE static QString localZone();
    Q_INVOKABLE static QStringList zones();
    // zones whose id contains every word of query (any case)
    Q_INVOKABLE static QStringList findZones(const QString &query);

    // When the next run is, as the list says it: "next in 5 h" within a day, else
    // "next Mon 09:00" (in this computer's time).
    Q_INVOKABLE QString nextText(qint64 ms, qint64 nowMs) const;
    // How long ago, compact: "now", "12m", "21h", "3d"
    Q_INVOKABLE QString ago(qint64 ms, qint64 nowMs) const;
    // A run's length: "45 s", "6 min", "1 h 20 min"
    Q_INVOKABLE QString duration(qint64 ms) const;
    // A run's outcome as the Runs tab says it, e.g. "Finished · 6 min", "Skipped ×3: the
    // previous run was still going", "Couldn't start: … (tried 3×)"
    Q_INVOKABLE QString runText(const QVariantMap &run) const;
    // A moment in a zone ("" = this computer's): "Mon 30 Nov 09:00", or only the time
    Q_INVOKABLE QString when(qint64 ms, const QString &tz = {}, bool timeOnly = false, qint64 nowMs = 0) const;
    // A moment's calendar parts in a zone: {year, month, day, hour, minute}
    Q_INVOKABLE static QVariantMap parts(qint64 ms, const QString &tz = {});
    // The moment of those parts in a zone ("" = this computer's), in ms
    Q_INVOKABLE static qint64 moment(int year, int month, int day, int hour, int minute, const QString &tz = {});
    // The next time this clock time (hour:minute) comes round in a zone ("" = this computer's),
    // strictly after nowMs (0 = now): today's occurrence while it is still ahead, else tomorrow's.
    // Rolled by calendar day in the zone itself, so the machine's own clock and date never leak in.
    Q_INVOKABLE static qint64 nextMoment(int hour, int minute, const QString &tz = {}, qint64 nowMs = 0);
};
