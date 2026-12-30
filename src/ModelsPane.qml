import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Switchboard

// Settings → Models: the model providers (your own servers and vendors' APIs) with their
// models, memory search's embedding model, and adding a provider. Keys stay on the
// Switchboard machine: agent containers reach models only through Switchboard, which adds
// the key.
ColumnLayout {
    id: pane
    spacing: 28
    property bool active: false     // the page is open (memory search follows its embedding then)
    property string testing: ""
    property string err: ""
    property bool busy: false
    property string kind: "openai-compatible" // the provider being added
    readonly property var kinds: [
        { id: "openai-compatible", name: qsTr("Self-hosted"), icon: "server", hint: qsTr("Any server with an OpenAI-compatible API, such as one on your own hardware. The key is optional."), url: "" },
        { id: "anthropic", name: qsTr("Anthropic"), icon: "sparkles", hint: qsTr("Claude models, with an API key from the Claude Console."), url: "https://platform.claude.com/settings/keys" },
        { id: "openai", name: qsTr("OpenAI"), icon: "bot", hint: qsTr("GPT and o-series models, with an API key from the OpenAI platform."), url: "https://platform.openai.com/api-keys" },
        { id: "google", name: qsTr("Google"), icon: "shapes", hint: qsTr("Gemini models, with an API key from Google AI Studio."), url: "https://aistudio.google.com/apikey" },
        { id: "openrouter", name: qsTr("OpenRouter"), icon: "route", hint: "", url: "" }, // its own guided setup (OpenRouterConnect)
        // Anthropic's second way in (picked under Anthropic, not in the kinds' row): the plan's
        // token, for Claude Code (switchboard-core: docs/site/how-to/claude-subscription.md)
        { id: "claude-subscription", name: qsTr("Claude subscription"), icon: "sparkles", under: "anthropic",
          hint: qsTr("Your Claude Pro or Max plan, for agents only, through the official Claude Code. Run claude setup-token in a terminal and paste the token it prints: it's valid for a year and stays on the server."),
          url: "" },
        // OpenAI's second way in: signing in with ChatGPT (switchboard-core: docs/site/how-to/chatgpt-plan.md)
        { id: "chatgpt-plan", name: qsTr("ChatGPT plan"), icon: "bot", under: "openai", hint: "", url: "" }
    ].filter(k => k.id !== "chatgpt-plan" || backend.chatGptPlanSupported)
    // a kind with a guided setup of its own instead of the form
    readonly property bool guided: kind === "openrouter" || kind === "chatgpt-plan"
    readonly property var chatGpt: backend.providers.find(p => p.kind === "chatgpt-plan") || null
    function chatGptState(p) {
        const c = p.chatgpt_plan || {}
        return c.state === "reconnect" ? { text: qsTr("sign in again"), icon: "unplug", tint: Ui.bad }
             : !c.consent ? { text: qsTr("not confirmed"), icon: "circle-help", tint: Ui.warn }
             : c.state === "limit" ? { text: qsTr("limit reached"), icon: "gauge", tint: Ui.warn } : { text: qsTr("connected"), icon: "circle-check", tint: Ui.ok }
    }
    property string chatGptErr: ""
    property bool chatGptTried: false // a sign-in was started here
    function chatGptSignIn(other) {
        chatGptErr = ""
        chatGptTried = true
        backend.connectChatGptPlan(other, (e, r) => {
            pane.chatGptErr = e === "cancelled" ? "" : e ? plainErr(e) : r.warning || ""
            if (e) return
            setOpen(r.provider.id, true)
            // (the page closed meanwhile: its card asks instead)
            if (pane.active && !(r.provider.chatgpt_plan || {}).consent) planUse.open()
        })
    }
    property bool planSaving: false
    function planConsent(body, done) {
        planSaving = true
        backend.request("PUT", "/chatgpt-plan/consent", body, (e) => {
            planSaving = false
            pane.err = e ? plainErr(e) : ""
            backend.refresh()
            if (!e && done) done()
        })
    }
    readonly property var kindInfo: kinds.find(k => k.id === kind)
    function kindOf(id) { return kinds.find(k => k.id === id) || kinds[0] }
    // a Claude subscription's token: when it runs out (ms, 0: never), and how near that is
    function tokenEnd(p) { return p.kind === "claude-subscription" ? (p.expires || 0) : 0 }
    function tokenState(p) {
        const end = tokenEnd(p)
        if (!end) return ""
        const left = end - pane.now
        return left <= 0 ? "expired" : left < 30 * 86400000 ? "soon" : "ok"
    }
    // (the time tokenState reads: a binding on Date.now() alone wouldn't move while the page is open)
    property double now: Date.now()
    Timer { interval: 600000; repeat: true; running: pane.active; triggeredOnStart: true; onTriggered: pane.now = Date.now() }
    function dateOf(ms) { return new Date(ms).toLocaleDateString(Qt.locale(), "d MMM yyyy") } // (the full year: it's a year away)
    // replacing a subscription's token (one at a time, like a rename, and not while one is
    // open: they share rowErr). What's typed lives here: the cards are rebuilt on every reload.
    property string replacing: ""
    property string tokenDraft: ""
    function startReplace(p) {
        if (rowBusy) return
        if (replacing === p.id) { closeReplace(); return }
        closeRename()
        rowErr = ""; tokenDraft = ""
        focusToken = true
        replacing = p.id
    }
    property bool focusToken: false // (the editor just opened: its field takes the focus once, not at every reload)
    function closeReplace() {
        if (rowBusy) return
        replacing = ""; tokenDraft = ""; rowErr = ""
    }
    function replaceToken(p, token) {
        token = keyText("claude-subscription", token)
        if (rowBusy || !token || keyProblem("claude-subscription", token)) return // (said under the field already)
        rowBusy = p.id
        rowErr = ""
        // (an owner change the server confirms, as a rename: the token is in the held body only,
        //  never in the confirmation's purpose or path, which another device shows)
        backend.requestConfirmed("PATCH", "/providers/" + p.id, { api_key: token }, qsTr("Replace this Claude subscription's token"), (e) => {
            rowBusy = ""
            if (!pane.active) closeReplace() // (the page closed meanwhile: the typed token goes, whatever the answer)
            if (e === "cancelled") return // (given up: the field stays, as it was)
            if (e) { rowErr = plainErr(e); return } // the field stays, with what was typed
            if (replacing === p.id) { replacing = ""; tokenDraft = "" }
            backend.refresh()
        })
    }
    // A key as it's sent: trimmed; a setup-token also loses the line breaks and spaces a
    // terminal's wrapped line puts in when it's copied (it has none of its own).
    function keyText(k, key) { return k === "claude-subscription" ? (key || "").replace(/\s+/g, "") : (key || "").trim() }
    // What's wrong with a pasted key, by its form, before it goes through a confirmation the
    // server would then refuse (the server checks the same: switchboard-core:
    // internal/core/claudesub.go, CheckClaudeToken and notAClaudeToken). "" when nothing.
    readonly property string setupTokenPrefix: "sk-ant-oat01-"
    function keyProblem(k, key) {
        key = keyText(k, key)
        if (!key) return ""
        const isToken = key.startsWith(setupTokenPrefix)
        if (k === "claude-subscription")
            return isToken && key.length > setupTokenPrefix.length ? "" : qsTr("That isn't a setup-token: the one claude setup-token prints starts sk-ant-oat01-.")
        return isToken ? qsTr("That's a Claude setup-token: add it with Anthropic → Claude subscription, not as an API key.") : ""
    }
    // the server's words as plain text (its Markdown backticks go)
    function plainErr(e) { return String(e).replace(/`/g, "") }
    property string priceFor: ""   // the model whose prices are being edited
    readonly property var priceModel: priceFor ? (backend.models.find(m => m.id === priceFor) || null) : null
    property var prices: ({})
    // a model's own display name (PATCH /models/{id} label): it came with Operator, at the same
    // API level, so /whoami's "operator" is what says a server takes it
    readonly property bool labelsSupported: backend.operatorSupported
    function editPrices(m) {
        if (priceFor === m.id) { priceFor = ""; return }
        prices = { in: m.caps.price_in ? String(m.caps.price_in) : "", out: m.caps.price_out ? String(m.caps.price_out) : "",
                   cached: m.caps.price_cached ? String(m.caps.price_cached) : "", ctx: m.caps.context_user ? String(m.caps.context_user) : "",
                   label: m.caps.label_user || "" }
        priceFor = m.id
    }
    // ---- renaming a provider (one at a time; what's typed lives here: the cards are rebuilt
    // whenever the list reloads) ----
    property string renaming: ""    // the id of the provider being renamed
    property string renameDraft: ""
    property string rowBusy: ""     // the provider a rename or a service tier is saving
    property string rowErr: ""      // why that failed, shown under the field
    function startRename(p) {
        if (rowBusy) return
        replacing = ""; tokenDraft = "" // (one editor at a time: they share rowErr)
        rowErr = ""
        renameDraft = p.name || ""
        renaming = p.id
    }
    function closeRename() {
        if (rowBusy) return
        renaming = ""; renameDraft = ""; rowErr = ""
    }
    // Names are required and unique (case and spaces aside), 60 characters at most. The
    // server checks too and has the last word.
    function cleanName(name) { return (name || "").trim().split(/\s+/).join(" ") }
    function nameProblem(name, except) {
        const n = cleanName(name).toLowerCase()
        if (!n) return qsTr("Give it a name, like “Work” or “Personal”.")
        if ([...cleanName(name)].length > 60) return qsTr("Keep it to 60 characters.")
        if (backend.providers.some(p => p.id !== except && cleanName(p.name).toLowerCase() === n))
            return qsTr("Another provider is already called that.")
        return ""
    }
    function rename(p, name) {
        if (rowBusy || nameProblem(name, p.id)) return
        rowBusy = p.id
        rowErr = ""
        backend.requestConfirmed("PATCH", "/providers/" + p.id, { name: cleanName(name) }, qsTr("Rename this provider"), (e) => {
            rowBusy = ""
            if (e === "cancelled") return // (given up: the field stays, as it was)
            if (e) { rowErr = e; return } // the field stays, with what was typed
            if (renaming === p.id) { renaming = ""; renameDraft = "" }
            backend.refresh()
        })
    }
    // OpenRouter's service tier: "" its own default (the workspace's), or one sent with every request
    readonly property var tiers: [
        { key: "", name: qsTr("OpenRouter default"), about: qsTr("Whatever your OpenRouter workspace uses.") },
        { key: "default", name: qsTr("Standard"), about: qsTr("The usual speed and price.") },
        { key: "flex", name: qsTr("Flex"), about: qsTr("Cheaper, may be slower or refused when busy.") },
        { key: "priority", name: qsTr("Priority"), about: qsTr("Faster, costs more.") }
    ]
    function setTier(p, key) {
        if (rowBusy || (p.service_tier || "") === key) return
        rowBusy = p.id
        backend.requestConfirmed("PATCH", "/providers/" + p.id, { service_tier: key }, qsTr("Change this provider's service tier"), (e) => {
            rowBusy = ""
            if (e === "cancelled") return // (given up: the row stays, as it was)
            pane.err = e || ""
            backend.refresh() // (a refused one shows what's saved again)
        })
    }
    onRenamingChanged: if (renaming && !backend.providers.some(p => p.id === renaming)) closeRename()
    Connections { // a provider removed while its token was being replaced: the editor goes too
        target: backend
        function onModelsChanged() { if (pane.replacing && !backend.providers.some(p => p.id === pane.replacing)) { pane.replacing = ""; pane.tokenDraft = "" } }
    }
    function pickKind(k) {
        // (a key belongs to its vendor, and a subscription's token goes to Anthropic only: a
        //  pasted one never follows a switch of kind)
        if (k !== kind) { pkey.text = ""; pkeyOpt.text = "" }
        kind = k
        if (!pname.text || kinds.some(x => x.name === pname.text)) pname.text = k === "openai-compatible" ? "" : kindOf(k).name
    }

    // ---- which providers show their models: none when the page opens, so a long list stays
    // short; kept here (not in the cards, rebuilt on every reload) so a test or refresh keeps
    // the provider open. A provider with a model's prices open shows them anyway. ----
    property var expanded: ({})
    function isOpen(id) { return !!expanded[id] || (!!priceModel && priceModel.provider_id === id) }
    function setOpen(id, open) {
        const e = Object.assign({}, expanded)
        if (open) e[id] = true
        else delete e[id]
        expanded = e
        if (!open && priceModel && priceModel.provider_id === id) priceFor = ""
    }
    onActiveChanged: {
        if (active) { expanded = ({}); showOlder = ({}); failed = ({}); return }
        // (a typed key or token doesn't outlive the page; one being sent finishes first)
        if (!rowBusy && replacing) closeReplace()
        if (!busy) { pkey.text = ""; pkeyOpt.text = "" }
    }

    // ---- a provider's models: what they all share is said once, in its header; a row shows
    // only what differs (a default, the advisor, a larger context, a capability the rest lack) ----
    function modelCtx(m) { return m.caps.context_user || m.caps.context || 0 }
    function shared(models) {
        const all = (k) => models.length > 0 && models.every(m => m.caps[k] === true)
        const ctxs = models.map(modelCtx)
        return { tools: all("tools"), vision: all("vision"), reasoning: all("reasoning"),
                 ctx: ctxs.length > 0 && ctxs.every(n => n > 0) ? Math.min(...ctxs) : 0 }
    }
    function sharedText(s) {
        const parts = []
        if (s.tools) parts.push(qsTr("tools"))
        if (s.vision) parts.push(qsTr("vision"))
        if (s.reasoning) parts.push(qsTr("reasoning"))
        if (s.ctx) parts.push(backend.contextText(s.ctx))
        return parts.length ? qsTr("%1 on all").arg(parts.join(", ")) : ""
    }
    // a test that failed, in a few words ("" when none): this session's, unless a test passed
    // since, or the server's note on a model its background test couldn't reach
    // (switchboard-core: internal/core/modeltest.go)
    property var failed: ({}) // id → { why, at }
    function failure(m) {
        const f = failed[m.id]
        if (f && !(m.tested > f.at)) return f.why
        const note = String(m.caps.note || "")
        if (m.tested || !note.startsWith("not tested yet:")) return ""
        return note.replace(/^not tested yet:\s*/, "").replace(/^model call failed:\s*/, "")
    }
    function testModel(m) {
        pane.testing = m.id
        backend.request("POST", "/models/test", { id: m.id }, (e) => {
            pane.testing = ""
            const f = Object.assign({}, pane.failed)
            if (e) f[m.id] = { why: plainErr(e).replace(/^model call failed:\s*/, ""), at: Date.now() }
            else delete f[m.id]
            pane.failed = f
            backend.refresh()
        })
    }
    function agoText(ms) {
        if (!(ms > 1e9)) return qsTr("tested") // (no time known)
        const s = Math.max(0, (pane.now - ms) / 1000)
        return s < 3600 ? qsTr("tested now") : s < 86400 ? qsTr("tested %1 h").arg(Math.floor(s / 3600)) : qsTr("tested %1 d").arg(Math.floor(s / 86400))
    }
    // older models fold (ModelNames::olderIds), but never the advisor's, the default or a failing one
    function olderIds(models) {
        const keep = [advisor, defaultModel].concat(models.filter(m => failure(m)).map(m => m.id))
        return backend.olderModels(models, keep).reduce((o, id) => { o[id] = true; return o }, {})
    }
    readonly property string defaultModel: backend.project && backend.project.default_model || ""
    property var showOlder: ({}) // the providers whose older models are unfolded
    // Add provider (in the title row): the page scrolls to the form at its end (Settings does)
    signal addRequested()
    onAddRequested: if (!pane.guided) pname.forceActiveFocus()

    property var memSearch: ({})
    property bool memBusy: false
    function loadMemSearch() { backend.request("GET", "/memory-search", null, (e, r) => pane.memSearch = e ? {} : r) }
    // the server's default advisor model ("": none); loaded with the page
    property string advisor: ""
    property bool advisorBusy: false
    function loadAdvisor() { if (!backend.stagesSupported) backend.request("GET", "/settings/advisor", null, (e, r) => { if (!e && r) pane.advisor = r.model || "" }) }
    Connections { target: backend; function onAdvisorChanged(model) { pane.advisor = model } }
    Timer { // follow the background embedding while it runs
        interval: 3000
        repeat: true
        running: pane.active && !!pane.memSearch.embedding_model && (pane.memSearch.embedded || 0) < (pane.memSearch.chunks || 0)
        onTriggered: pane.loadMemSearch()
    }

    // ===== the providers =====
    SettingsSection {
        title: qsTr("Providers")
        hint: qsTr("Keys stay on the server: agents reach models only through Switchboard, which adds the key.")
        actions: PrimaryButton {
            objectName: "addProviderJump"
            text: qsTr("Add provider")
            icon: "plus"
            quiet: true
            implicitHeight: 28
            onClicked: pane.addRequested()
        }

        EmptyState {
            visible: backend.providers.length === 0
            Layout.topMargin: 8
            Layout.bottomMargin: 8
            icon: "bot"
            title: qsTr("No providers yet")
            text: qsTr("Add your own model server or a vendor's API below, and its models show up here.")
        }

        Repeater {
            model: backend.providers
            delegate: SettingsCard {
                id: card
                required property var modelData
                readonly property var info: pane.kindOf(modelData.kind)
                readonly property var models: (backend.models, backend.providers, backend.accountModels(card.modelData.id))
                readonly property var gpt: modelData.chatgpt_plan || null
                padding: 0
                spacing: 0

                SettingsListRow { // the provider
                    id: provRow
                    readonly property bool editing: pane.renaming === card.modelData.id
                    readonly property bool saving: pane.rowBusy === card.modelData.id
                    onEditingChanged: if (editing) renameField.forceActiveFocus()
                    title: card.modelData.name
                    readonly property string count: card.models.length === 0 ? qsTr("No models") : card.models.length === 1 ? qsTr("1 model") : qsTr("%1 models").arg(card.models.length)
                    subtitle: (card.modelData.kind === "openai-compatible" ? card.modelData.base_url
                              : card.modelData.kind === "claude-subscription" ? qsTr("Claude subscription") + " · " + count
                                 // (its date here only when it's near: otherwise in the token chip's tip)
                                 + (!pane.tokenEnd(card.modelData) ? ""
                                 : pane.tokenState(card.modelData) === "expired" ? " · " + qsTr("token expired on %1: run claude setup-token, then Replace token").arg(pane.dateOf(pane.tokenEnd(card.modelData)))
                                 : pane.tokenState(card.modelData) === "soon" ? " · " + qsTr("token valid until %1: run claude setup-token, then Replace token").arg(pane.dateOf(pane.tokenEnd(card.modelData))) : "")
                              : card.gpt ? [card.gpt.account, count].filter(x => x).join(" · ")
                              : qsTr("API key"))
                              + (card.modelData.kind === "claude-subscription" || card.gpt ? "" : " · " + count)
                    leadingWidth: 56
                    leading: Item { // the chevron and the tile: either shows or hides the models
                        id: disclose
                        objectName: "providerDisclose"
                        width: 56; height: 34
                        readonly property bool open: pane.isOpen(card.modelData.id)
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: open ? qsTr("Hide models") : qsTr("Show models")
                        Keys.onSpacePressed: pane.setOpen(card.modelData.id, !open)
                        Keys.onReturnPressed: pane.setOpen(card.modelData.id, !open)
                        Rectangle { // (its focus ring)
                            anchors.fill: parent; anchors.margins: -2
                            radius: Ui.rowCorner
                            color: "transparent"; border.width: 2; border.color: Ui.accent
                            visible: disclose.activeFocus && Ui.showsFocus
                        }
                        Rectangle {
                            width: 20; height: 34
                            radius: Ui.rowCorner
                            color: discloseHover.hovered ? Ui.selection : "transparent"
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Icon {
                                anchors.centerIn: parent
                                name: "chevron-right"; size: 16
                                color: discloseHover.hovered ? Ui.strong : Ui.muted
                                rotation: disclose.open ? 90 : 0
                                Behavior on rotation { NumberAnimation { duration: Ui.normal; easing.type: Easing.OutCubic } }
                            }
                        }
                        IconTile { x: 22; icon: card.info.icon }
                        HoverHandler { id: discloseHover; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: pane.setOpen(card.modelData.id, !disclose.open) }
                        Tip.shown: discloseHover.hovered || disclose.activeFocus && Ui.showsFocus
                        Tip.text: Accessible.name
                    }
                    badges: [
                        Chip {
                            objectName: "providerKeyChip"
                            visible: !card.gpt
                            readonly property string tok: pane.tokenState(card.modelData)
                            icon: tok === "expired" || tok === "soon" ? "calendar-clock" : card.modelData.has_key ? "key-round" : ""
                            text: tok === "expired" ? qsTr("token expired")
                                : tok === "soon" ? qsTr("token ends soon") // (its date is in the line under the name)
                                : card.modelData.kind === "claude-subscription" ? (card.modelData.has_key ? qsTr("token set") : qsTr("no token"))
                                : card.modelData.has_key ? qsTr("key set") : qsTr("no key")
                            tint: tok === "expired" ? Ui.bad : tok === "soon" ? Ui.warn : card.modelData.has_key ? Ui.ok : Ui.muted
                            tip: tok === "expired" ? qsTr("Agents on it stopped working")
                                : tok === "soon" ? qsTr("Agents on it stop working when it runs out")
                                : pane.tokenEnd(card.modelData) ? qsTr("Token valid until %1").arg(pane.dateOf(pane.tokenEnd(card.modelData))) : ""
                        },
                        Chip {
                            objectName: "chatGptState"
                            visible: !!card.gpt
                            readonly property var state_: pane.chatGptState(card.modelData)
                            icon: state_.icon; text: state_.text; tint: state_.tint
                        }
                    ]
                    readonly property bool narrow: width < 640 // (the name needs the room)
                    metaWidth: narrow ? 0 : Math.min(250, sharedLine.implicitWidth)
                    meta: [
                        Item { Layout.fillWidth: true },
                        Text { // what every one of its models can do, said once
                            id: sharedLine
                            visible: !provRow.narrow
                            objectName: "providerShared"
                            Layout.maximumWidth: 250
                            textFormat: Text.PlainText
                            text: pane.sharedText(pane.shared(card.models))
                            color: Ui.muted
                            font.pixelSize: Ui.fontSmall
                            elide: Text.ElideRight
                        }
                    ]
                    actionsWidth: card.modelData.kind === "openrouter" ? 252 : card.modelData.kind === "claude-subscription" ? 126 : 94
                    actions: [
                        PrimaryButton { // OpenRouter: the models are picked from its catalog
                            visible: card.modelData.kind === "openrouter"
                            text: qsTr("Choose models")
                            icon: "list-checks"
                            quiet: true
                            implicitHeight: 28
                            onClicked: { pane.setOpen(card.modelData.id, true); orModels.show(card.modelData.id) }
                        },
                        IconButton { // a subscription's token: replaced in place
                            objectName: "replaceToken"
                            visible: card.modelData.kind === "claude-subscription"
                            icon: "key-round"
                            tip: qsTr("Replace token")
                            active: pane.replacing === card.modelData.id
                            onClicked: pane.startReplace(card.modelData)
                        },
                        IconButton { objectName: "renameProvider"; icon: "pencil"; tip: qsTr("Rename"); active: provRow.editing; onClicked: provRow.editing ? pane.closeRename() : pane.startRename(card.modelData) },
                        IconButton { icon: "refresh-cw"; tip: qsTr("Refresh models"); onClicked: backend.request("POST", "/providers/" + card.modelData.id + "/refresh", null, () => backend.refresh()) },
                        IconButton {
                            objectName: "removeProvider"
                            icon: card.gpt ? "unplug" : "trash-2"
                            tip: card.gpt ? qsTr("Disconnect") : qsTr("Remove")
                            hoverTint: Ui.bad
                            onClicked: backend.requestConfirmed("DELETE", "/providers/" + card.modelData.id, null, card.gpt ? qsTr("Disconnect your ChatGPT plan") : qsTr("Remove this provider"), (e, r) => {
                                pane.err = e && e !== "cancelled" ? pane.plainErr(e) : (r && r.warning) || ""
                                backend.refresh()
                            })
                        }
                    ]

                    // rename in place
                    ColumnLayout {
                        visible: provRow.editing
                        Layout.fillWidth: true
                        Layout.leftMargin: 70 // (under the name)
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Field {
                                id: renameField
                                objectName: "providerRenameField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("Name, e.g. Work")
                                readOnly: provRow.saving
                                onTextChanged: if (provRow.editing) pane.renameDraft = text
                                onAccepted: pane.rename(card.modelData, text)
                                Keys.onEscapePressed: pane.closeRename()
                                Binding on text { value: provRow.editing ? pane.renameDraft : "" }
                            }
                            PrimaryButton {
                                objectName: "providerRenameSave"
                                text: qsTr("Save")
                                busy: provRow.saving && provRow.editing
                                enabled: pane.nameProblem(renameField.text, card.modelData.id) === ""
                                onClicked: pane.rename(card.modelData, renameField.text)
                            }
                            PrimaryButton { text: qsTr("Cancel"); quiet: true; enabled: !provRow.saving; onClicked: pane.closeRename() }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: text !== "" && renameField.text !== ""
                            text: pane.nameProblem(renameField.text, card.modelData.id)
                            color: Ui.warn
                            font.pixelSize: Ui.fontSmall
                            wrapMode: Text.Wrap
                        }
                        Text {
                            objectName: "providerRenameError"
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            visible: provRow.editing && pane.rowErr !== ""
                            text: pane.rowErr
                            color: Ui.bad
                            font.pixelSize: Ui.fontBody
                            wrapMode: Text.Wrap
                        }
                    }

                    // a Claude subscription: a new token from claude setup-token
                    ColumnLayout {
                        visible: pane.replacing === card.modelData.id
                        Layout.fillWidth: true
                        Layout.leftMargin: 70 // (under the name)
                        spacing: 4
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Field {
                                id: tokenField
                                objectName: "replaceTokenField"
                                Layout.fillWidth: true
                                placeholderText: qsTr("New token from claude setup-token")
                                echoMode: TextInput.Password
                                readOnly: pane.rowBusy === card.modelData.id
                                onTextChanged: if (pane.replacing === card.modelData.id) pane.tokenDraft = text
                                onAccepted: pane.replaceToken(card.modelData, text)
                                Keys.onEscapePressed: pane.closeReplace()
                                Binding on text { value: pane.replacing === card.modelData.id ? pane.tokenDraft : "" }
                                function takeFocus() { if (visible && pane.focusToken) { pane.focusToken = false; forceActiveFocus() } }
                                onVisibleChanged: takeFocus()
                                Component.onCompleted: takeFocus()
                            }
                            PrimaryButton {
                                objectName: "replaceTokenSave"
                                text: qsTr("Replace")
                                busy: pane.rowBusy === card.modelData.id
                                enabled: pane.keyText("claude-subscription", tokenField.text) !== "" && !pane.keyProblem("claude-subscription", tokenField.text)
                                onClicked: pane.replaceToken(card.modelData, tokenField.text)
                            }
                            PrimaryButton { text: qsTr("Cancel"); quiet: true; enabled: !pane.rowBusy; onClicked: pane.closeReplace() }
                        }
                        Text {
                            objectName: "replaceTokenError"
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            readonly property string problem: pane.keyProblem("claude-subscription", tokenField.text) || pane.rowErr
                            visible: pane.replacing === card.modelData.id && problem !== ""
                            text: problem
                            color: Ui.bad
                            font.pixelSize: Ui.fontBody
                            wrapMode: Text.Wrap
                        }
                    }

                    ChatGptPlanConnect {
                        visible: !!card.gpt
                        Layout.fillWidth: true
                        Layout.leftMargin: 70 // (under the name)
                        provider: card.gpt ? card.modelData : null
                        saving: pane.planSaving
                        err: pane.chatGptErr
                        onSignIn: (other) => pane.chatGptSignIn(other)
                        onErrDismissed: pane.chatGptErr = ""
                        onConfirmAsked: planUse.open()
                        onAutomationsPicked: (on) => pane.planConsent({ automations: on })
                    }

                    // OpenRouter: the service tier its requests ask for
                    RowLayout {
                        id: tierRow
                        visible: card.modelData.kind === "openrouter"
                        readonly property var tier: pane.tiers.find(t => t.key === (card.modelData.service_tier || "")) || pane.tiers[0]
                        Layout.fillWidth: true
                        Layout.leftMargin: 70 // (under the name)
                        spacing: 12
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            RowLayout {
                                spacing: 6
                                Text { textFormat: Text.PlainText; text: qsTr("Service tier"); color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.Medium }
                                InfoTip { text: qsTr("Sent with every request to this account. Flex is cheaper, slower and may be refused when busy. Priority is faster and costs more. A tier your workspace doesn't allow fails.") }
                            }
                            Text {
                                Layout.fillWidth: true
                                textFormat: Text.PlainText
                                text: tierRow.tier.about
                                color: Ui.muted
                                font.pixelSize: Ui.fontSmall
                                wrapMode: Text.Wrap
                            }
                        }
                        Select {
                            objectName: "serviceTier"
                            Layout.preferredWidth: 220
                            enabled: pane.rowBusy !== card.modelData.id
                            model: pane.tiers.map(t => t.name)
                            currentIndex: Math.max(0, pane.tiers.findIndex(t => t.key === (card.modelData.service_tier || "")))
                            onActivated: (i) => pane.setTier(card.modelData, pane.tiers[i].key)
                        }
                    }
                }

                readonly property var base: pane.shared(card.models)
                readonly property var older: pane.olderIds(card.models)
                readonly property int olderCount: Object.keys(older).length
                readonly property bool olderShown: !!pane.showOlder[card.modelData.id]
                Repeater { // its models, while the provider is open (the older ones while unfolded)
                    model: pane.isOpen(card.modelData.id) ? card.models.filter(m => card.olderShown || !card.older[m.id] || pane.priceFor === m.id) : []
                    delegate: SettingsListRow {
                        id: mrow
                        required property var modelData
                        readonly property int ctx: pane.modelCtx(modelData)
                        readonly property string fail: pane.failure(modelData)
                        readonly property bool sub: Ui.isSubscription(card.modelData.kind) // (answers agents only: no test)
                        readonly property bool busy: pane.testing === modelData.id || modelData.testing === true
                        // what it lacks the test for: a test on it shows inline; a passed one goes to the menu
                        readonly property bool needsTest: !sub && (fail !== "" || !modelData.tested)
                        divider: true
                        compact: !fail // (why its test failed gets a line of its own)
                        titleWeight: Font.Medium
                        title: backend.modelParts(modelData.id).name
                        subtitle: fail ? qsTr("last test: %1").arg(fail) : title !== modelData.name ? modelData.name : ""
                        subtitleColor: fail ? Ui.bad : Ui.muted
                        mono: !fail
                        leadingWidth: 56
                        leading: Item {
                            width: 56; height: 16
                            Rectangle { // how its test stands: passed, failed, not run (under the provider's tile)
                                objectName: "modelLight"
                                anchors.verticalCenter: parent.verticalCenter
                                x: 22 + 17 - width / 2
                                width: 7; height: 7; radius: height / 2
                                color: mrow.fail ? Ui.bad : mrow.sub ? Qt.rgba(Ui.muted.r, Ui.muted.g, Ui.muted.b, 0.6) : mrow.modelData.tested ? Ui.ok : Ui.warn
                            }
                        }
                        badges: [
                            Chip { visible: mrow.modelData.id === pane.defaultModel; text: qsTr("default"); tint: Ui.warn; filled: true; tip: qsTr("This project's model") },
                            Chip { visible: !backend.stagesSupported && mrow.modelData.id === pane.advisor; text: qsTr("advisor"); tint: Ui.accentInk; tip: qsTr("The advisor chats consult") },
                            Chip { visible: !card.base.tools && mrow.modelData.caps.tools === true; text: qsTr("tools"); tint: Ui.muted },
                            Chip { visible: !card.base.vision && mrow.modelData.caps.vision === true; text: qsTr("vision"); tint: Ui.muted },
                            Chip { visible: !card.base.reasoning && mrow.modelData.caps.reasoning === true; text: qsTr("reasoning"); tint: Ui.muted },
                            Chip { // a larger context than the rest, or none known (set it with the prices)
                                objectName: "modelContext"
                                visible: mrow.ctx === 0 || mrow.ctx > card.base.ctx
                                text: mrow.ctx ? qsTr("%1 context").arg(backend.contextText(mrow.ctx)) : qsTr("context ?")
                                tint: mrow.ctx ? Ui.link : Ui.warn
                                clickable: true
                                tabStop: true
                                tip: qsTr("Context size")
                                onClicked: pane.editPrices(mrow.modelData)
                            }
                        ]
                        metaWidth: 96
                        meta: [
                            Item { Layout.fillWidth: true },
                            Text {
                                objectName: mrow.modelData.untested === true && !mrow.fail ? "untestedChip" : "modelTested"
                                visible: !mrow.sub && !mrow.fail
                                readonly property string tip: mrow.busy ? qsTr("Testing what this model can do…")
                                     : qsTr("Not tested: no images yet")
                                textFormat: Text.PlainText
                                text: mrow.busy ? qsTr("testing") : mrow.modelData.tested ? pane.agoText(mrow.modelData.tested) : qsTr("untested")
                                color: mrow.busy || !mrow.modelData.tested ? Ui.warn : Ui.muted
                                font.pixelSize: Ui.fontSmall
                                HoverHandler { id: testedHover }
                                Tip.shown: testedHover.hovered && !mrow.modelData.tested
                                Tip.text: tip
                            }
                        ]
                        actionsWidth: 124
                        actions: [
                            PrimaryButton {
                                objectName: "testModel"
                                visible: mrow.needsTest
                                text: mrow.fail ? qsTr("Re-test") : qsTr("Test")
                                quiet: true
                                implicitHeight: 26
                                busy: mrow.busy
                                onClicked: pane.testModel(mrow.modelData)
                            },
                            RowMenu {
                                objectName: "modelMenu"
                                items: (mrow.needsTest || mrow.sub ? [] : [{ key: "test", icon: "refresh-cw", label: qsTr("Re-test") }])
                                       .concat([{ key: "prices", icon: "tag", label: pane.labelsSupported ? qsTr("Name, prices and context") : qsTr("Prices and context") }])
                                onPicked: (k) => k === "test" ? pane.testModel(mrow.modelData) : pane.editPrices(mrow.modelData)
                            }
                        ]

                        Loader { // its prices and context size, open in place (made only when opened)
                            active: pane.priceFor === mrow.modelData.id
                            visible: active // (a closed one would still pad the row)
                            Layout.fillWidth: true
                            sourceComponent: Component {
                        Rectangle {
                            implicitHeight: priceGrid.implicitHeight + 24
                            radius: Ui.rowCorner
                            color: Qt.rgba(Ui.bg.r, Ui.bg.g, Ui.bg.b, 0.35)
                            border.color: Ui.line
                            GridLayout {
                                id: priceGrid
                                x: 12; y: 12
                                width: parent.width - 24
                                columns: 5
                                columnSpacing: 10
                                rowSpacing: 4
                                FieldLabel { visible: pane.labelsSupported; text: qsTr("Display name"); topPadding: 0; Layout.columnSpan: 5 }
                                Field {
                                    objectName: "modelDisplayName"
                                    visible: pane.labelsSupported
                                    Layout.columnSpan: 4
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    Layout.bottomMargin: 6
                                    placeholderText: qsTr("As the provider names it")
                                    maximumLength: 60
                                    text: pane.prices.label || ""
                                    onTextEdited: pane.prices.label = text
                                }
                                Item { visible: pane.labelsSupported; implicitWidth: 1 }
                                FieldLabel { text: qsTr("Context (tokens)"); topPadding: 0; Layout.minimumWidth: 0; elide: Text.ElideRight }
                                FieldLabel { text: qsTr("Input $/M"); topPadding: 0; Layout.minimumWidth: 0; elide: Text.ElideRight }
                                FieldLabel { text: qsTr("Cached $/M"); topPadding: 0; Layout.minimumWidth: 0; elide: Text.ElideRight }
                                FieldLabel { text: qsTr("Output $/M"); topPadding: 0; Layout.minimumWidth: 0; elide: Text.ElideRight }
                                Item { implicitWidth: 1 }
                                Field {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    placeholderText: pane.priceModel && pane.priceModel.caps.context ? String(pane.priceModel.caps.context) : qsTr("as reported")
                                    text: pane.prices.ctx || ""
                                    onTextEdited: pane.prices.ctx = text
                                    validator: RegularExpressionValidator { regularExpression: /^\d{0,8}$/ }
                                }
                                Repeater {
                                    model: ["in", "cached", "out"]
                                    Field {
                                        required property string modelData
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        placeholderText: "0.00"
                                        text: pane.prices[modelData] || ""
                                        onTextEdited: pane.prices[modelData] = text
                                        validator: RegularExpressionValidator { regularExpression: /^\d{0,5}([.,]\d{0,4})?$/ }
                                    }
                                }
                                RowLayout {
                                    spacing: 4
                                    PrimaryButton {
                                        objectName: "priceSave"
                                        text: qsTr("Save")
                                        onClicked: {
                                            const n = (v) => Number(String(v || "0").replace(",", ".")) || 0
                                            const body = { price_in: n(pane.prices.in), price_out: n(pane.prices.out), price_cached: n(pane.prices.cached),
                                                           context: Math.round(n(pane.prices.ctx)) }
                                            const label = String(pane.prices.label || "").trim() // ("" clears it)
                                            if (pane.labelsSupported && label !== (pane.priceModel.caps.label_user || ""))
                                                body.label = label
                                            backend.request("PATCH", "/models/" + pane.priceFor, body,
                                                            (e) => { pane.err = e || ""; if (!e) { pane.priceFor = ""; backend.refresh() } })
                                        }
                                    }
                                    IconButton { icon: "x"; tip: qsTr("Cancel"); onClicked: pane.priceFor = "" }
                                }
                            }
                        }
                            }
                        }
                    }
                }
                SettingsListRow { // its older models, folded
                    objectName: "olderModels"
                    visible: card.olderCount > 0 && pane.isOpen(card.modelData.id)
                    divider: true
                    compact: true
                    titleWeight: Font.Normal
                    title: card.olderShown ? qsTr("Hide older models") : card.olderCount === 1 ? qsTr("1 older model") : qsTr("%1 older models").arg(card.olderCount)
                    leadingWidth: 56
                    leading: Item {
                        width: 56; height: 16
                        Icon { x: 22 + 17 - 8; anchors.verticalCenter: parent.verticalCenter; name: "chevron-right"; size: 16; color: Ui.muted; rotation: card.olderShown ? 90 : 0 }
                    }
                    clickable: true
                    onClicked: {
                        const o = Object.assign({}, pane.showOlder)
                        if (card.olderShown) delete o[card.modelData.id]
                        else o[card.modelData.id] = true
                        pane.showOlder = o
                    }
                }
                Text { // a provider with no models yet
                    visible: card.models.length === 0 && pane.isOpen(card.modelData.id)
                    Layout.fillWidth: true
                    Layout.leftMargin: 86
                    Layout.bottomMargin: 14
                    textFormat: Text.PlainText
                    text: card.modelData.kind === "openrouter" ? qsTr("No models chosen yet.") : card.gpt ? qsTr("No models yet: refresh to ask OpenAI again.") : qsTr("No models found yet: refresh once the server is up.")
                    color: Ui.muted
                    font.pixelSize: Ui.fontBody
                }
            }
        }
    }

    // ===== the advisor (a server with stage agents has no default one) =====
    SettingsSection {
        visible: !backend.stagesSupported
        title: qsTr("Advisor")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Second opinions")
                description: qsTr("Reviews agents' plans and finished work.")
                hint: qsTr("Agents and plain chats ask it about their plan or when stuck, and it reviews finished work. The coordinator never does. Pick a stronger model than the ones doing the work.")
                hintDoc: "concepts/advisor.md"
                controlWidth: 300
                ModelSelect {
                    id: advisorModel
                    objectName: "advisorDefault"
                    Layout.preferredWidth: 220
                    models: backend.advisorModels
                    choices: [{ id: "", name: qsTr("None") }]
                    property var pick: null // (picked, not saved yet; "" is None)
                    value: pick ?? pane.advisor
                    onPicked: (id) => pick = id
                    Connections { target: pane; function onAdvisorChanged() { advisorModel.pick = null } }
                }
                PrimaryButton {
                    text: qsTr("Use")
                    quiet: true
                    busy: pane.advisorBusy
                    enabled: advisorModel.value !== pane.advisor
                    onClicked: {
                        pane.advisorBusy = true
                        backend.request("PUT", "/settings/advisor", { model: advisorModel.value }, (e, r) => {
                            pane.advisorBusy = false
                            pane.err = e || ""
                            if (!e) {
                                pane.advisor = r.model || ""
                                advisorModel.pick = null
                                backend.toast(pane.advisor ? qsTr("Chats now consult %1").arg(backend.modelText(pane.advisor))
                                                           : qsTr("No default advisor"))
                            }
                        })
                    }
                }
            }
        }
    }

    // ===== memory search =====
    SettingsSection {
        title: qsTr("Memory search")
        SettingsCard {
            padding: 0
            spacing: 0
            SettingRow {
                title: qsTr("Search by meaning")
                description: qsTr("Also finds memory by meaning, not only keywords.")
                hint: qsTr("Keyword search always works. An embedding model also finds passages by meaning. Any provider that serves embeddings will do.")
                hintDoc: "concepts/memory.md"
                controlWidth: 300
                ModelSelect {
                    id: embModel
                    objectName: "embeddingModel"
                    Layout.preferredWidth: 220
                    models: backend.ownCallModels // (not a subscription's: they answer agents only)
                    choices: [{ id: "", name: qsTr("Keywords only") }]
                    readonly property string saved: pane.memSearch.embedding_model || ""
                    property var pick: null
                    onSavedChanged: pick = null
                    value: pick ?? saved
                    onPicked: (id) => pick = id
                }
                PrimaryButton {
                    text: qsTr("Use")
                    quiet: true
                    busy: pane.memBusy
                    enabled: embModel.value !== embModel.saved
                    onClicked: {
                        pane.memBusy = true
                        backend.request("PUT", "/memory-search", { embedding_model: embModel.value }, (e) => {
                            pane.memBusy = false
                            pane.err = e || ""
                            pane.loadMemSearch()
                        })
                    }
                }
                below: [
                    RowLayout { // how far the embedding has got
                        visible: !!pane.memSearch.embedding_model
                        Layout.fillWidth: true
                        spacing: 10
                        readonly property real done: (pane.memSearch.chunks || 0) > 0 ? (pane.memSearch.embedded || 0) / pane.memSearch.chunks : 1
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.maximumWidth: 220
                            implicitHeight: 4; radius: height / 2
                            color: Ui.line
                            Rectangle {
                                width: parent.width * parent.parent.done; height: parent.height; radius: height / 2
                                color: parent.parent.done >= 1 ? Ui.ok : Ui.accent
                                Behavior on width { NumberAnimation { duration: Ui.slow; easing.type: Easing.OutCubic } }
                            }
                        }
                        Text {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: qsTr("%1 of %2 memory passages embedded").arg(pane.memSearch.embedded || 0).arg(pane.memSearch.chunks || 0)
                            color: Ui.muted; font.pixelSize: Ui.fontSmall
                        }
                    }
                ]
            }
        }
    }

    // ===== adding a provider =====
    SettingsSection {
        title: qsTr("Add a provider")
        SettingsCard {
            spacing: 14
            Segmented { // what kind
                Layout.fillWidth: true
                options: pane.kinds.filter(k => !k.under).map(k => ({ key: k.id, label: k.name }))
                current: pane.kindInfo.under || pane.kind
                onPicked: (k) => pane.pickKind(k)
            }
            RowLayout { // Anthropic: an API key, or a Claude subscription
                visible: pane.kind === "anthropic" || pane.kindInfo.under === "anthropic"
                Layout.fillWidth: true
                spacing: 10
                Text { textFormat: Text.PlainText; text: qsTr("Connect with"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                Segmented {
                    objectName: "anthropicHow"
                    Layout.preferredWidth: 320
                    small: true
                    options: [{ key: "anthropic", label: qsTr("API key") }, { key: "claude-subscription", label: qsTr("Claude subscription") }]
                    current: pane.kind
                    onPicked: (k) => pane.pickKind(k)
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout { // OpenAI: an API key, or a ChatGPT plan
                visible: backend.chatGptPlanSupported && (pane.kind === "openai" || pane.kindInfo.under === "openai")
                Layout.fillWidth: true
                spacing: 10
                Text { textFormat: Text.PlainText; text: qsTr("Connect with"); color: Ui.muted; font.pixelSize: Ui.fontBody }
                Segmented {
                    objectName: "openaiHow"
                    Layout.preferredWidth: 320
                    small: true
                    options: [{ key: "openai", label: qsTr("API key") }, { key: "chatgpt-plan", label: qsTr("ChatGPT plan") }]
                    current: pane.kind
                    onPicked: (k) => pane.pickKind(k)
                }
                Item { Layout.fillWidth: true }
            }
            RowLayout {
                visible: !pane.guided
                Layout.fillWidth: true
                spacing: 8
                Icon { name: pane.kindInfo.icon; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text { textFormat: Text.PlainText; Layout.fillWidth: true; text: pane.kindInfo.hint; color: Ui.muted; font.pixelSize: Ui.fontBody; wrapMode: Text.Wrap }
                PrimaryButton {
                    visible: pane.kindInfo.url !== ""
                    quiet: true
                    flat: true
                    implicitHeight: 28
                    text: qsTr("Get a key")
                    trailingIcon: "external-link"
                    onClicked: backend.openLink(pane.kindInfo.url)
                }
            }
            GridLayout {
                visible: !pane.guided
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 10
                rowSpacing: 10
                Field { id: pname; objectName: "newProviderName"; Layout.preferredWidth: 180; placeholderText: qsTr("Name") }
                Field { id: purl; objectName: "newProviderUrl"; visible: pane.kind === "openai-compatible"; Layout.fillWidth: true; placeholderText: qsTr("Address, e.g. http://host:port/v1") }
                Field {
                    id: pkey
                    objectName: "newProviderKey"
                    visible: pane.kind !== "openai-compatible"
                    Layout.fillWidth: true
                    placeholderText: pane.kind === "claude-subscription" ? qsTr("Token from claude setup-token") : qsTr("API key")
                    echoMode: TextInput.Password
                }
                Field {
                    id: pkeyOpt
                    objectName: "newProviderKeyOptional"
                    visible: pane.kind === "openai-compatible"
                    Layout.columnSpan: 2
                    Layout.fillWidth: true
                    placeholderText: qsTr("API key (optional)")
                    echoMode: TextInput.Password
                }
            }
            Text {
                id: newKeyProblem
                objectName: "newProviderKeyProblem"
                readonly property string problem: pane.keyProblem(pane.kind, pane.kind === "openai-compatible" ? pkeyOpt.text : pkey.text)
                visible: !pane.guided && problem !== ""
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: problem
                color: Ui.bad
                font.pixelSize: Ui.fontBody
                wrapMode: Text.Wrap
            }
            RowLayout {
                visible: !pane.guided
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                PrimaryButton {
                    objectName: "addProvider"
                    text: qsTr("Add provider")
                    icon: "plus"
                    busy: pane.busy
                    enabled: pname.text.trim() !== "" && !newKeyProblem.problem
                             && (pane.kind === "openai-compatible" ? /^https?:\/\//.test(purl.text.trim()) : pane.keyText(pane.kind, pkey.text) !== "")
                    onClicked: {
                        pane.busy = true
                        const k = pane.kind, compat = k === "openai-compatible"
                        backend.requestConfirmed("POST", "/providers", { name: pname.text.trim(), kind: k, base_url: compat ? purl.text.trim() : "",
                                                                api_key: pane.keyText(k, compat ? pkeyOpt.text : pkey.text) }, qsTr("Add a model provider"), (e, r) => {
                            pane.busy = false
                            if (!pane.active) { pkey.text = ""; pkeyOpt.text = "" } // (the page closed meanwhile: the key goes)
                            if (e === "cancelled") return // (given up: the form stays, as it was)
                            // (a server from before the kind refuses it as unknown: say what to do)
                            if (e && k === "claude-subscription" && /unknown provider kind/i.test(e))
                                e = qsTr("This server doesn't offer Claude subscriptions yet: update it, then add it again.")
                            pane.err = e ? pane.plainErr(e) : (r && r.warning) || ""
                            if (!e) {
                                pname.text = ""; purl.text = ""; pkey.text = ""; pkeyOpt.text = ""
                                if (r && r.provider && r.provider.id) pane.setOpen(r.provider.id, true) // (shows what it found)
                                backend.refresh()
                            }
                        })
                    }
                }
            }
            ChatGptPlanConnect {
                objectName: "chatGptConnect"
                visible: pane.kind === "chatgpt-plan" && !pane.chatGpt
                Layout.fillWidth: true
                tried: pane.chatGptTried
                err: pane.chatGptErr
                onSignIn: (other) => pane.chatGptSignIn(other)
                onErrDismissed: pane.chatGptErr = ""
            }
            RowLayout {
                visible: pane.kind === "chatgpt-plan" && !!pane.chatGpt
                spacing: 8
                Icon { name: "info"; size: 14; color: Ui.muted; Layout.alignment: Qt.AlignTop; Layout.topMargin: 1 }
                Text {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Your ChatGPT plan is in the list of providers above. A server has one ChatGPT account at a time.")
                    color: Ui.muted; font.pixelSize: Ui.fontBody
                }
            }
            OpenRouterConnect {
                objectName: "openRouterConnect"
                visible: pane.kind === "openrouter"
                Layout.fillWidth: true
                onChooseModels: (id) => { pane.setOpen(id, true); orModels.show(id) }
            }
        }
    }

    ErrorBanner { text: pane.err; onDismissed: pane.err = "" }
    OpenRouterModels { id: orModels; objectName: "orModels" }
    ChatGptPlanConsent {
        id: planUse
        objectName: "chatGptConsent"
        saving: pane.planSaving
        onAccepted: (automations) => pane.planConsent({ use: true, automations: automations }, () => planUse.close())
    }
}
