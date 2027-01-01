#include "schedule.h"

#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QTimeZone>
#include <algorithm>

namespace {

bool isNumber(const QString &s, int lo, int hi, int *out = nullptr) {
    bool ok = false;
    const int v = s.toInt(&ok);
    if (!ok || v < lo || v > hi || s.isEmpty() || !s.at(0).isDigit())
        return false;
    if (out)
        *out = v;
    return true;
}

const QList<int> hourSteps = {1, 2, 3, 4, 6, 8, 12};

QTimeZone zone(const QString &tz) {
    if (!tz.isEmpty()) {
        const QTimeZone z(tz.toUtf8());
        if (z.isValid())
            return z;
    }
    return QTimeZone::systemTimeZone();
}

// Qt's weekday (1 = Monday … 7 = Sunday) of a cron weekday (0 or 7 = Sunday)
int qtDay(int cronDay) { return cronDay % 7 == 0 ? 7 : cronDay; }

} // namespace

QVariantMap Schedule::parse(const QString &cronIn, qint64 onceAt) {
    QVariantMap s{{"preset", "cron"}, {"minute", 0}, {"hour", 9}, {"every", 1}, {"days", QVariantList{1}}, {"dom", 1}};
    if (onceAt > 0) {
        const QVariantMap p = parts(onceAt);
        s.insert("preset", "once");
        s.insert("hour", p.value("hour"));
        s.insert("minute", p.value("minute"));
        return s;
    }
    const QStringList f = cronIn.simplified().split(' ', Qt::SkipEmptyParts);
    if (f.size() != 5)
        return s;
    int m = 0, h = 0, n = 0, d = 0;
    if (!isNumber(f[0], 0, 59, &m) || f[3] != "*")
        return s;
    s.insert("minute", m);
    // hourly: "M * * * *" or "M */N * * *"
    if (f[2] == "*" && f[4] == "*") {
        if (f[1] == "*") {
            s.insert("preset", "hourly");
            s.insert("every", 1);
            return s;
        }
        if (f[1].startsWith("*/") && isNumber(f[1].mid(2), 1, 23, &n) && hourSteps.contains(n)) {
            s.insert("preset", "hourly");
            s.insert("every", n);
            return s;
        }
    }
    if (!isNumber(f[1], 0, 23, &h))
        return s;
    s.insert("hour", h);
    if (f[2] == "*" && f[4] == "*") {
        s.insert("preset", "daily");
        return s;
    }
    if (f[2] == "*" && f[4] == "1-5") {
        s.insert("preset", "weekdays");
        return s;
    }
    if (f[2] == "*") { // a list of single weekdays
        QList<int> days;
        for (const QString &p : f[4].split(',')) {
            int v = 0;
            if (!isNumber(p, 0, 7, &v))
                return s;
            v %= 7;
            if (!days.contains(v))
                days.append(v);
        }
        std::sort(days.begin(), days.end());
        QVariantList dl;
        for (int v : days)
            dl.append(v);
        s.insert("preset", "weekly");
        s.insert("days", dl);
        return s;
    }
    if (f[4] == "*" && isNumber(f[2], 1, 31, &d)) {
        s.insert("preset", "monthly");
        s.insert("dom", d);
        return s;
    }
    return s;
}

QString Schedule::compose(const QVariantMap &s) {
    const QString preset = s.value("preset").toString();
    const int m = std::clamp(s.value("minute").toInt(), 0, 59), h = std::clamp(s.value("hour").toInt(), 0, 23);
    if (preset == "once")
        return {};
    if (preset == "hourly") {
        const int n = s.value("every", 1).toInt();
        return n <= 1 ? QString("%1 * * * *").arg(m) : QString("%1 */%2 * * *").arg(m).arg(n);
    }
    if (preset == "daily")
        return QString("%1 %2 * * *").arg(m).arg(h);
    if (preset == "weekdays")
        return QString("%1 %2 * * 1-5").arg(m).arg(h);
    if (preset == "weekly") {
        QList<int> days;
        for (const auto &v : s.value("days").toList()) {
            const int d = v.toInt() % 7;
            if (d >= 0 && !days.contains(d))
                days.append(d);
        }
        std::sort(days.begin(), days.end());
        if (days.isEmpty())
            days = {1};
        QStringList ds;
        for (int d : days)
            ds << QString::number(d);
        return QString("%1 %2 * * %3").arg(m).arg(h).arg(ds.join(','));
    }
    if (preset == "monthly")
        return QString("%1 %2 %3 * *").arg(m).arg(h).arg(std::clamp(s.value("dom").toInt(), 1, 31));
    return s.value("cron").toString().simplified();
}

