#include "modelnames.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace {

QString str(const QVariantMap &m, const char *key) { return m.value(QLatin1String(key)).toString(); }

QString capitalized(const QString &s) { return s.left(1).toUpper() + s.mid(1); }

QString versionText(const QString &major, const QString &minor) { return minor.isEmpty() ? major : major + QLatin1Char('.') + minor; }

// "claude-opus-5-6", "claude-opus-5.5", "claude-3-5-sonnet-20241022" → "Opus 5.6"…; "" for any other
QString claudeName(const QString &id) {
    static const QRegularExpression now(QStringLiteral(R"(^claude-([a-z]+)-(\d{1,2})(?:[-.](\d{1,2}))?(?:-\d{8}|-latest)?$)"));
    static const QRegularExpression old(QStringLiteral(R"(^claude-(\d{1,2})(?:[-.](\d{1,2}))?-([a-z]+)(?:-\d{8}|-latest)?$)"));
    if (const auto m = now.match(id); m.hasMatch())
        return capitalized(m.captured(1)) + QLatin1Char(' ') + versionText(m.captured(2), m.captured(3));
    if (const auto m = old.match(id); m.hasMatch())
        return capitalized(m.captured(3)) + QLatin1Char(' ') + versionText(m.captured(1), m.captured(2));
    return {};
}

// "gpt-5.5-codex" → "GPT 5.5 Codex", "qwen4-35b-a3b" → "Qwen4 35B A3B"
QString idInWords(const QString &id) {
    static const QRegularExpression account(QStringLiteral("^pv_\\w*$")), split(QStringLiteral("[-_:\\s]+")), dated(QStringLiteral("^\\d{8}$")),
        minor(QStringLiteral(R"((^|-)(\d{1,2})-([1-9]\d?|0)(?=-|$))")), initials(QStringLiteral("^[b-df-hj-np-tv-xz]{2,4}$")),
        day(QStringLiteral("-\\d{4}-\\d{2}-\\d{2}(?!\\d)")), size(QStringLiteral("^a?\\d+b$"));
    if (account.match(id).hasMatch())
        return {};
    QStringList words;
    for (const QString &w : QString(id).remove(day).replace(minor, QStringLiteral("\\1\\2.\\3")).split(split, Qt::SkipEmptyParts))
        if (!dated.match(w).hasMatch() && w != QLatin1String("latest"))
            words << (initials.match(w).hasMatch() || size.match(w).hasMatch() ? w.toUpper() : capitalized(w));
    return words.join(QLatin1Char(' '));
}

struct Family {
    QString key;
    QList<int> version;
    int stamp = 0; // mistral-large-2411's: it tells apart only what has the same version
};

// claude-opus-4-6 and claude-opus-5-5 are one family, gpt-5 and gpt-5-mini two; a date is no version
Family family(const QString &name) {
    static const QRegularExpression split(QStringLiteral("[-_.:/]")), number(QStringLiteral("^\\d{1,3}$")), stamp(QStringLiteral("^\\d{4}$")), date(QStringLiteral("^\\d{6,}$")),
        day(QStringLiteral("-\\d{4}-\\d{2}-\\d{2}(?!\\d)"));
    Family f;
    QStringList words;
    for (const QString &t : name.toLower().remove(day).split(split)) {
        if (number.match(t).hasMatch())
            f.version << t.toInt();
        else if (stamp.match(t).hasMatch())
            f.stamp = t.toInt();
        else if (!date.match(t).hasMatch())
            words << t;
    }
    f.key = words.join(QLatin1Char('-'));
    return f;
}

bool newer(const QList<int> &a, const QList<int> &b) {
    for (int i = 0; i < std::max(a.size(), b.size()); ++i)
        if (a.value(i) != b.value(i))
            return a.value(i) > b.value(i);
    return false;
}

bool newer(const Family &a, const Family &b) {
    return a.version == b.version ? a.stamp > b.stamp : newer(a.version, b.version);
}

} // namespace

QString ModelNames::shortName(const QVariantMap &model) {
    const QVariantMap caps = model.value(QStringLiteral("caps")).toMap();
    if (const QString own = str(caps, "label_user").trimmed(); !own.isEmpty())
        return own;
    const QString id = str(model, "name").section(QLatin1Char('/'), -1);
    if (const QString claude = claudeName(id); !claude.isEmpty())
        return claude;
    QString label = str(caps, "label").section(QStringLiteral(": "), -1).simplified();
    if (label.startsWith(QLatin1String("Claude ")))
        label = label.mid(7);
    return label.isEmpty() ? id : label;
}

QString ModelNames::friendlyName(const QVariantMap &model) {
    const QString name = shortName(model), id = str(model, "name").section(QLatin1Char('/'), -1);
    return name == id && str(model.value(QStringLiteral("caps")).toMap(), "label_user").trimmed().isEmpty() ? idInWords(id) : name;
}

QHash<QString, ModelNames::Name> ModelNames::names(const QVariantList &models, const QVariantList &providers) {
    QHash<QString, QString> accounts;
    for (const auto &p : providers)
        accounts.insert(str(p.toMap(), "id"), str(p.toMap(), "name"));
    QHash<QString, Name> out;
    QHash<QString, QHash<QString, int>> having; // name → account → how many
    for (const auto &v : models) {
        const QVariantMap m = v.toMap();
        const QString provider = str(m, "provider_id"), name = shortName(m);
        out.insert(str(m, "id"), {name, accounts.value(provider), false});
        ++having[name.toLower()][provider];
    }
    for (const auto &v : models) {
        const QVariantMap m = v.toMap();
        Name &n = out[str(m, "id")];
        const auto same = having.value(shortName(m).toLower());
        n.shared = same.size() > 1;
        if (same.value(str(m, "provider_id")) > 1 && str(m.value(QStringLiteral("caps")).toMap(), "label_user").trimmed().isEmpty())
            n.name = str(m, "name");
    }
    return out;
}

