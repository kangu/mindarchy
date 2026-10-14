import QtQuick
import QtQuick.Controls
import Mindarchy 1.0

Popup {
    id: maps
    objectName: "sharedMaps"
    property var model: []
    signal mapRequested(string mapId)
    signal invitationRequested(string token)
    signal dismissRequested()
    signal manageSharingRequested()
    readonly property color ink: ShellTheme.colors["#e0e9ee"] || "#e0e9ee"
    readonly property color muted: ShellTheme.colors["#94a9b7"] || "#94a9b7"
    width: 320
    height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 380)
    padding: 12
    focus: true
    onOpened: if (entries.count > 0) entries.itemAt(0).forceActiveFocus()
    background: Rectangle {
        color: ShellTheme.colors["#172129"] || "#172129"
        border.color: ShellTheme.colors["#34434c"] || "#34434c"
        radius: 8
    }
    function roleLabel(role) { return role === "editor" ? "can edit" : role === "viewer" ? "can view" : "" }
    contentItem: Column {
        width: maps.width - maps.leftPadding - maps.rightPadding
        spacing: 6
        Label { text: "Shared with you"; color: maps.ink; font.pixelSize: 16; font.bold: true }
        Label {
            visible: entries.count === 0
            width: parent.width; wrapMode: Text.WordWrap
            text: "Nothing new."; color: maps.muted
        }
        Repeater {
            id: entries
            model: maps.model
            delegate: Button {
                required property var modelData
                readonly property string owner: modelData.owner || "Someone"
                width: maps.width - 24
                implicitHeight: 56
                padding: 8
                Accessible.name: (modelData.inviteToken ? "Accept invitation to " : "Open ")
                                 + (modelData.name || "Untitled map") + ", shared by " + owner
                background: Rectangle {
                    radius: 6
                    color: parent.down ? (ShellTheme.colors["#35505a"] || "#35505a")
                         : parent.hovered || parent.activeFocus ? (ShellTheme.colors["#2a3d48"] || "#2a3d48")
                         : (ShellTheme.colors["#1e2c36"] || "#1e2c36")
                    border.color: parent.activeFocus ? (ShellTheme.colors["#70d8c4"] || "#70d8c4") : "transparent"
                }
                contentItem: Column {
                    spacing: 2
                    Label {
                        width: parent.width
                        text: modelData.name || "Untitled map"
                        color: maps.ink
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        text: (modelData.inviteToken ? "Invitation from " : "Shared by ") + owner
                              + (maps.roleLabel(modelData.role) ? " · you " + maps.roleLabel(modelData.role) : "")
                              + (modelData.inviteToken ? " · click to accept" : "")
                        color: maps.muted
                        font.pixelSize: 11
                        elide: Text.ElideRight
                    }
                }
                onClicked: modelData.inviteToken
                    ? maps.invitationRequested(modelData.inviteToken)
                    : maps.mapRequested(modelData.id)
            }
        }
        Row {
            width: parent.width
            spacing: 6
            Button { text: "All shared maps…"; onClicked: maps.manageSharingRequested() }
            Button { text: "Dismiss all"; onClicked: maps.dismissRequested() }
        }
    }
}
