import QtQuick
import "inset" as Inset
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Mindarchy 1.0
import "ShareStatus.js" as Status

Popup {
    id: dialog
    objectName: "shareDialog"
    modal: true
    focus: true
    anchors.centerIn: parent
    width: Math.min(signedIn && !settingsExpanded && !confirmStop ? 512 : 456, parent ? parent.width - 32 : 512)
    height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding, parent ? parent.height - 32 : 640)
    padding: 24
    font.family: Qt.platform.os === "linux" ? "DM Sans" : Qt.application.font.family
    closePolicy: pending && pending !== "open" && pending !== "signin"
                 ? Popup.NoAutoClose : Popup.CloseOnEscape | Popup.CloseOnPressOutside

    property string mapTitle: ""
    property bool libraryOnly: false
    readonly property var service: typeof share !== "undefined" ? share : null
    readonly property bool signedIn: service && service.signedIn
    readonly property bool sharingActive: service && service.mapId.length > 0
    readonly property string userName: service ? (service.displayName || service.accountName || "") : ""
    readonly property string serverHost: service ? service.serverUrl.replace(/^https:\/\//i, "").replace(/\/+$/, "") : ""
    readonly property int unreadCount: signedIn ? service.unreadSharedMaps.length : 0
    readonly property bool libraryVisible: signedIn && (libraryOnly || tabs.currentIndex === 1)
    readonly property bool mainView: signedIn && !settingsExpanded && !confirmStop
    property string pending: ""
    property string feedback: ""
    property bool feedbackError: false
    property bool settingsExpanded: false
    property bool confirmStop: false
    readonly property color ink: ShellTheme.colors["#e0e9ee"] || "#e0e9ee"
    readonly property color surface: ShellTheme.colors["#172129"] || "#172129"
    readonly property color accent: ShellTheme.colors["#70d8c4"] || "#70d8c4"
    readonly property color muted: Qt.tint(surface, Qt.alpha(ink, 0.76))
    readonly property color danger: Inset.Style.legible(Inset.Style.danger, surface)
    readonly property string notice: service && service.accountNotice ? service.accountNotice : ""
    readonly property string title: settingsExpanded ? (signedIn ? "Sharing account" : "Sharing server")
                                  : confirmStop ? "Stop syncing this map?"
                                  : !signedIn ? (libraryOnly ? "Sign in to shared maps" : sharingActive ? "Sign in to sync" : "Sign in to share")
                                  : libraryVisible ? "Shared maps"
                                  : mapTitle ? "Share “" + mapTitle + "”" : "Share this map"

    palette.window: surface
    palette.windowText: ink
    palette.text: ink
    palette.buttonText: ink
    palette.placeholderText: muted
    palette.highlight: accent
    palette.highlightedText: Inset.Style.accentInk
    palette.base: Qt.tint(surface, Qt.alpha(ink, 0.045))
    palette.alternateBase: Qt.tint(surface, Qt.alpha(accent, 0.19))
    palette.button: Qt.tint(surface, Qt.alpha(ink, 0.09))
    palette.light: Qt.tint(surface, Qt.alpha(ink, 0.15))
    palette.mid: Qt.tint(surface, Qt.alpha(ink, 0.21))
    palette.brightText: danger

    function openTab(index) {
        tabs.currentIndex = index
        open()
    }
    function resetFeedback() { feedback = ""; feedbackError = false }
    function begin(action) { pending = action; resetFeedback() }
    function say(message, error) { feedback = message; feedbackError = !!error }
    function copyText(value) {
        clipboard.text = value
        clipboard.selectAll()
        clipboard.copy()
        clipboard.clear()
    }
    function focusFirst() {
        if (!visible || pending) return
        if (confirmStop) cancelStop.forceActiveFocus(Qt.TabFocusReason)
        else if (settingsExpanded || !signedIn) account.focusFirst()
        else if (libraryVisible) library.focusFirst()
        else if (!sharingActive || service.canInvite) map.focusFirst()
        else done.forceActiveFocus(Qt.TabFocusReason)
    }
    function back() {
        const fromStop = confirmStop
        settingsExpanded = false
        confirmStop = false
        resetFeedback()
        if (fromStop && stop.visible) stop.forceActiveFocus(Qt.TabFocusReason)
        else if (signedIn) profile.forceActiveFocus(Qt.TabFocusReason)
        else account.focusFirst()
    }
    function finishOpen() {
        if (pending !== "open" && pending !== "join") return
        pending = ""
        library.reset()
        close()
    }
    onAboutToHide: {
        if (pending === "signin") {
            pending = ""
            service.cancelSignIn()
        }
        account.clearPassword()
    }
    onClosed: {
        settingsExpanded = false
        confirmStop = false
        resetFeedback()
        if (pending === "open") {
            pending = ""
            service.cancelMapOpen()
        }
        if (!pending) library.reset()
    }
    onOpened: {
        if (signedIn) {
            service.refreshSharedMaps()
            if (sharingActive && !libraryVisible) service.refreshMembers()
        }
        focusFirst()
    }
    onSignedInChanged: {
        if (!signedIn) {
            map.reset()
            library.reset()
            confirmStop = false
            if (pending !== "signin") pending = ""
        }
        if (visible) Qt.callLater(focusFirst)
    }
    onSharingActiveChanged: if (!sharingActive) map.reset()
    TextEdit { id: clipboard; visible: false; textFormat: TextEdit.PlainText }
    Connections {
        target: dialog.service
        function onOperationSucceeded(action) {
            if (dialog.pending !== action) return
            if (action === "join") {
                dialog.pending = "open"
                return
            }
            dialog.pending = ""
            dialog.resetFeedback()
            if (action === "invite") map.invited()
            else if (action === "share") map.shared()
            else if (action === "signin") account.clearPassword()
        }
        function onOperationFailed(message) {
            const action = dialog.pending
            dialog.pending = ""
            if (!dialog.visible) return
            const uploaded = action === "invite" && map.firstInvite
            map.firstInvite = false
            dialog.say(uploaded ? "The map is shared. " + message : message, true)
            if (action === "invite" || action === "share") map.focusFirst()
            if (action === "join" || action === "open") library.focusFirst()
            if (action === "signin") account.focusFirst()
        }
        function onSharedMapOpened(mapId, title) {
            if (dialog.libraryOnly && dialog.visible && !dialog.pending) dialog.close()
            else dialog.finishOpen()
        }
        function onSharedMapWindowRequested(serverUrl, mapId) { dialog.finishOpen() }
    }
    Connections {
        target: dialog.parent ? dialog.parent.Window.window : null
        function onActiveFocusItemChanged() {
            if (!dialog.visible) return
            const item = target.activeFocusItem
            let ancestor = item
            while (ancestor && ancestor !== body) ancestor = ancestor.parent
            if (!ancestor) return
            const y = item.mapToItem(body, 0, 0).y
            if (y < scroll.contentY) scroll.contentY = Math.max(0, y - 4)
            else if (y + item.height > scroll.contentY + scroll.height)
                scroll.contentY = Math.max(0, Math.min(scroll.contentHeight - scroll.height, y + item.height - scroll.height + 4))
        }
    }

    background: Rectangle {
        color: dialog.surface
        radius: 19
        border.color: dialog.palette.mid
    }
    Overlay.modal: Rectangle { color: "#7004090e" }
    contentItem: ColumnLayout {
        spacing: 18
        Keys.onEscapePressed: function(event) {
            if (dialog.settingsExpanded || dialog.confirmStop) dialog.back()
            else if (!dialog.pending && dialog.libraryVisible && library.enteringCode) library.cancelCode()
            else event.accepted = false
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Rectangle {
                visible: !dialog.confirmStop && !dialog.settingsExpanded
                implicitWidth: 44
                implicitHeight: 44
                radius: 22
                color: dialog.palette.alternateBase
                ShareControls.Glyph {
                    anchors.centerIn: parent
                    size: 26
                    ink: dialog.accent
                    path: "M13 8a3.75 3.75 0 1 1-7.5 0A3.75 3.75 0 0 1 13 8ZM2 20c0-3.5 3.25-5.5 7.25-5.5S16.5 16.5 16.5 20H2ZM16 5a3.25 3.25 0 0 1 0 6.5M18 14.5c2.5.8 4 2.5 4 5.5h-2"
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label {
                    objectName: "shareTitle"
                    text: dialog.title
                    textFormat: Text.PlainText
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    color: dialog.ink
                    elide: Text.ElideMiddle
                    Layout.fillWidth: true
                    HoverHandler { id: titleHover }
                    ToolTip.visible: titleHover.hovered && truncated
                    ToolTip.text: text
                }
                ShareControls.Hint {
                    objectName: "shareStatusLabel"
                    visible: dialog.mainView && !dialog.libraryVisible
                    text: dialog.sharingActive ? Status.detail(dialog.signedIn, dialog.service.shareStatus, dialog.service.role === "viewer")
                                               : "Not shared"
                    color: dialog.sharingActive && Status.summary(dialog.signedIn, dialog.service.shareStatus) === "Check sync"
                           ? dialog.danger : dialog.muted
                }
            }
            ShareControls.Push {
                id: done
                objectName: "shareClose"
                visible: dialog.mainView
                text: dialog.pending === "open" ? "Cancel" : "Done"
                compact: true
                enabled: !dialog.pending || dialog.pending === "open"
                onClicked: dialog.close()
            }
        }
        TabBar {
            id: tabs
            objectName: "shareTabs"
            visible: dialog.mainView && !dialog.libraryOnly
            enabled: !dialog.pending
            Layout.fillWidth: true
            padding: 3
            spacing: 2
            background: Rectangle { radius: 10; color: Inset.Style.well; border.color: Inset.Style.line }
            ShareControls.Segment { text: "This map" }
            ShareControls.Segment { text: dialog.unreadCount ? "Shared maps (" + dialog.unreadCount + ")" : "Shared maps" }
            onCurrentIndexChanged: {
                if (!dialog.visible) return
                dialog.resetFeedback()
                scroll.contentY = 0
                if (currentIndex === 0 && dialog.sharingActive) dialog.service.refreshMembers()
            }
        }
        Flickable {
            id: scroll
            objectName: "shareScroll"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 50
            // Give the outer keyboard focus ring room at all four edges.
            readonly property int focusMargin: 3
            Layout.margins: -focusMargin
            implicitHeight: body.implicitHeight + 2 * focusMargin
            contentHeight: body.implicitHeight + 2 * focusMargin
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar {}
            ColumnLayout {
                id: body
                x: scroll.focusMargin
                y: scroll.focusMargin
                width: scroll.width - 2 * scroll.focusMargin - (scroll.contentHeight > scroll.height ? 14 : 0)
                spacing: 12
                ShareAccount {
                    id: account
                    sheet: dialog
                    Layout.fillWidth: true
                    visible: !dialog.confirmStop && (!dialog.signedIn || dialog.settingsExpanded)
                }
                ShareMap {
                    id: map
                    sheet: dialog
                    Layout.fillWidth: true
                    visible: dialog.mainView && !dialog.libraryVisible
                }
                SharedMaps {
                    id: library
                    sheet: dialog
                    Layout.fillWidth: true
                    visible: dialog.mainView && dialog.libraryVisible
                }
                ColumnLayout {
                    visible: dialog.confirmStop
                    Layout.fillWidth: true
                    spacing: 18
                    ShareControls.Hint {
                        text: "This copy will stop sending and receiving changes. The shared map stays on the server, and everyone keeps their access."
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        Item { Layout.fillWidth: true }
                        ShareControls.Push {
                            id: cancelStop
                            objectName: "shareCancelStop"
                            text: "Cancel"
                            onClicked: dialog.back()
                        }
                        ShareControls.Push {
                            objectName: "shareConfirmStop"
                            text: "Stop syncing"
                            destructive: true
                            onClicked: {
                                if (!dialog.service.disconnectSharing()) return
                                dialog.confirmStop = false
                                dialog.say("This copy no longer syncs.", false)
                                dialog.focusFirst()
                            }
                        }
                    }
                }
            }
        }
        ShareControls.Hint {
            visible: text.length > 0
            text: dialog.notice
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            visible: dialog.feedback.length > 0
            Layout.fillWidth: true
            ShareControls.Hint {
                objectName: "shareFeedback"
                text: dialog.feedback
                color: dialog.feedbackError ? dialog.danger : dialog.ink
                Accessible.role: Accessible.AlertMessage
            }
            ShareControls.Push {
                text: "Dismiss"
                flat: true
                compact: true
                onClicked: dialog.resetFeedback()
            }
        }
        RowLayout {
            visible: dialog.mainView
            Layout.fillWidth: true
            spacing: 8
            Inset.Button {
                id: profile
                compact: true
                flat: true
                objectName: "shareProfile"
                Layout.fillWidth: true
                Layout.maximumWidth: implicitContentWidth + 18
                enabled: !dialog.pending
                horizontalPadding: 4
                ToolTip.visible: hovered
                ToolTip.delay: 450
                ToolTip.text: "Account and server settings"
                hoverEnabled: true
                Accessible.name: "Sharing account and server settings for " + dialog.userName
                onClicked: account.showSettings()
                Keys.onReturnPressed: account.showSettings()
                contentItem: RowLayout {
                    spacing: 9
                    ShareControls.Hint {
                        text: dialog.userName + " · " + dialog.serverHost
                        maximumLineCount: 1
                        elide: Text.ElideMiddle
                        wrapMode: Text.NoWrap
                    }
                    ShareControls.Glyph { path: "M9 5l7 7-7 7"; size: 15; ink: dialog.muted }
                }
            }
            Item { Layout.fillWidth: true; Layout.preferredWidth: 0 }
            ShareControls.Push {
                id: stop
                objectName: "shareStopSharing"
                visible: dialog.sharingActive && !dialog.libraryVisible
                text: "Stop syncing…"
                destructive: true
                compact: true
                flat: true
                enabled: !dialog.pending
                onClicked: {
                    dialog.resetFeedback()
                    dialog.confirmStop = true
                    dialog.focusFirst()
                }
            }
        }
    }
}