bool ModelNames::isSubscription(const QString &kind) {
    return kind == QLatin1String("claude-subscription") || kind == QLatin1String("chatgpt-plan");
}

QString ModelNames::contextText(int tokens) {
    if (tokens <= 0)
        return {};
    if (tokens < 999500)
        return QStringLiteral("%1k").arg(qRound(tokens / 1000.0));
    const double m = tokens / 1e6;
    return (std::abs(m - std::round(m)) < 0.05 ? QString::number(qRound(m)) : QString::number(m, 'f', 1)) + QLatin1Char('M');
}

QVariantList ModelNames::ordered(const QVariantList &models, const QString &kind) {
    if (kind != QLatin1String("anthropic") && kind != QLatin1String("claude-subscription"))
        return models;
    QList<QPair<Family, QVariant>> all;
    for (const auto &m : models)
        all << qMakePair(family(str(m.toMap(), "name")), m);
    std::stable_sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return newer(a.first, b.first); });
    QVariantList out;
    for (const auto &m : std::as_const(all))
        out << m.second;
    return out;
}

QSet<QString> ModelNames::olderIds(const QVariantList &models, const QStringList &keep) {
    QHash<QString, Family> newest;
    QList<QPair<QString, Family>> all;
    for (const auto &m : models) {
        const Family f = family(str(m.toMap(), "name"));
        all << qMakePair(str(m.toMap(), "id"), f);
        if (!newest.contains(f.key) || newer(f, newest.value(f.key)))
            newest.insert(f.key, f);
    }
    QSet<QString> out;
    for (const auto &[id, f] : std::as_const(all)) {
        const Family top = newest.value(f.key);
        const bool latest = f.stamp == 0 && f.version == top.version; // (gpt-4 beside gpt-4-0613)
        if (!f.key.isEmpty() && (!f.version.isEmpty() || f.stamp > 0) && !latest && !keep.contains(id) && newer(top, f))
            out.insert(id);
    }
    return out;
}

QVariantList ModelNames::rows(const QVariantList &models, const QVariantList &providers, const QHash<QString, Name> &names,
                              const QString &query, const QStringList &keep, const QStringList &unfolded) {
    QStringList order;
    QHash<QString, QString> kinds;
    for (const auto &p : providers) {
        order << str(p.toMap(), "id");
        kinds.insert(order.last(), str(p.toMap(), "kind"));
    }
    QHash<QString, QVariantList> groups;
    for (const auto &m : models) {
        const QString provider = str(m.toMap(), "provider_id");
        if (!order.contains(provider))
            order << provider;
        groups[provider] << m;
    }
    const auto row = [&names](const QVariant &v, const QString &group) {
        const QVariantMap m = v.toMap(), caps = m.value(QStringLiteral("caps")).toMap();
        const Name n = names.value(str(m, "id"), {shortName(m), {}, false});
        const int own = caps.value(QStringLiteral("context_user")).toInt();
        const QVariant tools = caps.value(QStringLiteral("tools"));
        return QVariantMap{{"type", "model"}, {"id", str(m, "id")}, {"group", group}, {"name", n.name}, {"account", n.account},
                           {"context", contextText(own > 0 ? own : caps.value(QStringLiteral("context")).toInt())},
                           {"chatOnly", tools.isValid() && !tools.isNull() && !tools.toBool()},
                           {"untested", m.value(QStringLiteral("untested")).toBool()}, {"testing", m.value(QStringLiteral("testing")).toBool()}};
    };

    QVariantList out;
    const QStringList words = query.toLower().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty()) {
        for (const QString &g : std::as_const(order)) {
            const QVariantList all = ordered(groups.value(g), kinds.value(g));
            const QSet<QString> older = olderIds(all, keep);
            for (const auto &m : all)
                if (!older.contains(str(m.toMap(), "id")))
                    out << row(m, g);
            if (older.isEmpty())
                continue;
            const bool open = unfolded.contains(g);
            out << QVariantMap{{"type", "older"}, {"id", QString()}, {"group", g}, {"count", int(older.size())}, {"open", open}};
            for (const auto &m : all)
                if (open && older.contains(str(m.toMap(), "id")))
                    out << row(m, g);
        }
        return out;
    }

    struct Match {
        int inName;
        Family family;
        QVariantMap row;
    };
    QList<Match> found;
    for (const QString &g : std::as_const(order))
        for (const auto &m : groups.value(g)) {
            const QVariantMap r = row(m, QString());
            const QString name = (str(r, "name") + QLatin1Char(' ') + str(m.toMap(), "name")).toLower(), account = str(r, "account").toLower();
            const bool all = std::all_of(words.begin(), words.end(), [&](const QString &w) { return name.contains(w) || account.contains(w); });
            if (all)
                found << Match{int(std::count_if(words.begin(), words.end(), [&](const QString &w) { return name.contains(w); })),
                               family(str(m.toMap(), "name")), r};
        }
    std::stable_sort(found.begin(), found.end(), [](const Match &a, const Match &b) {
        return a.inName != b.inName ? a.inName > b.inName : newer(a.family, b.family);
    });
    for (const Match &m : std::as_const(found))
        out << m.row;
    return out;
}
