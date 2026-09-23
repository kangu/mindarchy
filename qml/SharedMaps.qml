import QtQuick
import QtQuick.Controls

Popup {
    id: maps
    objectName: "sharedMaps"
    property var model: []
    signal mapRequested(string mapId)
    signal invitationRequested(string token)
    signal dismissRequested()
    signal manageSharingRequested()
    width: 300
    height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, 360)
    padding: 12
    background: Rectangle { color: "#172129"; border.color: "#405461"; radius: 8 }
    contentItem: Column {
        width: maps.width - maps.leftPadding - maps.rightPadding
        spacing: 6
        Label { text: "New maps shared with you"; color: "#e0e9ee"; font.pixelSize: 16; font.bold: true }
        Repeater {
            model: maps.model
            delegate: Button {
                required property var modelData
                width: maps.width - 24
                implicitHeight: 54
                padding: 8
                Accessible.name: (modelData.name || "Untitled map") + (modelData.owner ? ", shared by " + modelData.owner : "")
                contentItem: Column {
                    spacing: 2
                    Label {
                        width: parent.width
                        text: modelData.name || "Untitled map"
                        color: "#e0e9ee"
                        elide: Text.ElideRight
                    }
                    Label {
                        width: parent.width
                        text: modelData.inviteToken
                            ? "Invitation · shared by " + (modelData.owner || "a collaborator")
                            : "Shared by " + (modelData.owner || "a collaborator")
                        color: "#9bb0bb"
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
            Button { text: "Open sharing"; onClicked: maps.manageSharingRequested() }
            Button { text: "Dismiss"; onClicked: maps.dismissRequested() }
        }
    }
}
