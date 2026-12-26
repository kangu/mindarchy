import QtQuick
import QtQuick.Controls
import Mindarchy 1.0

Row {
    id: strip
    objectName: "presenceStrip"
    property var participants: []
    readonly property int limit: 4
    readonly property int remaining: Math.max(0, participants.length - limit)
    spacing: 4

    function idFor(entry) {
        return typeof entry === "string" ? entry : ((entry && (entry.id || entry.accountId)) || "")
    }

    function nameFor(entry) {
        const id = idFor(entry)
        const name = (entry && entry.name) || id
        return !name || (name === id && /^acct_/.test(id)) ? "Collaborator" : name
    }

    function labelFor(entry) {
        const name = nameFor(entry).trim()
        const words = name.split(/\s+/).filter(Boolean)
        if (words.length > 1) return (words[0][0] + words[words.length - 1][0]).toUpperCase()
        return (words[0] || "?").charAt(0).toUpperCase()
    }

    function colorFor(entry) {
        const palette = ["#f4b8a4", "#a8dcc2", "#a9c8ec", "#e6c9f2", "#f6e2a4", "#b8e6de", "#f2c2d2", "#cdd6a4"]
        if (typeof entry !== "string" && entry && entry.color) return entry.color
        const stableId = idFor(entry) || nameFor(entry)
        let hash = 0
        for (let i = 0; i < stableId.length; ++i) hash = (hash * 31 + stableId.charCodeAt(i)) % 2147483647
        return palette[hash % palette.length]
    }

    Repeater {
        model: strip.participants.slice(0, strip.limit)
        delegate: Rectangle {
            width: 26; height: 26; radius: 13
            color: strip.colorFor(modelData)
            border.color: ShellTheme.colors["#172129"] || "#172129"
            // Avatar fills are pastel, so initials use dark ink for contrast.
            Text { anchors.centerIn: parent; text: strip.labelFor(modelData); color: "#13222b"; font.bold: true; font.pixelSize: 11 }
            Accessible.role: Accessible.StaticText
            Accessible.name: strip.nameFor(modelData) + " is here"
            ToolTip.visible: ma.containsMouse
            ToolTip.text: strip.nameFor(modelData) + " is here"
            MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true }
        }
    }
    Rectangle {
        visible: strip.remaining > 0
        width: Math.max(26, count.implicitWidth + 12)
        height: 26
        radius: 13
        color: ShellTheme.colors["#172129"] || "#172129"
        Text {
            id: count
            anchors.centerIn: parent
            text: "+" + strip.remaining
            color: ShellTheme.colors["#e0e9ee"] || "#e0e9ee"
            font.weight: Font.DemiBold
            font.pixelSize: 12
        }
        Accessible.role: Accessible.StaticText
        Accessible.name: strip.remaining + " more here"
        HoverHandler { id: moreHover }
        ToolTip.visible: moreHover.hovered
        ToolTip.text: strip.participants.slice(strip.limit).map(person => strip.nameFor(person)).join("\n")
    }
}
