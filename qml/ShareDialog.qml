import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Mindarchy 1.0

Popup {
    id: dialog
    objectName: "shareDialog"
    modal: true
    focus: true
    width: Math.min(540, parent ? parent.width - 32 : 540)
    padding: 24
    enter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 120 } }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() {
            var item = target.activeFocusItem
            if (!item || !dialog.visible) return
            var ancestor = item
            while (ancestor && ancestor !== body) ancestor = ancestor.parent
            if (!ancestor) return
            var y = item.mapToItem(body, 0, 0).y
            if (y < scroll.contentY) scroll.contentY = y
            else if (y + item.height > scroll.contentY + scroll.height)
                scroll.contentY = Math.min(scroll.contentHeight - scroll.height, y + item.height - scroll.height)
        }
    }
    property string mapTitle: ""
    readonly property bool shareAvailable: typeof share !== "undefined" && share !== null
    readonly property bool signedIn: shareAvailable && share.signedIn
    readonly property bool sharingActive: shareAvailable && share.mapId.length > 0
    readonly property string userName: shareAvailable ? (share.displayName || share.accountName || "") : ""
    readonly property var members: shareAvailable && share.members ? share.members : []
    readonly property string serverHost: {
        if (!shareAvailable) return ""
        var url = share.serverUrl.replace(/^[a-z]+:\/\//i, "")
        return url.replace(/\/+$/, "")
    }
    property string pending: ""
    property string feedback: ""
    property bool feedbackError: false
    property bool settingsExpanded: false
    property bool confirmStop: false
    property string lastInvitee: ""
    readonly property color ink: ShellTheme.colors["#e0e9ee"] || "#e0e9ee"
    readonly property color muted: ShellTheme.colors["#94a9b7"] || "#94a9b7"
    readonly property color line: ShellTheme.colors["#34434c"] || "#34434c"
    readonly property color surface: ShellTheme.colors["#1e2c36"] || "#1e2c36"
    readonly property color accent: ShellTheme.colors["#70d8c4"] || "#70d8c4"
    readonly property color danger: ShellTheme.colors["#f08b83"] || "#f08b83"
    readonly property var serverModel: {
        var list = shareAvailable ? share.presets.slice() : []
        list.push("Custom…")
        return list
    }
    readonly property int customServerIndex: serverModel.length - 1
    readonly property int detectedServerIndex: {
        if (!shareAvailable) return customServerIndex
        var found = share.presets.indexOf(share.serverUrl)
        return found >= 0 ? found : customServerIndex
    }
    readonly property string statusTone: {
        var s = shareAvailable ? share.shareStatus : ""
        if (/^(Live|Saved|Online|Signed in)/.test(s)) return "good"
        if (/^(Connecting|Syncing|Live ·|Shared · offline|Offline ·)/.test(s)) return "busy"
        if (/^(Offline|Sharing unavailable)$/.test(s) || !s) return "idle"
        return "bad"
    }
    function openTab(index) { tabs.currentIndex = index; open() }
    function begin(action) { pending = action; feedback = ""; feedbackError = false }
    function say(message, error) { feedback = message; feedbackError = !!error }
    function roleLabel(role) { return role === "owner" ? "Owner" : role === "editor" ? "Can edit" : role === "viewer" ? "Can view" : role }
    function copyText(value, message) {
        clipboardHelper.text = value
        clipboardHelper.selectAll()
        clipboardHelper.copy()
        say(message, false)
    }
    function sendInvite() {
        if (!inviteButton.enabled) return
        lastInvitee = inviteAccount.text.trim()
        begin("invite")
        share.inviteOnMap(lastInvitee, inviteRole.currentIndex === 0 ? "editor" : "viewer")
    }
    function acceptCode() {
        if (!joinButton.enabled) return
        begin("join")
        share.acceptInvitation(joinToken.text.trim())
    }
    function opensNewWindow() {
        return shareAvailable && typeof share.canReplaceCurrentDocument === "function" && !share.canReplaceCurrentDocument()
    }
    onClosed: { password.text = ""; confirmStop = false }
    onOpened: {
        if (signedIn) {
            share.refreshSharedMaps()
            if (typeof share.refreshMembers === "function") share.refreshMembers()
        } else account.forceActiveFocus()
    }
    Connections {
        target: dialog.shareAvailable ? share : null
        function onOperationSucceeded(action) {
            if (dialog.pending !== action) return
            dialog.pending = ""
            if (action === "invite") {
                dialog.say((dialog.lastInvitee || "They") + " will see the invitation in Mindarchy.", false)
                inviteAccount.text = ""
            } else if (action === "share") dialog.say("This map is now shared. Invite people by their user name.", false)
            else if (action === "join") { dialog.say("Invitation accepted. Opening the map…", false); joinToken.text = "" }
            else { dialog.say("You’re signed in.", false); password.text = "" }
        }
        function onOperationFailed(message) {
            dialog.pending = ""
            dialog.say(message, true)
        }
    }
    // Off-screen editor used only to reach the system clipboard.
    TextEdit { id: clipboardHelper; visible: false }

    component SectionTitle: Label { font.bold: true; color: dialog.ink; Layout.fillWidth: true; wrapMode: Text.WordWrap }
    component Hint: Label { color: dialog.muted; wrapMode: Text.WordWrap; Layout.fillWidth: true; font.pixelSize: 12 }
    component Card: Rectangle {
        default property alias content: cardColumn.data
        Layout.fillWidth: true
        implicitHeight: cardColumn.implicitHeight + 28
        radius: 10; color: dialog.surface; border.color: dialog.line
        ColumnLayout { id: cardColumn; x: 14; y: 14; width: parent.width - 28; spacing: 8 }
    }

    background: Rectangle {
        color: ShellTheme.colors["#172129"] || "#172129"
        border.color: dialog.line
        radius: 16
    }
    contentItem: ColumnLayout {
        spacing: 14
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: dialog.mapTitle.length ? "Share “" + dialog.mapTitle + "”" : "Share this map"
                font.pixelSize: 22; font.bold: true; color: dialog.ink
                elide: Text.ElideRight; Layout.fillWidth: true
            }
            Rectangle {
                objectName: "shareStatusPill"
                visible: dialog.shareAvailable
                implicitHeight: 26; radius: 13
                implicitWidth: Math.min(200, statusRow.implicitWidth + 20)
                color: dialog.surface; border.color: dialog.line
                RowLayout {
                    id: statusRow; anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10; spacing: 6
                    Rectangle {
                        implicitWidth: 8; implicitHeight: 8; radius: 4
                        color: dialog.statusTone === "good" ? dialog.accent : dialog.statusTone === "busy" ? (ShellTheme.colors["#efaa96"] || "#efaa96")
                             : dialog.statusTone === "bad" ? dialog.danger : dialog.muted
                    }
                    Label {
                        id: statusText
                        objectName: "shareStatusLabel"
                        text: dialog.shareAvailable ? share.shareStatus : "Sharing unavailable"
                        elide: Text.ElideRight; color: dialog.muted; font.pixelSize: 12
                        Layout.fillWidth: true; Layout.maximumWidth: 170
                        HoverHandler { id: statusHover }
                        ToolTip.visible: statusHover.hovered && statusText.truncated; ToolTip.text: text
                    }
                }
            }
        }
        TabBar {
            id: tabs
            objectName: "shareTabs"
            visible: dialog.signedIn
            Layout.fillWidth: true
            TabButton { text: "This map" }
            TabButton {
                text: dialog.shareAvailable && share.unreadSharedMaps && share.unreadSharedMaps.length
                      ? "Shared with me (" + share.unreadSharedMaps.length + " new)" : "Shared with me"
            }
        }
        Flickable {
            id: scroll
            Layout.fillWidth: true
            implicitHeight: Math.min(body.implicitHeight, Math.max(100, (dialog.parent ? dialog.parent.height : 800) - 300))
            contentHeight: body.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            ColumnLayout {
                id: body
                width: scroll.width
                spacing: 14

                // Signed out: the server comes first because accounts belong to it.
                ColumnLayout {
                    visible: !dialog.signedIn
                    Layout.fillWidth: true
                    spacing: 8
                    SectionTitle { text: "Sign in to share and collaborate" }
                    Hint { text: "Sign in once. This device’s secure credential vault remembers your login until you sign out." }
                    RowLayout {
                        Layout.fillWidth: true
                        Label { text: "Server"; color: dialog.muted }
                        Label { text: dialog.serverHost; color: dialog.ink; elide: Text.ElideMiddle; Layout.fillWidth: true }
                        Button { text: "Change…"; flat: true; onClicked: dialog.settingsExpanded = true }
                    }
                    TextField {
                        id: account
                        objectName: "shareSignInAccount"
                        placeholderText: "User name"
                        Accessible.name: "User name"
                        Layout.fillWidth: true
                        onAccepted: password.forceActiveFocus()
                    }
                    TextField {
                        id: password
                        objectName: "shareSignInPassword"
                        placeholderText: "Password"
                        Accessible.name: "Password"
                        echoMode: TextInput.Password
                        Layout.fillWidth: true
                        onAccepted: if (signInButton.enabled) signInButton.clicked()
                    }
                    Button {
                        id: signInButton
                        objectName: "shareSignIn"
                        text: dialog.shareAvailable && share.reconnecting ? "Connecting…" : (dialog.pending === "signin" ? "Signing in…" : "Sign in")
                        highlighted: true
                        enabled: dialog.shareAvailable && !share.reconnecting && !dialog.pending && account.text.trim().length > 0 && password.text.length > 0
                        onClicked: { dialog.begin("signin"); share.signIn(account.text.trim(), password.text) }
                    }
                }

                // This map
                ColumnLayout {
                    visible: tabs.currentIndex === 0 && dialog.signedIn
                    Layout.fillWidth: true
                    spacing: 12
                    Card {
                        visible: !dialog.sharingActive
                        SectionTitle { text: "This map is only on this device" }
                        Hint { text: "Start sharing to upload a copy to " + dialog.serverHost + ". People you invite can open it, and changes sync live." }
                        Button {
                            objectName: "shareShare"
                            text: dialog.pending === "share" ? "Preparing map…" : "Start sharing"
                            highlighted: true
                            enabled: dialog.signedIn && !dialog.pending
                            onClicked: { dialog.begin("share"); share.shareCurrentMap() }
                        }
                    }
                    ColumnLayout {
                        visible: dialog.sharingActive
                        Layout.fillWidth: true
                        spacing: 8
                        SectionTitle { text: "Invite people" }
                        Hint {
                            visible: dialog.sharingActive && !share.canInvite
                            text: "Only the map owner can invite more people."
                        }
                        RowLayout {
                            visible: dialog.sharingActive && share.canInvite
                            enabled: dialog.signedIn && dialog.sharingActive && !dialog.pending
                            Layout.fillWidth: true
                            TextField {
                                id: inviteAccount
                                objectName: "shareAccount"
                                placeholderText: "Their user name"
                                Accessible.name: "User name of the person to invite"
                                Layout.fillWidth: true
                                onAccepted: dialog.sendInvite()
                            }
                            ComboBox {
                                id: inviteRole
                                objectName: "shareRole"
                                model: ["Can edit", "Can view"]
                                Accessible.name: "Invitation permission"
                                implicitWidth: 118
                                ToolTip.visible: hovered
                                ToolTip.text: currentIndex === 0 ? "Can add, change and remove map content" : "Can read the map without making changes"
                            }
                            Button {
                                id: inviteButton
                                objectName: "shareInvite"
                                text: dialog.pending === "invite" ? "Inviting…" : "Invite"
                                highlighted: true
                                enabled: inviteAccount.text.trim().length > 0
                                onClicked: dialog.sendInvite()
                            }
                        }
                    }
                    Card {
                        visible: dialog.sharingActive && dialog.shareAvailable && share.invitationCode.length > 0
                        Hint {
                            text: "If the invitation doesn’t show up for " + (dialog.lastInvitee || "them")
                                  + ", send this code. It works only with their account and expires in 7 days."
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            TextField {
                                id: invitationCode
                                objectName: "shareInvitationCode"
                                text: dialog.shareAvailable ? share.invitationCode : ""
                                readOnly: true; selectByMouse: true
                                Accessible.name: "Invitation code"
                                Layout.fillWidth: true
                            }
                            Button { text: "Copy code"; onClicked: dialog.copyText(invitationCode.text, "Invitation code copied.") }
                        }
                    }
                    ColumnLayout {
                        objectName: "shareMembers"
                        visible: dialog.sharingActive && dialog.members.length > 0
                        Layout.fillWidth: true
                        spacing: 4
                        SectionTitle { text: "People with access" }
                        Repeater {
                            model: dialog.members
                            delegate: RowLayout {
                                required property var modelData
                                readonly property bool isYou: dialog.shareAvailable && modelData.accountId === share.accountName
                                readonly property string shownName: modelData.name || "Unknown account"
                                Layout.fillWidth: true
                                spacing: 10
                                Rectangle {
                                    implicitWidth: 28; implicitHeight: 28; radius: 14
                                    color: modelData.pending ? "transparent" : (ShellTheme.colors["#29463f"] || "#29463f")
                                    border.color: modelData.pending ? dialog.line : "transparent"
                                    Label { anchors.centerIn: parent; text: shownName.charAt(0).toUpperCase(); color: dialog.ink; font.bold: true }
                                }
                                Label {
                                    text: shownName + (isYou ? " (you)" : "")
                                    color: modelData.pending ? dialog.muted : dialog.ink
                                    elide: Text.ElideRight; Layout.fillWidth: true
                                    Accessible.name: text + ", " + dialog.roleLabel(modelData.role) + (modelData.pending ? ", invitation pending" : "")
                                }
                                Label {
                                    text: dialog.roleLabel(modelData.role) + (modelData.pending ? " · invited" : "")
                                    color: dialog.muted; font.pixelSize: 12
                                }
                            }
                        }
                    }
                    ColumnLayout {
                        visible: dialog.sharingActive
                        Layout.fillWidth: true
                        spacing: 6
                        Button {
                            objectName: "shareStopSharing"
                            visible: !dialog.confirmStop
                            text: "Stop syncing this map…"
                            flat: true
                            onClicked: dialog.confirmStop = true
                        }
                        Card {
                            visible: dialog.confirmStop
                            SectionTitle { text: "Stop syncing this map?" }
                            Hint { text: "This copy stays on this device but no longer receives or sends changes. People you invited keep their access to the shared map." }
                            RowLayout {
                                Item { Layout.fillWidth: true }
                                Button { text: "Cancel"; onClicked: dialog.confirmStop = false }
                                Button {
                                    objectName: "shareConfirmStop"
                                    text: "Stop syncing"
                                    onClicked: { dialog.confirmStop = false; share.disconnectSharing(); dialog.say("This map no longer syncs.", false) }
                                }
                            }
                        }
                    }
                }

                // Shared with me
                ColumnLayout {
                    visible: tabs.currentIndex === 1 && dialog.signedIn
                    Layout.fillWidth: true
                    spacing: 8
                    RowLayout {
                        Layout.fillWidth: true
                        SectionTitle { text: "Maps shared with you" }
                        Button { objectName: "shareRefreshMaps"; text: "Refresh"; flat: true; onClicked: share.refreshSharedMaps() }
                    }
                    Card {
                        visible: !dialog.shareAvailable || share.sharedMaps.length === 0
                        Hint { text: "Nothing here yet. Ask the map owner to invite your user name:" }
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: dialog.userName; color: dialog.ink; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                            Button { text: "Copy"; enabled: dialog.userName.length > 0; onClicked: dialog.copyText(dialog.userName, "User name copied.") }
                        }
                    }
                    Repeater {
                        model: dialog.shareAvailable ? share.sharedMaps : []
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool current: dialog.shareAvailable && modelData.id === share.mapId
                            Layout.fillWidth: true
                            implicitHeight: mapRow.implicitHeight + 20
                            radius: 8; color: dialog.surface; border.color: current ? dialog.accent : dialog.line
                            RowLayout {
                                id: mapRow; x: 12; y: 10; width: parent.width - 24; spacing: 10
                                ColumnLayout {
                                    Layout.fillWidth: true; spacing: 2
                                    Label { text: modelData.name || "Untitled map"; color: dialog.ink; font.bold: true; elide: Text.ElideRight; Layout.fillWidth: true }
                                    Label {
                                        text: [modelData.owner ? "Shared by " + modelData.owner : "", dialog.roleLabel(modelData.role || "")]
                                              .filter(function(part) { return part.length > 0 }).join(" · ")
                                        visible: text.length > 0
                                        color: dialog.muted; font.pixelSize: 12; elide: Text.ElideRight; Layout.fillWidth: true
                                    }
                                }
                                Button {
                                    text: current ? "Open now" : "Open"
                                    enabled: !current
                                    Accessible.name: "Open " + (modelData.name || "Untitled map")
                                    ToolTip.visible: hovered && dialog.opensNewWindow()
                                    ToolTip.text: "Opens in a new window so this map stays as it is."
                                    onClicked: { share.openSharedMap(modelData.id); dialog.close() }
                                }
                            }
                        }
                    }
                    SectionTitle { text: "Have an invitation code?"; font.bold: false; Layout.topMargin: 6 }
                    RowLayout {
                        Layout.fillWidth: true
                        TextField {
                            id: joinToken
                            objectName: "shareJoinToken"
                            placeholderText: "Paste invitation code"
                            Accessible.name: "Invitation code"
                            Layout.fillWidth: true
                            onAccepted: dialog.acceptCode()
                        }
                        Button {
                            id: joinButton
                            objectName: "shareJoin"
                            text: dialog.pending === "join" ? "Accepting…" : "Accept"
                            enabled: !dialog.pending && joinToken.text.trim().length > 0
                            onClicked: dialog.acceptCode()
                        }
                    }
                }

                Button {
                    objectName: "shareSettingsToggle"
                    text: (dialog.settingsExpanded ? "▾  " : "▸  ") + "Server settings"
                    flat: true
                    onClicked: dialog.settingsExpanded = !dialog.settingsExpanded
                }
                ColumnLayout {
                    visible: dialog.settingsExpanded
                    Layout.fillWidth: true
                    Hint { text: "Accounts belong to a server. After switching, sign in with an account on that server." }
                    ComboBox {
                        id: serverBox
                        objectName: "shareServerBox"
                        model: dialog.serverModel
                        currentIndex: dialog.detectedServerIndex
                        Accessible.name: "Sharing server"
                        Layout.fillWidth: true
                    }
                    TextField {
                        id: customUrl
                        visible: serverBox.currentIndex === dialog.customServerIndex
                        placeholderText: "https://server.example"
                        Accessible.name: "Custom sharing server address"
                        Layout.fillWidth: true
                        onVisibleChanged: if (visible && !text && dialog.shareAvailable) text = share.serverUrl
                        onAccepted: if (connectButton.enabled) connectButton.clicked()
                    }
                    Button {
                        id: connectButton
                        objectName: "shareConnect"
                        text: "Use this server"
                        enabled: dialog.shareAvailable && !dialog.pending && (customUrl.visible ? customUrl.text.trim().length > 0 : serverBox.currentText.length > 0)
                        onClicked: {
                            share.chooseServer(customUrl.visible ? customUrl.text.trim() : serverBox.currentText)
                            dialog.settingsExpanded = false
                            dialog.say("Server changed to " + dialog.serverHost + ".", false)
                        }
                    }
                }
            }
        }
        // Feedback sits outside the scroll area so it is never scrolled away.
        Rectangle {
            visible: dialog.feedback.length > 0
            Layout.fillWidth: true
            implicitHeight: feedbackRow.implicitHeight + 16
            radius: 8
            color: dialog.feedbackError ? (ShellTheme.colors["#563832"] || "#563832") : (ShellTheme.colors["#29463f"] || "#29463f")
            RowLayout {
                id: feedbackRow; x: 12; y: 8; width: parent.width - 24
                Label {
                    objectName: "shareFeedback"
                    text: dialog.feedback
                    color: dialog.ink
                    wrapMode: Text.WordWrap; Layout.fillWidth: true
                    Accessible.role: Accessible.AlertMessage
                }
                ToolButton {
                    text: "✕"; Accessible.name: "Dismiss message"
                    onClicked: dialog.feedback = ""
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            Label {
                visible: dialog.shareAvailable && (dialog.signedIn || share.rememberedLogin)
                text: dialog.signedIn ? "Signed in as " + (dialog.userName || "you") : "Saved login on this device"
                color: dialog.muted; elide: Text.ElideRight; Layout.fillWidth: true
            }
            Item { visible: !(dialog.shareAvailable && (dialog.signedIn || share.rememberedLogin)); Layout.fillWidth: true }
            Button {
                objectName: "shareSignOut"
                visible: dialog.shareAvailable && (dialog.signedIn || share.rememberedLogin)
                text: dialog.signedIn ? "Sign out" : "Forget login"
                flat: true
                onClicked: { dialog.pending = ""; dialog.feedback = ""; share.signOut() }
            }
            Button { objectName: "shareClose"; text: "Done"; highlighted: true; onClicked: dialog.close() }
        }
    }
}
