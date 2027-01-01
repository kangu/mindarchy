import QtQuick
import "inset" as Inset
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Dialogs
import Mindarchy 1.0
import "ShareStatus.js" as ShareStatus

FocusScope {
    id: home
    objectName: "welcomeScreen"
    required property var host
    property var maps: []
    property var sharedMaps: []
    readonly property bool signedIn: host.sharingCoordinator && host.sharingCoordinator.signedIn
    readonly property bool restoringLogin: !signedIn && host.sharingCoordinator && host.sharingCoordinator.reconnecting
    readonly property int unreadCount: signedIn ? host.sharingCoordinator.unreadSharedMaps.length : 0
    readonly property var newInvitations: signedIn
        ? host.sharingCoordinator.unreadSharedMaps.filter(item => !!item.inviteToken) : []
    readonly property string invitationSummary: {
        if (!newInvitations.length) return ""
        if (newInvitations.length > 1) return "You have " + newInvitations.length + " new invitations."
        const invitation = newInvitations[0]
        const sender = invitation.owner ? invitation.owner + " invited you to " : "You’ve been invited to "
        return sender + "“" + (invitation.name || "Untitled map") + "”."
    }
    property string errorText: ""
    property string locatePath: ""
    readonly property color ink: host.ink
    readonly property color muted: host.muted
    readonly property color surface: ShellTheme.colors["#172129"] || "#172129"
    readonly property color line: ShellTheme.colors["#2a3943"] || "#2a3b46"
    readonly property color thumbFill: ShellTheme.colors["#111920"] || "#0d171d"
    readonly property int columns: width >= 1100 ? 3 : width >= 720 ? 2 : 1

    function refresh() {
        maps = host.controller ? host.controller.recentMaps() : []
        sharedMaps = host.sharingCoordinator ? host.sharingCoordinator.recentSharedMaps : []
        if (host.welcomeErrorText) errorText = host.welcomeErrorText
    }
    function openDocument() { pickerFocus = host.activeFocusItem; picker.open() }
    function goBack() { if (host.welcomeReturnDocumentId > 0) host.dismissWelcomeToPrevious() }
    property var pickerFocus: null
    function restorePickerFocus() { host.requestActivate(); pickerFocusTimer.restart() }
    function focusControl(item) {
        if (host.modalInteraction || !item || !item.enabled) return
        item.forceActiveFocus(Qt.TabFocusReason)
        scrollFocusTimer.restart()
    }
    function ensureVisible(item) {
        if (host.modalInteraction || !host.welcomeVisible || !item || !item.activeFocus) return
        var flick = scroll.contentItem
        var y = item.mapToItem(flick.contentItem, 0, 0).y
        var target = flick.contentY
        if (y < target + 8) target = y - 8
        else if (y + item.height > target + flick.height - 8) target = y + item.height - flick.height + 8
        flick.contentY = Math.max(0, Math.min(target, flick.contentHeight - flick.height))
    }
    function controls(group) {
        var result = []
        if (group === "new") return [blankMap, clientTemplate, meetingTemplate]
        if (group === "local") {
            result.push(openFile)
            for (var i = 0; i < localRows.count; ++i) result.push(localRows.itemAt(i))
            return result
        }
        if (signInShared.visible) result.push(signInShared)
        for (var j = 0; j < sharedRows.count; ++j) result.push(sharedRows.itemAt(j))
        return result
    }
    function navigate(event, source, group) {
        if (event.modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.AltModifier)) return
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) {
            event.accepted = true
            if (!event.isAutoRepeat) source.clicked()
            return
        }
        if (event.key === Qt.Key_Escape) {
            event.accepted = true
            if (host.welcomeReturnDocumentId > 0) goBack()
            else focusControl(blankMap)
            return
        }
        var items = controls(group)
        if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            event.accepted = true
            var step = event.key === Qt.Key_Home ? 1 : -1
            var index = event.key === Qt.Key_Home ? 0 : items.length - 1
            while (index >= 0 && index < items.length) {
                if (items[index] && items[index].enabled) { focusControl(items[index]); return }
                index += step
            }
            return
        }
        if ([Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].indexOf(event.key) < 0) return
        event.accepted = true
        var direction = (event.key === Qt.Key_Left || event.key === Qt.Key_Up) ? -1 : 1
        var current = items.indexOf(source)
        if (current < 0) current = direction > 0 ? -1 : 0
        for (var offset = 1; offset <= items.length; ++offset) {
            var next = (current + offset * direction + items.length) % items.length
            if (items[next] && items[next].enabled) { focusControl(items[next]); return }
        }
    }
    function openMap(path) {
        if (host.controller.open(path)) {
            errorText = ""; host.welcomeErrorText = ""; host.welcomeVisible = false; host.focusDocument()
        } else errorText = host.controller.error
    }
    function locateMissing(path) { locatePath = path; picker.open() }
    function createTemplate(id) {
        if (id === "blank") { host.startWelcomeMap(); return }
        if (!host.controller || !host.controller.loadWelcomeTemplate(id)) {
            errorText = host.controller ? host.controller.error : "Could not create this map. Please try again."
            if (!errorText) errorText = "Could not create this map. Please try again."
            return
        }
        errorText = ""; host.welcomeErrorText = ""; host.startWelcomeMap()
    }
    function openShared(entry) {
        if (!entry || !signedIn) return
        if (typeof desktopApplication !== "undefined" && desktopApplication)
            desktopApplication.openSharedMap(entry.serverUrl, entry.mapId)
        else if (host.sharingCoordinator) host.sharingCoordinator.joinSharedMap(entry.mapId)
    }

    Connections {
        target: home.host
        function onActiveChanged() { if (home.host.active) home.refresh() }
        function onWelcomeErrorTextChanged() { home.errorText = home.host.welcomeErrorText }
    }
    Connections {
        target: home.host.sharingCoordinator
        function onSharedMapOpened(mapId, title) {
            if (mapId !== home.host.sharingCoordinator.mapId) return
            const target = home.host
            target.welcomeErrorText = ""
            target.welcomeVisible = false
            target.focusDocument()
        }
        function onRecentSharedMapsChanged() { home.refresh() }
        function onSignedInChanged() { home.refresh() }
        function onReconnectingChanged() { home.refresh() }
    }
    Timer { id: scrollFocusTimer; interval: 0; onTriggered: home.ensureVisible(home.host.activeFocusItem) }
    Timer { id: pickerFocusTimer; interval: 0; onTriggered: if (home.visible) home.focusControl(home.pickerFocus || openFile) }
    Timer { id: initialFocusTimer; interval: 0; onTriggered: home.focusControl(blankMap) }
    Shortcut { sequence: "Escape"; enabled: !home.host.modalInteraction && home.host.welcomeReturnDocumentId > 0; onActivated: home.goBack() }
    Component.onCompleted: { refresh(); initialFocusTimer.start() }

    FileDialog {
        id: picker
        objectName: "welcomeFilePicker"
        title: home.locatePath ? "Locate “%1”".arg(home.locatePath.split("/").pop()) : "Open a mindmap"
        nameFilters: ["Mindarchy maps (*.omm *.json)"]
        onAccepted: { home.locatePath = ""; home.openMap(host.activeWorkspace.localPath(selectedFile)); if (host.welcomeVisible) home.restorePickerFocus() }
        onRejected: { home.locatePath = ""; home.restorePickerFocus() }
    }

    Rectangle { anchors.fill: parent; color: host.color }
    RowLayout {
        anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
        anchors.leftMargin: host.integratedMacToolbar ? 108 : 32
        anchors.rightMargin: 28 + host.windowsCaptionWidth
        height: 58
        DragHandler { target: null; acceptedButtons: Qt.LeftButton; onActiveChanged: if (active) home.host.startSystemMove() }
        Label { text: "mindarchy"; color: home.ink; font.pixelSize: 17; font.weight: Font.DemiBold; font.letterSpacing: -.4 }
        Item { Layout.fillWidth: true }
        Label { text: "A little space to think."; color: home.muted; font.pixelSize: 12; visible: home.width > 760 && !home.host.packageUpdate }
        OmarchyUpdateButton { objectName: "welcomeUpdate"; host: home.host }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent; anchors.topMargin: 70
        clip: true; ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        contentWidth: availableWidth
        Connections {
            target: scroll.contentItem
            function onContentHeightChanged() { scrollFocusTimer.restart() }
            function onHeightChanged() { scrollFocusTimer.restart() }
        }
        ColumnLayout {
            width: Math.min(1320, scroll.availableWidth - (home.width < 720 ? 28 : 64))
            x: (scroll.availableWidth-width)/2
            spacing: 20
            RowLayout {
                Layout.fillWidth: true; spacing: 20
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 4
                    RowLayout {
                        Layout.fillWidth: true; spacing: 14
                        Label { text: "Welcome back."; color: home.ink; font.pixelSize: home.width < 720 ? 26 : 32; font.weight: Font.DemiBold; font.letterSpacing: -.8 }
                        Item { Layout.fillWidth: true }
                        Inset.Button {
                            compact: true; objectName: "welcomeBack"; visible: home.host.welcomeReturnDocumentId > 0
                            text: "← Back"; Accessible.name: "Return to the previous window"
                            focusPolicy: Qt.StrongFocus; onClicked: home.goBack()
                        }
                    }
                    Label { text: "Start something new, pick up a local map, or continue a shared one."; color: home.muted; font.pixelSize: 13; wrapMode: Text.Wrap; Layout.fillWidth: true }
                }
            }
            Label { text: home.errorText; visible: text.length > 0; color: "#ed9e91"; wrapMode: Text.Wrap; Layout.fillWidth: true }

            GridLayout {
                id: sectionsGrid; objectName: "welcomeSectionsGrid"
                Layout.fillWidth: true
                columns: home.columns
                rowSpacing: 14; columnSpacing: 14

                Rectangle {
                    id: newSection; objectName: "welcomeSectionNewMap"
                    Layout.row: 0; Layout.column: 0; Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    color: home.surface; radius: 10; border.color: home.line
                    implicitHeight: newContent.implicitHeight + 28
                    ColumnLayout {
                        id: newContent; anchors.fill: parent; anchors.margins: 14; spacing: 9
                        Label { text: "New map"; color: home.ink; font.pixelSize: 16; font.weight: Font.DemiBold }
                        Label { text: "Choose a starting point"; color: home.muted; font.pixelSize: 11 }
                        Inset.Button {
                            highlighted: true
                            id: blankMap; objectName: "welcomeTemplateBlank"; text: "Blank map"
                            Layout.fillWidth: true; focusPolicy: Qt.StrongFocus; Accessible.name: "Create a blank map"
                            Keys.onPressed: function(event) { home.navigate(event, blankMap, "new") }
                            onActiveFocusChanged: if (activeFocus) home.ensureVisible(blankMap)
                            onClicked: home.createTemplate("blank")
                        }
                        Inset.Button {
                            id: clientTemplate; objectName: "welcomeTemplateClient"; text: "Client planner"
                            Layout.fillWidth: true; focusPolicy: Qt.StrongFocus; Accessible.name: "Create a client planner map with work hours and meeting agendas"
                            Keys.onPressed: function(event) { home.navigate(event, clientTemplate, "new") }
                            onActiveFocusChanged: if (activeFocus) home.ensureVisible(clientTemplate)
                            onClicked: home.createTemplate("client-planner")
                        }
                        Inset.Button {
                            id: meetingTemplate; objectName: "welcomeTemplateMeeting"; text: "Meeting agenda"
                            Layout.fillWidth: true; focusPolicy: Qt.StrongFocus; Accessible.name: "Create a meeting agenda map"
                            Keys.onPressed: function(event) { home.navigate(event, meetingTemplate, "new") }
                            onActiveFocusChanged: if (activeFocus) home.ensureVisible(meetingTemplate)
                            onClicked: home.createTemplate("meeting-agenda")
                        }
                    }
                }

                Rectangle {
                    id: localSection; objectName: "welcomeSectionLocalFiles"
                    Layout.row: home.columns === 1 ? 1 : 0
                    Layout.column: home.columns === 3 ? 1 : (home.columns === 2 ? 1 : 0)
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    color: home.surface; radius: 10; border.color: home.line
                    implicitHeight: localContent.implicitHeight + 28
                    ColumnLayout {
                        id: localContent; anchors.fill: parent; anchors.margins: 14; spacing: 7
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: "Local files"; color: home.ink; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Inset.Button {
                                compact: true
                                id: openFile; objectName: "welcomeOpenFile"; text: "Open file"
                                Accessible.name: "Open a local map file"; focusPolicy: Qt.StrongFocus
                                Keys.onPressed: function(event) { home.navigate(event, openFile, "local") }
                                onClicked: home.openDocument()
                            }
                        }
                        Label { text: home.maps.length ? "Most recently modified" : "Open a file to begin your local collection."; color: home.muted; font.pixelSize: 11; wrapMode: Text.Wrap; Layout.fillWidth: true }
                        Repeater {
                            id: localRows
                            model: home.maps.length
                            delegate: Inset.Button {
                                id: localRow
                                required property int index
                                readonly property var map: index < home.maps.length ? home.maps[index] : null
                                objectName: "welcomeLocalMap" + index
                                Layout.fillWidth: true; focusPolicy: Qt.StrongFocus; hoverEnabled: true
                                Accessible.name: map ? "Open " + map.name + (map.available ? ", modified " + map.modified : ", file unavailable, choose Open file to locate") : "Local map"
                                Keys.onPressed: function(event) { home.navigate(event, localRow, "local") }
                                onActiveFocusChanged: if (activeFocus) home.ensureVisible(localRow)
                                onClicked: if (map.available) home.openMap(map.path); else home.locateMissing(map.name)
                                implicitHeight: implicitContentHeight + topPadding + bottomPadding
                                horizontalPadding: 9; verticalPadding: 9
                                contentItem: ColumnLayout {
                                    spacing: 8
                                    Image {
                                        objectName: "welcomeMapPreview" + localRow.index
                                        Layout.fillWidth: true; Layout.preferredHeight: 148
                                        source: localRow.map.available ? localRow.map.thumbnail : ""
                                        asynchronous: true; cache: true; fillMode: Image.PreserveAspectFit; mipmap: true
                                        Rectangle { anchors.fill: parent; z: -1; radius: 5; color: home.thumbFill }
                                        Label {
                                            anchors.centerIn: parent
                                            visible: !localRow.map.available || parent.status === Image.Error
                                            text: localRow.map.available ? "Preview unavailable" : "File unavailable"
                                            color: home.muted; font.pixelSize: 10
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 2
                                        Label { objectName: "welcomeMapTitle" + localRow.index; Layout.fillWidth: true; text: localRow.map.name; textFormat: Text.PlainText; color: localRow.map.available ? home.ink : home.muted; font.pixelSize: 19; font.weight: Font.DemiBold; elide: Text.ElideRight }
                                        Label { Layout.fillWidth: true; text: localRow.map.available ? "Modified " + localRow.map.modified : "Unavailable · choose Open file to locate"; color: home.muted; font.pixelSize: 10; elide: Text.ElideRight }
                                    }
                                }
                            }
                        }
                    }
                }

                Rectangle {
                    id: sharedSection; objectName: "welcomeSectionSharedMaps"
                    Layout.row: home.columns === 3 ? 0 : (home.columns === 2 ? 1 : 2)
                    Layout.column: home.columns === 3 ? 2 : 0
                    Layout.columnSpan: home.columns === 2 ? 2 : 1
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    color: home.surface; radius: 10; border.color: home.line
                    implicitHeight: sharedContent.implicitHeight + 28
                    ColumnLayout {
                        id: sharedContent; anchors.fill: parent; anchors.margins: 14; spacing: 7
                        RowLayout {
                            Layout.fillWidth: true
                            Label { text: "Shared maps"; color: home.ink; font.pixelSize: 16; font.weight: Font.DemiBold }
                            Item { Layout.fillWidth: true }
                            Label { text: home.sharedMaps.length ? "Recently opened" : ""; color: home.muted; font.pixelSize: 10 }
                        }
                        Label {
                            objectName: "welcomeSharedSignedOut"
                            visible: !home.signedIn && !home.restoringLogin
                            text: "Sign in to open a shared map or accept an invitation."
                            color: home.muted; wrapMode: Text.Wrap; Layout.fillWidth: true
                        }
                        Label {
                            objectName: "welcomeSharedConnecting"
                            visible: home.restoringLogin
                            text: "Signing in to shared maps…"
                            color: home.muted; wrapMode: Text.Wrap; Layout.fillWidth: true
                        }
                        Label {
                            objectName: "welcomeSharedEmpty"
                            visible: home.signedIn && !home.sharedMaps.length && !home.newInvitations.length
                            text: home.signedIn && home.host.sharingCoordinator.pendingInvitations.length
                                ? "You can still accept invitations in Shared maps."
                                : home.unreadCount ? "You have new shared maps." : "Maps you open will appear here."
                            color: home.muted; wrapMode: Text.Wrap; Layout.fillWidth: true
                        }
                        Label {
                            objectName: "welcomeInvitationSummary"
                            visible: home.newInvitations.length > 0
                            text: home.invitationSummary
                            textFormat: Text.PlainText
                            color: home.ink; wrapMode: Text.Wrap; Layout.fillWidth: true
                            maximumLineCount: 3; elide: Text.ElideRight
                            Accessible.role: Accessible.AlertMessage
                        }
                        Inset.Button {
                            id: signInShared; objectName: "welcomeSharedSignIn"
                            text: !home.signedIn ? "Sign in"
                                : home.newInvitations.length ? (home.newInvitations.length === 1 ? "Review invitation" : "Review invitations")
                                : "All shared maps" + (home.unreadCount ? " (" + home.unreadCount + " new)" : "")
                            highlighted: home.newInvitations.length > 0
                            visible: !home.restoringLogin
                            Accessible.name: home.signedIn ? text : "Sign in to shared maps"
                            Accessible.description: home.invitationSummary
                            focusPolicy: Qt.StrongFocus
                            Keys.onPressed: function(event) { home.navigate(event, signInShared, "shared") }
                            onClicked: home.host.openShareDialog()
                        }
                        Repeater {
                            id: sharedRows
                            model: home.sharedMaps.length
                            delegate: Inset.Button {
                                id: sharedRow
                                required property int index
                                readonly property var map: home.sharedMaps[index]
                                objectName: "welcomeSharedMap" + index
                                Layout.fillWidth: true; focusPolicy: Qt.StrongFocus; hoverEnabled: true
                                enabled: home.signedIn
                                Accessible.name: "Open shared map " + map.name + (map.owner ? ", shared by " + map.owner : "")
                                Keys.onPressed: function(event) { home.navigate(event, sharedRow, "shared") }
                                onActiveFocusChanged: if (activeFocus) home.ensureVisible(sharedRow)
                                onClicked: home.openShared(map)
                                flat: true
                                implicitHeight: implicitContentHeight + topPadding + bottomPadding
                                horizontalPadding: 7; verticalPadding: 7
                                contentItem: RowLayout {
                                    spacing: 10
                                    ColumnLayout {
                                        Layout.fillWidth: true; spacing: 2
                                        Label { Layout.fillWidth: true; text: sharedRow.map.name; textFormat: Text.PlainText; color: home.ink; font.pixelSize: 12; elide: Text.ElideRight }
                                        Label {
                                            Layout.fillWidth: true
                                            text: (sharedRow.map.role === "owner" ? "Owner" : sharedRow.map.owner ? "From " + sharedRow.map.owner : "Shared map") + (sharedRow.map.role && sharedRow.map.role !== "owner" ? " · " + ShareStatus.roleLabel(sharedRow.map.role) : "") + " · " + new Date(sharedRow.map.lastOpenedUtc).toLocaleDateString()
                                            color: home.muted; font.pixelSize: 10; elide: Text.ElideRight
                                        }
                                    }
                                    Label { text: "Open ›"; color: home.muted; font.pixelSize: 10 }
                                }
                            }
                        }
                    }
                }
            }
            Label { text: "Tab to move between actions · Arrow keys within a section · Enter to open · " + (home.host.welcomeReturnDocumentId > 0 ? "Escape to go back" : "Escape to focus New map"); color: home.muted; font.pixelSize: 10; wrapMode: Text.Wrap; Layout.fillWidth: true }
            Item { Layout.preferredHeight: 10 }
        }
    }
}