QString Schedule::describe(const QString &cron, qint64 onceAt, const QString &tz, qint64 nowMs) const {
    if (onceAt > 0)
        return tr("Once, %1").arg(when(onceAt, tz, false, nowMs));
    const QVariantMap s = parse(cron);
    const QString preset = s.value("preset").toString();
    const int m = s.value("minute").toInt(), h = s.value("hour").toInt();
    const QString at = timeText(h, m);
    if (preset == "hourly") {
        const int n = s.value("every").toInt();
        const QString mm = QStringLiteral(":%1").arg(m, 2, 10, QChar('0'));
        return n <= 1 ? tr("Every hour at %1").arg(mm) : tr("Every %1 hours at %2").arg(n).arg(mm);
    }
    if (preset == "daily")
        return tr("Every day at %1").arg(at);
    if (preset == "weekdays")
        return tr("Weekdays at %1").arg(at);
    if (preset == "weekly") {
        QList<int> days;
        for (const auto &v : s.value("days").toList())
            days << v.toInt();
        if (days.size() == 7)
            return tr("Every day at %1").arg(at);
        if (days == QList<int>{1, 2, 3, 4, 5})
            return tr("Weekdays at %1").arg(at);
        if (days == QList<int>{0, 6})
            return tr("Weekends at %1").arg(at);
        // Monday first
        std::sort(days.begin(), days.end(), [](int a, int b) { return qtDay(a) < qtDay(b); });
        QStringList names;
        const QLocale loc;
        for (int d : days)
            names << (days.size() == 1 ? loc.dayName(qtDay(d), QLocale::LongFormat) : loc.dayName(qtDay(d), QLocale::ShortFormat));
        return tr("Every %1 at %2").arg(names.size() == 2 ? tr("%1 and %2").arg(names[0], names[1]) : names.join(", ")).arg(at);
    }
    if (preset == "monthly")
        return tr("Monthly on day %1 at %2").arg(s.value("dom").toInt()).arg(at);
    const QString c = cron.simplified();
    return c.isEmpty() ? tr("No timetable") : tr("Custom: %1").arg(c);
}

bool Schedule::use24h() {
    const QString f = QLocale().timeFormat(QLocale::ShortFormat);
    return !f.contains('a', Qt::CaseInsensitive);
}

QString Schedule::timeText(int hour, int minute) {
    const QTime t(std::clamp(hour, 0, 23), std::clamp(minute, 0, 59));
    return use24h() ? t.toString("HH:mm") : QLocale().toString(t, QStringLiteral("h:mm AP"));
}

QString Schedule::localZone() { return QString::fromUtf8(QTimeZone::systemTimeZoneId()); }

QStringList Schedule::zones() {
    static QStringList all;
    if (all.isEmpty()) {
        for (const QByteArray &id : QTimeZone::availableTimeZoneIds()) {
            const QString s = QString::fromUtf8(id);
            // IANA ids only: Area/City (and UTC); not the offsets Qt also lists
            if (s == "UTC" || (s.contains('/') && !s.startsWith("UTC") && !s.startsWith("Etc/")))
                all << s;
        }
        all.sort();
    }
    return all;
}

QStringList Schedule::findZones(const QString &query) {
    const QStringList words = query.toLower().replace('_', ' ').split(QRegularExpression("[\\s/]+"), Qt::SkipEmptyParts);
    QStringList out;
    for (const QString &z : zones()) {
        const QString hay = QString(z).toLower().replace('_', ' ');
        if (std::all_of(words.begin(), words.end(), [&](const QString &w) { return hay.contains(w); }))
            out << z;
    }
    return out;
}

