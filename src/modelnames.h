#pragma once

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// How models read in the pickers (switchboard-core: docs/site/reference/client-contract.md,
// "Model picker"). The same rules as Android's ModelNames.kt: change both. Pure functions on
// GET /models and GET /providers.
namespace ModelNames {

struct Name {
    QString name;        // "Opus 5.6"
    QString account;     // the provider's name
    bool shared = false; // another account has a model of this name: the account has to show
};

// "Opus 5.6": the user's own name as it is, else a Claude id tidied, else the vendor's label,
// else the id after its last "/".
QString shortName(const QVariantMap &model);

// The same, but never an id: a model no one has named gets its id's words ("gpt-5.5-codex" →
// "GPT 5.5 Codex"), without its account's ("pv_…"). "" when the id has nothing else.
QString friendlyName(const QVariantMap &model);

// Every model's name, by id. Two of one account that read the same show their ids instead.
QHash<QString, Name> names(const QVariantList &models, const QVariantList &providers);

// Whether a provider of this kind is the user's subscription: its models answer agents only,
// never Switchboard's own calls, and have no price.
bool isSubscription(const QString &kind);

// Below 1M in thousands ("400k"), else in millions ("1M", "1.5M"); "" when unknown.
QString contextText(int tokens);

// One account's models as its list shows them: Claude accounts newest first, others as given.
QVariantList ordered(const QVariantList &models, const QString &kind);

// The ids that fold as older: a family's versions below its highest (never one in keep, nor a
// name without a version).
QSet<QString> olderIds(const QVariantList &models, const QStringList &keep);

// The picker's rows for the models offered. No query: by account, each {type: "model", group,
// …}, with {type: "older", group, count, open} before an account's older ones (listed when
// unfolded has the account). With one: a flat list of what has every word in its name, id or
// account, the best match first.
QVariantList rows(const QVariantList &models, const QVariantList &providers, const QHash<QString, Name> &names,
                  const QString &query, const QStringList &keep, const QStringList &unfolded);

} // namespace ModelNames
