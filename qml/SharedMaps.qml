import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "ShareStatus.js" as Status

ColumnLayout {
    id: library
    objectName: "sharedMaps"
    required property var sheet
    readonly property var service: sheet.service
    readonly property var invitations: service ? service.pendingInvitations : []
    readonly property var maps: service ? service.sharedMaps : []
    readonly property bool empty: !invitations.length && !maps.length
    readonly property bool loading: service && service.mapsLoading
    property bool enteringCode: false
    property string acceptingId: ""
    spacing: 12

    function reset() {
        enteringCode = false
        acceptingId = ""
        code.clear()
    }
    function cancelCode() {
        reset()
        sheet.resetFeedback()
        codeToggle.forceActiveFocus(Qt.TabFocusReason)
    }
    function accept(token, id) {
        if (!token || sheet.pending || !sheet.signedIn) return
        acceptingId = id
        sheet.begin("join")
        service.acceptInvitation(token)
    }
    function focusFirst() {
        if (enteringCode) code.forceActiveFocus()
        else if (invites.count) invites.itemAt(0).focusButton()
        else codeToggle.forceActiveFocus(Qt.TabFocusReason)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6
        ShareControls.Heading {
            visible: library.enteringCode
            text: "Invitation code"
        }
        ShareControls.Push {
            id: codeToggle
            objectName: "shareCodeToggle"
            compact: true
            flat: library.enteringCode
            text: library.enteringCode ? "Cancel" : "Use invitation code…"
            enabled: !library.sheet.pending
            onClicked: {
                if (library.enteringCode) { library.cancelCode(); return }
                library.sheet.resetFeedback()
                library.enteringCode = true
                code.forceActiveFocus()
            }
        }
        Item { Layout.fillWidth: true; visible: !library.enteringCode }
        ShareControls.Push {
            objectName: "shareDismissNotifications"
            visible: !library.enteringCode && library.sheet.unreadCount > 0
            compact: true
            flat: true
            text: "Mark all read"
            enabled: !library.sheet.pending
            onClicked: library.service.dismissSharedMapNotifications()
        }
        ShareControls.Push {
            objectName: "shareRefreshMaps"
            visible: !library.enteringCode
            compact: true
            flat: true
            text: library.loading ? "Refreshing…" : "Refresh"
            enabled: !library.loading && !library.sheet.pending
            onClicked: library.service.refreshSharedMaps()
        }
    }
    RowLayout {
        visible: library.enteringCode
        Layout.fillWidth: true
        enabled: !library.sheet.pending
        spacing: 8
        ShareControls.Field {
            id: code
            objectName: "shareJoinToken"
            placeholderText: "Paste invitation code"
            Accessible.name: "Invitation code"
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            onAccepted: library.accept(text.trim(), "")
            onTextEdited: if (library.sheet.feedbackError) library.sheet.resetFeedback()
        }
        ShareControls.Push {
            objectName: "shareJoin"
            text: library.sheet.pending === "join" && !library.acceptingId ? "Accepting…" : "Accept"
            enabled: code.text.trim().length > 0
            highlighted: true
            onClicked: library.accept(code.text.trim(), "")
        }
    }
    ShareControls.Hint {
        visible: !library.enteringCode && text.length > 0
        text: library.service ? library.service.mapsError : ""
        Accessible.role: Accessible.AlertMessage
    }
    ShareControls.Heading { visible: invites.count > 0; text: "Invitations" }
    Repeater {
        id: invites
        model: library.enteringCode ? [] : library.invitations
        delegate: MapRow { invitation: true }
    }
    ColumnLayout {
        visible: !library.enteringCode && library.empty && !library.loading && library.service && !library.service.mapsError
        Layout.fillWidth: true
        spacing: 6
        ShareControls.Heading { text: "No shared maps yet" }
        ShareControls.Hint { text: "To receive an invitation, give the map owner your username." }
        RowLayout {
            Layout.fillWidth: true
            ShareControls.Heading { text: library.sheet.userName; maximumLineCount: 1; elide: Text.ElideRight }
            ShareControls.Push {
                text: "Copy username"
                compact: true
                enabled: library.sheet.userName.length > 0
                onClicked: {
                    library.sheet.copyText(library.sheet.userName)
                    library.sheet.say("Username copied.", false)
                }
            }
        }
    }
    ShareControls.Heading { visible: invites.count > 0 && library.maps.length > 0; text: "Maps" }
    Repeater {
        model: library.enteringCode ? [] : library.maps
        delegate: MapRow {}
    }

    component MapRow: RowLayout {
        id: row
        required property var modelData
        required property int index
        property bool invitation: false
        readonly property string title: modelData.name || "Untitled map"
        readonly property bool current: !invitation && modelData.id === library.service.mapId
        readonly property bool unread: library.service.unreadSharedMaps.some(entry => entry.id === modelData.id)
        readonly property bool pending: library.sheet.pending.length > 0 && library.acceptingId === modelData.id
        readonly property string deadline: invitation && modelData.expiresAt
            ? "Expires " + Qt.formatDate(new Date(modelData.expiresAt * 1000), "MMM d") : ""
        Layout.fillWidth: true
        Layout.minimumHeight: 46
        spacing: 10
        function focusButton() { action.forceActiveFocus(Qt.TabFocusReason) }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 3
            ShareControls.Heading {
                text: row.title
                maximumLineCount: 1
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
                HoverHandler { id: titleHover }
                ToolTip.visible: titleHover.hovered && truncated
                ToolTip.text: text
            }
            ShareControls.Hint {
                text: [row.unread ? "New" : "", row.modelData.owner && row.modelData.role !== "owner"
                       ? "From " + row.modelData.owner : "", Status.roleLabel(row.modelData.role),
                       row.deadline].filter(Boolean).join(" · ")
                visible: text.length > 0
                maximumLineCount: 1
                elide: Text.ElideRight
                wrapMode: Text.NoWrap
            }
        }
        ShareControls.Push {
            id: action
            objectName: (row.invitation ? "shareAcceptInvitation" : "shareOpenMap") + row.index
            compact: true
            Layout.minimumWidth: 74
            text: row.pending ? (row.invitation ? "Accepting…" : "Opening…")
                  : row.invitation ? "Accept" : row.current ? "Current" : "Open"
            highlighted: row.invitation && row.index === 0 && !library.enteringCode
            enabled: !row.current && !library.sheet.pending
            Accessible.name: (row.invitation ? "Accept invitation to " : row.current ? "Current map, " : "Open ") + row.title
            Accessible.description: row.deadline
            ToolTip.visible: hovered && library.service.canReplaceCurrentDocument && !library.service.canReplaceCurrentDocument()
            ToolTip.text: "Opens in a new window so your current map stays open."
            onClicked: {
                if (row.invitation) library.accept(row.modelData.inviteToken, row.modelData.id)
                else {
                    library.acceptingId = row.modelData.id
                    library.sheet.begin("open")
                    library.service.openSharedMap(row.modelData.id)
                }
            }
        }
    }
}