QString Schedule::nextText(qint64 ms, qint64 nowMs) const {
    if (ms <= 0)
        return {};
    const qint64 diff = ms - nowMs;
    if (diff < 60'000)
        return tr("next in under a minute");
    if (diff < 3'600'000)
        return tr("next in %1 min").arg((diff + 30'000) / 60'000);
    if (diff < 86'400'000)
        return tr("next in %1 h").arg(qMax<qint64>(1, (diff + 1'800'000) / 3'600'000));
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(ms);
    const QString time = timeText(at.time().hour(), at.time().minute());
    if (diff < 6 * 86'400'000LL)
        return tr("next %1 %2").arg(QLocale().dayName(at.date().dayOfWeek(), QLocale::ShortFormat), time);
    return tr("next %1 %2").arg(QLocale().toString(at.date(), QLocale::ShortFormat), time);
}

QString Schedule::ago(qint64 ms, qint64 nowMs) const {
    const qint64 s = qMax<qint64>(0, (nowMs - ms) / 1000);
    if (s < 60)
        return tr("just now");
    if (s < 3600)
        return tr("%1m").arg(s / 60);
    if (s < 86400)
        return tr("%1h").arg(s / 3600);
    return tr("%1d").arg(s / 86400);
}

QString Schedule::duration(qint64 ms) const {
    const qint64 s = qMax<qint64>(0, ms / 1000);
    if (s < 60)
        return tr("%1 s").arg(s);
    if (s < 3600)
        return tr("%1 min").arg((s + 30) / 60);
    const qint64 mins = (s + 30) / 60;
    return mins % 60 ? tr("%1 h %2 min").arg(mins / 60).arg(mins % 60) : tr("%1 h").arg(mins / 60);
}

QString Schedule::runText(const QVariantMap &r) const {
    const QString st = r.value("status").toString(), err = r.value("error").toString();
    const qint64 started = r.value("started").toLongLong(), ended = r.value("ended").toLongLong();
    const QString took = ended > 0 && started > 0 ? duration(ended - started) : QString();
    if (st == "starting")
        return tr("Starting");
    if (st == "running")
        return tr("Running");
    if (st == "done")
        return took.isEmpty() ? tr("Finished") : tr("Finished · %1").arg(took);
    if (st == "needs_you")
        return r.value("answered").toBool() ? tr("Needed you · answered") : tr("Needs you");
    if (st == "error")
        return err.isEmpty() ? tr("Failed") : tr("Failed: %1").arg(err);
    if (st == "stopped")
        return err.isEmpty() ? tr("Stopped") : tr("Stopped: %1").arg(err);
    if (st == "skipped") {
        const int n = r.value("repeats").toInt();
        return n > 1 ? tr("Skipped ×%1: the previous run was still going").arg(n) : tr("Skipped: the previous run was still going");
    }
    if (st == "start_failed") {
        const int n = r.value("attempts").toInt();
        return n > 1 ? tr("Couldn't start: %1 (tried %2×)").arg(err).arg(n) : tr("Couldn't start: %1").arg(err);
    }
    return st;
}

QString Schedule::when(qint64 ms, const QString &tz, bool timeOnly, qint64 nowMs) const {
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(ms, zone(tz));
    const QString time = timeText(at.time().hour(), at.time().minute());
    if (timeOnly)
        return time;
    const QLocale loc;
    const QDateTime now = nowMs ? QDateTime::fromMSecsSinceEpoch(nowMs, zone(tz)) : QDateTime::currentDateTime(zone(tz));
    if (at.date().year() != now.date().year()) // (another year: say which)
        return tr("%1 %2 %3 %4 %5", "weekday, day, month, year, time")
            .arg(loc.dayName(at.date().dayOfWeek(), QLocale::ShortFormat))
            .arg(at.date().day())
            .arg(loc.monthName(at.date().month(), QLocale::ShortFormat))
            .arg(at.date().year())
            .arg(time);
    return tr("%1 %2 %3 %4", "weekday, day, month, time")
        .arg(loc.dayName(at.date().dayOfWeek(), QLocale::ShortFormat))
        .arg(at.date().day())
        .arg(loc.monthName(at.date().month(), QLocale::ShortFormat), time);
}

QVariantMap Schedule::parts(qint64 ms, const QString &tz) {
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(ms, zone(tz));
    return {{"year", at.date().year()}, {"month", at.date().month()}, {"day", at.date().day()},
            {"hour", at.time().hour()}, {"minute", at.time().minute()}};
}

qint64 Schedule::moment(int year, int month, int day, int hour, int minute, const QString &tz) {
    const QDate d(year, month, day);
    if (!d.isValid())
        return 0;
    return QDateTime(d, QTime(std::clamp(hour, 0, 23), std::clamp(minute, 0, 59)), zone(tz)).toMSecsSinceEpoch();
}

qint64 Schedule::nextMoment(int hour, int minute, const QString &tz, qint64 nowMs) {
    const QTimeZone z = zone(tz);
    const qint64 now = nowMs > 0 ? nowMs : QDateTime::currentMSecsSinceEpoch();
    const QDateTime at = QDateTime::fromMSecsSinceEpoch(now, z);
    QDateTime t(QDate(at.date().year(), at.date().month(), at.date().day()),
                QTime(std::clamp(hour, 0, 23), std::clamp(minute, 0, 59)), z);
    // addDays keeps the local time across month and year rollover and DST changes
    if (t.toMSecsSinceEpoch() <= now)
        t = t.addDays(1);
    return t.toMSecsSinceEpoch();
}
