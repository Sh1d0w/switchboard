import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Choosing which of OpenRouter's hundreds of models to use: search, filters, sorting, and
// a tick per model. Only models that call tools can drive agents; the others are listed
// greyed out with the reason. Saved as the provider's models (PUT /providers/{id}/models).
ModalFrame {
    id: om
    title: qsTr("Choose OpenRouter models")
    help: qsTr("The ones you tick appear in model pickers, and chats can give them to the agents they start. Prices are OpenRouter's, per million tokens.")
    holdHeight: true
    holdOpen: changed || saving
    initialFocus: search
    fillHeight: top.implicitHeight + 32 + (list.count > 0 ? list.contentHeight + 16 : 200) + (err !== "" ? 40 : 0)

    property string providerId: ""
    property var catalog: []
    property var picked: ({})        // id -> true
    // what the filters see of the ticks, taken when a filter changes, so ticking a row
    // doesn't rebuild the list (and its tick can animate)
    property var pickedAtFilter: ({})
    function refilter() { pickedAtFilter = Object.assign({}, picked) }
    onQueryChanged: refilter()
    onAgentReadyChanged: refilter()
    onPickedOnlyChanged: refilter()
    property var initial: ({})
    property bool loading: false
    property bool saving: false
    property string err: ""
    property string query: ""
    property bool agentReady: true   // only models that can drive an agent
    property bool needVision: false
    property bool needReasoning: false
    property bool freeOnly: false
    property bool pickedOnly: false
    property string sort: "name"     // name | price | context | newest
    readonly property int pickedCount: Object.keys(picked).length
    readonly property bool changed: JSON.stringify(Object.keys(picked).sort()) !== JSON.stringify(Object.keys(initial).sort())

    function show(id) {
        providerId = id
        catalog = []; picked = ({}); initial = ({}); err = ""; query = ""; search.text = ""
        pickedOnly = false
        open()
        load(false)
        search.forceActiveFocus()
    }
    function load(fresh) {
        loading = true
        backend.request("GET", "/providers/" + providerId + "/catalog" + (fresh ? "?fresh=1" : ""), null, (e, r) => {
            loading = false
            if (e) { err = e; return }
            catalog = r || []
            const p = {}
            catalog.forEach(m => { if (m.enabled) p[m.id] = true })
            picked = p
            initial = Object.assign({}, p)
            refilter()
        })
    }
    function save() {
        saving = true
        err = ""
        backend.request("PUT", "/providers/" + providerId + "/models", { enabled: Object.keys(picked) }, (e) => {
            om.saving = false
            if (e) { om.err = e; return }
            backend.refresh()
            om.close()
        })
    }
    function toggle(m) {
        if (!m.usable && !picked[m.id]) return
        const p = Object.assign({}, picked)
        if (p[m.id]) delete p[m.id]; else p[m.id] = true
        picked = p
    }
    function price(v) {
        if (v === 0) return "0"
        return v >= 10 ? v.toFixed(0) : v >= 1 ? String(+v.toFixed(2)) : String(+v.toFixed(3))
    }
    function ctx(n) { return n >= 1e6 ? (n / 1e6).toLocaleString(Qt.locale(), 'f', n % 1e6 ? 1 : 0) + "M" : n ? Math.round(n / 1000) + "k" : "?" }
    // the list as shown: search over name, id and description; then filters and order
    readonly property var shown: {
        const words = query.toLowerCase().split(/\s+/).filter(w => w)
        let out = catalog.filter(m => {
            if (pickedOnly && !pickedAtFilter[m.id]) return false
            if (agentReady && !m.usable && !pickedAtFilter[m.id]) return false
            if (needVision && !m.vision) return false
            if (needReasoning && !m.reasoning) return false
            if (freeOnly && (m.price_in > 0 || m.price_out > 0 || m.variable_price)) return false
            const hay = (m.name + " " + m.id + " " + (m.description || "")).toLowerCase()
            return words.every(w => hay.indexOf(w) >= 0)
        })
        const by = {
            name: (a, b) => a.name.localeCompare(b.name),
            // a router's price varies: after the priced ones
            price: (a, b) => (!!a.variable_price - !!b.variable_price) || (a.price_in + a.price_out) - (b.price_in + b.price_out) || a.name.localeCompare(b.name),
            context: (a, b) => b.context - a.context || a.name.localeCompare(b.name),
            newest: (a, b) => (b.created || 0) - (a.created || 0)
        }[sort]
        return out.slice().sort(by)
    }

    Timer { id: searchDelay; interval: 120; onTriggered: om.query = search.text }
    fill: ColumnLayout {
        anchors.fill: parent
        spacing: 0
        ColumnLayout {
            id: top
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 20
            Layout.bottomMargin: 12
            spacing: 12
            // search
            Field {
                id: search
                Layout.fillWidth: true
                leftPadding: 34
                placeholderText: qsTr("Search %n models: name, vendor, id…", "", om.catalog.length)
                onTextChanged: searchDelay.restart()
                Icon { x: 11; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 15; color: Ui.muted }
                Spinner { anchors.right: parent.right; anchors.rightMargin: 11; anchors.verticalCenter: parent.verticalCenter; running: om.loading; size: 14 }
                Keys.onEscapePressed: (ev) => { if (text !== "") { text = ""; ev.accepted = true } else ev.accepted = false }
            }

            // filters and order
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: [
                        { key: "agentReady", text: qsTr("Agent-ready"), icon: "wrench", tip: qsTr("Only models that call tools: agents work through tools") },
                        { key: "needVision", text: qsTr("Vision"), icon: "eye", tip: qsTr("Models that see images") },
                        { key: "needReasoning", text: qsTr("Reasoning"), icon: "brain", tip: qsTr("Models that think before answering") },
                        { key: "freeOnly", text: qsTr("Free"), icon: "circle-dollar-sign", tip: qsTr("No charge per token (often rate limited)") },
                        { key: "pickedOnly", text: qsTr("Chosen"), icon: "check", tip: qsTr("Only the models you ticked") }
                    ]
                    delegate: Chip {
                        required property var modelData
                        readonly property bool on: om[modelData.key]
                        text: modelData.text
                        icon: modelData.icon
                        tint: on ? Ui.accent : Ui.muted
                        filled: on
                        clickable: true
                        tip: modelData.tip
                        implicitHeight: 26
                        onClicked: om[modelData.key] = !om[modelData.key]
                    }
                }
                Item { width: 10; height: 26 }
                Row {
                    spacing: 4
                    height: 26
                    Icon { anchors.verticalCenter: parent.verticalCenter; name: "arrow-up-down"; size: 13; color: Ui.muted }
                    Repeater {
                        model: [["name", qsTr("Name")], ["price", qsTr("Price")], ["context", qsTr("Context")], ["newest", qsTr("Newest")]]
                        delegate: Chip {
                            required property var modelData
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData[1]
                            clickable: true
                            filled: om.sort === modelData[0]
                            tint: filled ? Ui.accent : Ui.muted
                            onClicked: om.sort = modelData[0]
                        }
                    }
                }
            }
        }
        Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }

        // the catalog
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true // (else its rows scroll over the filters)
            ListView {
                id: list
                anchors.fill: parent
                topMargin: 8
                bottomMargin: 8
                model: om.shown
                spacing: 2
                boundsBehavior: Flickable.StopAtBounds
                reuseItems: true
                ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }
                add: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Ui.normal } }
                // (displaced rows also finish an add that was cut short, or they would stay faded)
                displaced: Transition {
                    NumberAnimation { properties: "y"; duration: Ui.normal; easing.type: Easing.OutCubic }
                    NumberAnimation { property: "opacity"; to: 1; duration: Ui.normal }
                }
                delegate: Rectangle {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool on: !!om.picked[modelData.id]
                    readonly property bool usable: modelData.usable
                    width: ListView.view.width
                    height: col.implicitHeight + 16
                    color: on ? Ui.accentSoft : rh.hovered && usable ? Ui.lit : "transparent"
                    Behavior on color { ColorAnimation { duration: Ui.fast } }
                    opacity: usable || on ? 1 : 0.55
                    HoverHandler { id: rh; cursorShape: row.usable || row.on ? Qt.PointingHandCursor : Qt.ArrowCursor }
                    TapHandler { id: tp; onTapped: om.toggle(row.modelData) }
                    KeyPress { onPressed: om.toggle(row.modelData) }
                    Accessible.role: Accessible.CheckBox
                    Accessible.checkable: true
                    Accessible.checked: on
                    Accessible.ignored: true // (its KeyPress is the check box, named by what the row shows)
                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 20
                        anchors.rightMargin: 20
                        spacing: 12
                        Rectangle { // the tick
                            Layout.alignment: Qt.AlignVCenter
                            width: 18; height: 18; radius: 5
                            color: row.on ? Ui.accent : "transparent"
                            border.color: row.on ? Ui.accent : row.usable ? Ui.lineBase : Ui.line
                            border.width: 1.5
                            scale: tp.pressed ? 0.88 : 1
                            Behavior on color { ColorAnimation { duration: Ui.fast } }
                            Behavior on scale { NumberAnimation { duration: Ui.fast; easing.type: Easing.OutBack } }
                            CheckMark { anchors.centerIn: parent; tint: Ui.accentText; shown: row.on }
                            Icon { anchors.centerIn: parent; visible: !row.usable && !row.on; name: "ban"; size: 11; color: Ui.muted }
                        }
                        ColumnLayout {
                            id: col
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 3
                            Item { // the name, as long as it fits beside its capabilities
                                Layout.fillWidth: true
                                implicitHeight: Math.max(name.implicitHeight, 20)
                                Text {
                                    id: name
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(implicitWidth, parent.width - caps.width - (caps.width > 0 ? 8 : 0))
                                    textFormat: Text.PlainText
                                    text: row.modelData.name
                                    color: Ui.strong; font.pixelSize: Ui.fontBody; font.weight: Font.DemiBold
                                    elide: Text.ElideRight
                                }
                                Row {
                                    id: caps
                                    x: name.width + 8
                                    anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6
                                    Chip { visible: row.modelData.vision; icon: "eye"; text: qsTr("vision"); tint: Ui.link }
                                    Chip { visible: row.modelData.reasoning; icon: "brain"; text: qsTr("reasoning"); tint: Ui.agent }
                                }
                            }
                            Text {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: row.modelData.id
                                color: Ui.secondary; font.pixelSize: Ui.fontSmall; font.family: Ui.mono
                                elide: Text.ElideMiddle
                            }
                            RowLayout { // why it can't drive an agent
                                visible: !row.usable
                                spacing: 5
                                Icon { name: "circle-alert"; size: 12; color: Ui.warn }
                                Text { textFormat: Text.PlainText; text: row.modelData.reason || ""; color: Ui.warn; font.pixelSize: Ui.fontSmall }
                            }
                        }
                        Column { // context and price, right-aligned
                            Layout.alignment: Qt.AlignVCenter
                            spacing: 2
                            Text {
                                anchors.right: parent.right
                                textFormat: Text.PlainText
                                text: row.modelData.variable_price ? qsTr("price varies")
                                    : (row.modelData.price_in + row.modelData.price_out === 0) ? qsTr("free")
                                    : "$" + om.price(row.modelData.price_in) + " / $" + om.price(row.modelData.price_out)
                                color: row.modelData.price_in + row.modelData.price_out === 0 && !row.modelData.variable_price ? Ui.ok : Ui.text
                                font.pixelSize: Ui.fontSmall + 1; font.family: Ui.mono
                            }
                            Text {
                                anchors.right: parent.right
                                textFormat: Text.PlainText
                                text: qsTr("%1 context").arg(om.ctx(row.modelData.context))
                                color: Ui.secondary; font.pixelSize: Ui.fontSmall
                            }
                        }
                    }
                }
            }
            // nothing to show
            Column {
                anchors.centerIn: parent
                spacing: 8
                visible: !om.loading && list.count === 0
                opacity: visible ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Ui.normal } }
                Icon { anchors.horizontalCenter: parent.horizontalCenter; name: om.err ? "circle-alert" : "search"; size: 22; color: Ui.muted }
                Text {
                    textFormat: Text.PlainText
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: om.err ? qsTr("Couldn't load OpenRouter's models") : qsTr("No model matches")
                    color: Ui.secondary; font.pixelSize: Ui.fontBody
                }
                PrimaryButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !om.err && (om.agentReady || om.needVision || om.needReasoning || om.freeOnly || om.pickedOnly)
                    quiet: true
                    icon: "list-filter"
                    text: qsTr("Clear filters")
                    onClicked: { om.agentReady = false; om.needVision = false; om.needReasoning = false; om.freeOnly = false; om.pickedOnly = false }
                }
            }
        }
        Text { textFormat: Text.PlainText; visible: om.err !== ""; text: om.err; color: Ui.bad; font.pixelSize: Ui.fontSmall; Layout.fillWidth: true; Layout.margins: 12; Layout.leftMargin: 20; wrapMode: Text.Wrap }
    }

    headerActions: IconButton { icon: "refresh-cw"; tip: qsTr("Reload the catalog from OpenRouter"); onClicked: om.load(true) }
    footerStart: Text {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        elide: Text.ElideRight
        text: om.loading ? qsTr("Loading the catalog…")
             : qsTr("%n chosen", "", om.pickedCount) + "  ·  " + qsTr("%1 of %2 shown").arg(om.shown.length).arg(om.catalog.length)
        color: Ui.secondary; font.pixelSize: Ui.fontBody
    }
    footer: [
        PrimaryButton { text: qsTr("Cancel"); quiet: true; onClicked: om.close() },
        PrimaryButton {
            text: qsTr("Save")
            busy: om.saving
            enabled: om.changed && !om.saving
            onClicked: om.save()
        }
    ]
}
