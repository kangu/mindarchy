import QtQuick
import QtQuick.Controls
import Mindarchy 1.0

Row {
    id: strip
    objectName: "presenceStrip"
    property var participants: []
    spacing: 4

    function idFor(entry) {
        return typeof entry === "string" ? entry : ((entry && (entry.id || entry.accountId)) || "")
    }

    function nameFor(entry) {
        const id = idFor(entry)
        return typeof entry === "string" ? entry : ((entry && entry.name) || id || "Participant")
    }

    function labelFor(entry) {
        const name = nameFor(entry).trim()
        const words = name.split(/\s+/).filter(Boolean)
        if (words.length > 1) return (words[0][0] + words[words.length - 1][0]).toUpperCase()
        return (words[0] || "?").slice(0, 2).toUpperCase()
    }

    function colorFor(entry) {
        const palette = ["#f4b8a4", "#a8dcc2", "#a9c8ec", "#e6c9f2", "#f6e2a4", "#b8e6de", "#f2c2d2", "#cdd6a4"]
        if (typeof entry !== "string" && entry && entry.color) return entry.color
        const stableId = idFor(entry) || nameFor(entry)
        let hash = 0
        for (let i = 0; i < stableId.length; ++i) hash = (hash * 31 + stableId.charCodeAt(i)) % 2147483647
        return palette[hash % palette.length]
    }

    function tooltipFor(entry) {
        const name = nameFor(entry)
        const id = idFor(entry)
        return id && id !== name ? name + "\n" + id : name
    }

    Repeater {
        model: strip.participants
        delegate: Rectangle {
            width: 26; height: 26; radius: 13
            color: strip.colorFor(modelData)
            border.color: ShellTheme.colors["#172129"] || "#172129"
            // Avatar fills are pastel, so initials use dark ink for contrast.
            Text { anchors.centerIn: parent; text: strip.labelFor(modelData); color: "#13222b"; font.bold: true; font.pixelSize: 11 }
            Accessible.role: Accessible.StaticText
            Accessible.name: strip.nameFor(modelData) + " is here"
            ToolTip.visible: ma.containsMouse
            ToolTip.text: strip.tooltipFor(modelData)
            MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true }
        }
    }
}
