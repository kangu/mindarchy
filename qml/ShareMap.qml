import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ShareStatus.js" as Status

ColumnLayout {
    id: map
    required property var sheet
    readonly property var service: sheet.service
    readonly property bool active: sheet.sharingActive
    readonly property bool owner: active && service.canInvite
    readonly property string recipient: username.text.trim()
    readonly property var members: service ? service.members : []
    readonly property string conflict: {
        if (!recipient || !sheet.signedIn) return ""
        if (recipient === sheet.userName || recipient === service.accountName)
            return "That’s your username. Enter someone else’s to invite them."
        for (const person of members) {
            if (!person.pending && (person.name === recipient || person.accountId === recipient))
                return recipient + " already has access."
        }
        return ""
    }
    property string invitedName: ""
    readonly property bool joined: !!invitedName && members.some(person =>
        !person.pending && (person.name === invitedName || person.accountId === invitedName))
    property bool copied: false
    property bool firstInvite: false
    spacing: 16

    function focusFirst() {
        if (visible && username.visible && username.enabled) username.forceActiveFocus()
    }
    function reset() {
        username.clear()
        permission.currentIndex = 0
        invitedName = ""
        firstInvite = false
        copied = false
    }
    function submit() {
        if (!visible || !sheet.signedIn || sheet.pending || conflict) return
        if (!active) {
            sheet.begin("share")
            service.shareCurrentMap()
        } else if (owner && recipient) {
            sheet.begin("invite")
            service.inviteOnMap(recipient, permission.currentIndex === 0 ? "editor" : "viewer")
        }
    }
    function shared() {
        if (recipient && owner && !conflict) {
            firstInvite = true
            submit()
        } else {
            sheet.say("This map is shared. You can invite people now.", false)
            focusFirst()
        }
    }
    function invited() {
        firstInvite = false
        invitedName = recipient
        copied = false
        username.clear()
        focusFirst()
    }

    ShareControls.Hint {
        visible: text.length > 0
        text: map.service && map.service.accessRemoved ? "Stop syncing to keep editing a separate copy on this device."
            : map.service && map.service.linkWarning ? map.service.linkWarning : ""
        Accessible.role: Accessible.AlertMessage
    }
    ColumnLayout {
        Layout.fillWidth: true
        spacing: 9
        visible: !map.active || map.owner
        enabled: map.sheet.signedIn && !map.sheet.pending && (!map.active || map.owner)
        ShareControls.Heading { text: "Invite people" }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ShareControls.Field {
                id: username
                objectName: "shareAccount"
                placeholderText: map.active ? "Username" : "Username (optional)"
                Accessible.name: "Username of the person to invite"
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onAccepted: if (map.recipient) map.submit()
                onTextEdited: if (map.sheet.feedbackError) map.sheet.resetFeedback()
            }
            ShareControls.Choice {
                id: permission
                objectName: "shareRole"
                Layout.preferredWidth: 116
                model: ["Can edit", "Can view"]
                Accessible.name: "Invitation permission"
                ToolTip.visible: hovered
                ToolTip.delay: 450
                ToolTip.text: currentIndex === 0 ? "Can change the shared map" : "Can open the shared map without changing it"
            }
            ShareControls.Push {
                objectName: "shareInvite"
                visible: map.active
                text: map.sheet.pending === "invite" ? "Inviting…" : "Invite"
                highlighted: true
                enabled: map.owner && map.recipient.length > 0 && !map.conflict
                onClicked: map.submit()
            }
        }
        ShareControls.Hint {
            visible: text.length > 0
            text: map.conflict || (map.active ? "" : "Upload to " + map.sheet.serverHost
                  + ". Only people you invite can open it.")
        }
        ShareControls.Push {
            objectName: "shareShare"
            visible: !map.active
            Layout.fillWidth: true
            Layout.topMargin: 5
            text: map.sheet.pending === "share" ? "Sharing…" : map.recipient ? "Share and invite" : "Start sharing"
            highlighted: true
            enabled: !map.conflict
            onClicked: map.submit()
        }
    }
    RowLayout {
        visible: map.owner && map.invitedName.length > 0 && map.service.invitationCode.length > 0
        Layout.fillWidth: true
        spacing: 12
        ColumnLayout {
            spacing: 3
            ShareControls.Heading {
                objectName: "shareInvitationResult"
                text: map.joined ? map.invitedName + " joined" : "Invited " + map.invitedName
                elide: Text.ElideRight
                maximumLineCount: 1
                Accessible.role: Accessible.AlertMessage
            }
            ShareControls.Hint {
                objectName: "shareDeliveryHint"
                visible: !map.joined
                text: map.service && map.service.automaticInvitationDelivery
                    ? "They’ll see it in Shared maps when they sign in.\nThey have 7 days to accept."
                    : "If they’re offline, send them this code. It expires in 7 days."
            }
        }
        ShareControls.Push {
            objectName: "shareCopyCode"
            visible: !map.joined
            enabled: !map.sheet.pending
            text: map.copied ? "Copied" : "Copy code"
            compact: true
            onClicked: {
                map.sheet.copyText(map.service.invitationCode)
                map.copied = true
                copyTimeout.restart()
            }
            Timer { id: copyTimeout; interval: 2000; onTriggered: map.copied = false }
        }
    }
    ColumnLayout {
        objectName: "shareMembers"
        visible: map.active && !map.service.accessRemoved
        Layout.fillWidth: true
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            ShareControls.Heading { text: "People" }
            ShareControls.Push {
                objectName: "shareRefreshMembers"
                compact: true
                flat: true
                text: map.service && map.service.membersLoading ? "Refreshing…" : "Refresh"
                enabled: map.service && !map.service.membersLoading && !map.sheet.pending
                onClicked: map.service.refreshMembers()
            }
        }
        ShareControls.Hint {
            visible: text.length > 0
            text: map.service && map.service.membersError ? map.service.membersError
                : !map.members.length && map.service && !map.service.membersLoading ? "The list of people isn’t available." : ""
        }
        Rectangle {
            visible: map.members.length > 0
            Layout.fillWidth: true
            implicitHeight: people.implicitHeight + 16
            radius: 12
            color: map.sheet.palette.base
            ColumnLayout {
                id: people
                x: 12
                y: 8
                width: parent.width - 24
                spacing: 6
                Repeater {
                    model: map.members
                    delegate: RowLayout {
                        id: person
                        required property var modelData
                        required property int index
                        readonly property bool you: modelData.accountId === map.service.accountName
                        readonly property string name: modelData.name || (you ? map.sheet.userName : "Unknown account")
                        readonly property bool invited: !!modelData.pending
                        Layout.fillWidth: true
                        Layout.minimumHeight: 40
                        spacing: 11
                        ShareControls.Avatar { name: person.name; pending: person.invited }
                        Label {
                            objectName: "sharePerson" + person.index
                            text: person.name + (person.you ? " (you)" : "")
                            textFormat: Text.PlainText
                            color: person.invited ? map.sheet.muted : map.sheet.ink
                            font.pixelSize: 14
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                            Accessible.name: text + ", " + Status.roleLabel(person.modelData.role)
                                             + (person.invited ? ", invitation pending" : "")
                            HoverHandler { id: nameHover }
                            ToolTip.visible: nameHover.hovered && truncated
                            ToolTip.text: text
                        }
                        Label {
                            text: (person.invited ? "Invited · " : "") + Status.roleLabel(person.modelData.role)
                            color: map.sheet.muted
                            font.pixelSize: 13
                        }
                    }
                }
            }
        }
        ShareControls.Hint {
            visible: !map.owner && map.service && !!map.service.role
            text: "Only the owner can invite people."
        }
    }
}
