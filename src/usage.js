.pragma library

// Settings → Usage: what the page shows of a usage report (switchboard-core:
// docs/site/reference/client-contract.md, "Usage page"). The same rules as Android's
// UsageModel.kt: change both. Pure functions, nothing translated or formatted.

// An older server's GET /usage rows as a report: sums only, nothing over time.
function legacy(rows, days, now) {
    const all = (rows || []).map(r => Object.assign({}, r, { bucket: 0, provider_id: accountOf(r) }))
    return { days: days, bucket: "", now: now, buckets: [], rows: all, today: null, previous: { complete: false, rows: [] }, plans: [] }
}

function accountOf(row) { return row.provider_id !== undefined ? row.provider_id : String(row.model_id).split("/")[0] }

function tokensOf(r) { return typeof r.tokens === "number" ? r.tokens : (r.input || 0) + (r.cache_write || 0) + (r.cached || 0) + (r.output || 0) }

function sum(rows) {
    const s = { tokens: 0, requests: 0, cost: 0, input: 0, cached: 0, output: 0 }
    for (const r of rows) {
        s.tokens += tokensOf(r)
        s.requests += r.requests || 0
        s.cost += r.cost || 0
        s.input += (r.input || 0) + (r.cache_write || 0)
        s.cached += r.cached || 0
        s.output += r.output || 0
    }
    return s
}

function grouped(rows, keyOf) {
    const by = new Map()
    for (const r of rows) {
        const k = keyOf(r)
        if (!by.has(k)) by.set(k, [])
        by.get(k).push(r)
    }
    return by
}

// A function of an id, asked once for each (the app's own lookups are slow by the thousand).
function once(f) {
    const known = new Map()
    return id => { if (!known.has(id)) known.set(id, f(id)); return known.get(id) }
}

// Makes a ListModel's rows ({ key }) those of ids, in place: a row that stays keeps its
// delegate, and with it the keyboard focus.
function sync(list, ids) {
    for (let i = 0; i < ids.length; i++) {
        let at = i
        while (at < list.count && list.get(at).key !== ids[i]) at++
        if (at === list.count) list.insert(i, { key: ids[i] })
        else if (at !== i) list.move(at, i, 1)
    }
    if (list.count > ids.length) list.remove(ids.length, list.count - ids.length)
}

// The rows' share of each account, in the order given: [{ account, value }]
function parts(rows, order, metric) {
    const by = grouped(rows, accountOf)
    return order.filter(a => by.has(a)).map(a => ({ account: a, value: sum(by.get(a))[metric] })).filter(p => p.value > 0)
}

// filter: { accounts: [ids], models: [names] }, empty: all. nameOf: a model id's short name.
// planOf: whether an account is a subscription. metric: "tokens", "cost" or "requests" (the chart's;
// what cost nothing is drawn as tokens: the view's metric).
function view(report, filter, modelName, isPlan, wanted) {
    const nameOf = once(modelName), planOf = once(isPlan)
    const inAccounts = r => filter.accounts.length === 0 || filter.accounts.includes(accountOf(r))
    const inModels = r => filter.models.length === 0 || filter.models.includes(nameOf(r.model_id))
    const both = r => inAccounts(r) && inModels(r)
    const rows = report.rows.filter(both)
    const all = sum(report.rows), total = sum(rows)
    const metric = wanted === "cost" && !(total.cost > 0) ? "tokens" : wanted
    // by what each used in the whole period, filters aside: a filter never moves a colour
    const order = Array.from(grouped(report.rows, accountOf), ([id, rs]) => ({ id: id, tokens: sum(rs).tokens }))
        .sort((a, b) => b.tokens - a.tokens).map(a => a.id)
    // no price, but a plan pays for it
    const covered = rs => rs.length > 0 && sum(rs).cost === 0 && rs.every(r => planOf(accountOf(r)))
    const byTokens = (a, b) => b.tokens - a.tokens
    const line = (rs, extra) => Object.assign(sum(rs), { plan: covered(rs), parts: parts(rs, order, "tokens") }, extra)

    const accounts = Array.from(grouped(report.rows.filter(inModels), accountOf),
        ([id, rs]) => line(rs, { id: id, shown: filter.accounts.includes(id) })).sort(byTokens)
    const models = Array.from(grouped(report.rows.filter(inAccounts), r => nameOf(r.model_id)),
        ([name, rs]) => line(rs, { id: name, shown: filter.models.includes(name) })).sort(byTokens)
    const projects = Array.from(grouped(rows, r => r.operator ? " operator" : r.project_id), ([id, rs]) => line(rs, {
        id: id, operator: !!rs[0].operator,
        models: Array.from(grouped(rs, r => r.model_id), ([m, ms]) => line(ms, { id: m, name: nameOf(m), account: accountOf(ms[0]) })).sort(byTokens)
    })).sort(byTokens)
    const top = Array.from(grouped(rows, r => nameOf(r.model_id)), ([name, rs]) => ({ name: name, tokens: sum(rs).tokens })).sort(byTokens)[0]

    const at = grouped(report.rows, r => r.bucket)
    const series = report.buckets.map((b, i) => {
        const here = at.get(i) || [], shown = here.filter(both), next = report.buckets[i + 1]
        return { start: b.start, local: b.local, future: b.start > report.now, now: b.start <= report.now && (!next || next.start > report.now),
                 all: sum(here)[metric], value: sum(shown)[metric], parts: parts(shown, order, metric) }
    })

    const before = report.previous.complete ? sum(report.previous.rows.filter(both)).tokens : 0
    return {
        filtered: filter.accounts.length > 0 || filter.models.length > 0,
        total: total, metric: metric, share: all.tokens > 0 ? total.tokens / all.tokens : 0,
        today: report.today ? sum(report.today.filter(both)) : null,
        change: before > 0 ? (total.tokens - before) / before : null, // (null: nothing to compare with)
        plan: covered(rows), order: order, accounts: accounts, models: models, projects: projects, series: series,
        top: top ? { name: top.name, share: total.tokens > 0 ? top.tokens / total.tokens : 0 } : null,
        peak: series.reduce((m, b) => Math.max(m, b.all), 0),
        plans: report.plans.filter(p => filter.accounts.length === 0 || filter.accounts.includes(p.provider_id))
    }
}

// A plan's windows at a time (ms): { key, percent, resetsAt, left, passed, reset, limited, level }
// level: "", "warn" (from 80%) or "bad" (used up).
function planWindows(plan, now) {
    return plan.windows.map(w => {
        const reset = w.resets_at <= now, limited = !reset && !!w.limited
        return { key: w.key, percent: w.used_percent, resetsAt: w.resets_at, left: w.resets_at - now, reset: reset, limited: limited,
                 passed: Math.max(0, Math.min(1, 1 - (w.resets_at - now) / w.length)),
                 level: reset ? "" : limited || w.used_percent >= 100 ? "bad" : w.used_percent >= 80 ? "warn" : "" }
    })
}
