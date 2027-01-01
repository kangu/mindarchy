import QtQuick
import "inset" as Inset
import QtQuick.Controls
import QtQuick.Controls.impl as Impl
import QtQuick.Layouts
import QtQuick.Dialogs
import Mindarchy 1.0
import "ShareStatus.js" as ShareStatus

FocusScope {
    id: window
    objectName: "documentWorkspace"
    required property var hostWindow
    anchors.fill: parent
    implicitWidth: parent ? parent.width : 0
    implicitHeight: parent ? parent.height : 0
    readonly property bool welcomeVisible: hostWindow.welcomeVisible
    property var controller: engine
    readonly property bool integratedMacToolbar: hostWindow.integratedMacToolbar
    readonly property bool integratedWindowsToolbar: hostWindow.integratedWindowsToolbar
    readonly property bool integratedToolbar: hostWindow.integratedToolbar
    readonly property real windowsCaptionWidth: hostWindow.windowsCaptionWidth
    property alias desktopMenuSet: desktopMenus
    function hideWindowsMenu(restoreFocus) { hostWindow.hideWindowsMenu(restoreFocus) }
    function openDocumentMenu() { openDialog.open() }
    property int codingUpdateRootId: 0
    property int codingUpdateNodeId: 0
    property string codingUpdateTitle: ""
    function openCodingAgentDialog() { codingAgentDialog.open() }
    function showUpdateDialog() { updateDialog.open() }
    function showCodingSessionUpdate(rootId, nodeId, title) {
        codingUpdateRootId = rootId; codingUpdateNodeId = nodeId; codingUpdateTitle = title
        codingUpdateToast.open()
    }
    DesktopMenus {
        id: desktopMenus; host: window.hostWindow; controller: window.controller; shortcutsWindow: windowsShortcuts
        agentSettings: typeof handoffSettings !== "undefined" ? handoffSettings : null
        onHandoffSettingsRequested: window.openCodingAgentDialog()
        onCommandChosen: { window.hideWindowsMenu(true); applicationMenu.close() }
        onMenusClosed: Qt.callLater(function() { if (!desktopMenus.popupOpen && Qt.platform.os === "windows") window.hideWindowsMenu(false) })
    }
    KeyboardShortcuts { id: windowsShortcuts; controller: window.controller; transientParent: window.hostWindow }
    readonly property var documentTabs: hostWindow.documentTabs.length ? hostWindow.documentTabs : [{id: documentTabId, title: controller.documentName, edited: documentEdited}]
    property double documentTabId: 0
    readonly property bool canMergeWindows: hostWindow.canMergeWindows
    readonly property bool outlineVisible: hostWindow.outlineVisible && width >= 545
    readonly property bool inspectorVisible: hostWindow.inspectorVisible
    readonly property bool modalInteraction: shareDialog.visible || closeDialog.visible || dateDialog.visible || nodeTemplateDialog.visible || openDialog.visible || saveDialog.visible || imageDialog.visible || updateDialog.opened || hostWindow.packageUpdateOpen || quitPending
    readonly property bool modalTabBlocked: modalInteraction
    function commitForTabSwitch() { return !modalInteraction && commitEditor("") }
    function focusDocument() { canvas.forceActiveFocus() }
    function openShareDialog(library) {
        if (!commitEditor("")) return
        notes.commitNotes()
        shareDialog.mapTitle = share.currentMapTitle()
        shareDialog.openTab(library || welcomeVisible ? 1 : 0)
    }
    function startWelcomeMap() {
        // The workspace may just have been unhidden from Welcome. Wait one
        // layout turn so fit and root centering use its final canvas size.
        Qt.callLater(function() {
            if (canvas.width < 10 || canvas.height < 10) return
            canvas.fit()
            canvas.centerOnNode(1)
            canvas.beginEdit(1)
        })
    }
    signal closeApproved()
    signal closeCancelled()
    property string exportStatus: ""
    property bool exportFailed: false
    readonly property bool documentEdited: controller.edited ||
        (canvas.editing && editor.text !== editor.initialText) ||
        (notes.loadedId === controller.selectedId && notes.text !== notes.loadedNotes) || dateDialog.entryModified
    property bool allowClose: false
    property bool closeAfterSave: false
    property bool quitPending: false
    property bool forgetOnClose: false
    function recoveryDraft() {
        return {
            selectedId: controller.selectedId,
            editingId: canvas.editing ? canvas.editingId : -1,
            text: canvas.editing ? editor.text : "",
            cursor: canvas.editing ? editor.cursorPosition : 0,
            notesId: notes.loadedId, notes: notes.text,
            date: dateDialog.recoveryDraft(),
            outline: hostWindow.outlineVisible, inspector: hostWindow.inspectorVisible
        }
    }
    function restoreRecoveryDraft(state) {
        if (state.selectedId > 0) controller.select(state.selectedId)
        if (state.outline !== undefined) hostWindow.outlineVisible = state.outline
        if (state.inspector !== undefined) hostWindow.inspectorVisible = state.inspector
        if (state.editingId > 0) {
            canvas.beginEdit(state.editingId)
            editor.text = state.text
            editor.cursorPosition = Math.min(state.cursor, editor.length)
        }
        if (state.notesId === notes.loadedId) notes.text = state.notes
        if (state.date) dateDialog.restoreRecoveryDraft(state.date)
    }
    function prepareRecoveryQuit() {
        Qt.inputMethod.commit()
        quitPending = true
        window.enabled = false
    }
    function requestClose(forget, quitting) {
        if (quitPending) return
        quitPending = quitting
        forgetOnClose = forget
        if (!commitEditor("")) { cancelClose(); return }
        notes.commitNotes()
        if (controller.hasUnsavedChanges()) {
            if (typeof nativeCloseAvailable !== "undefined" && nativeCloseAvailable)
                controller.nativeCloseRequested()
            else closeDialog.open()
        } else approveClose()
    }
    function approveClose() {
        closeDialog.close()
        if (quitPending) {
            window.enabled = false
            controller.quitDecision(true)
        } else {
            controller.windowCloseApproved(forgetOnClose)
            allowClose = true
            Qt.callLater(function() { window.closeApproved() })
        }
    }
    function cancelClose() {
        closeDialog.close()
        if (quitPending) controller.quitDecision(false)
        quitPending = false
        forgetOnClose = false
        window.enabled = true
        closeCancelled()
    }
    function abortSessionQuit() {
        quitPending = false
        window.enabled = true
    }
    function completeSessionQuit() {
        allowClose = true
        window.closeApproved()
    }
    function saveDocument(closing) {
        if (!commitEditor("")) { if (closing) cancelClose(); return }
        notes.commitNotes()
        if (controller.documentPath().length > 0) {
            var saved = controller.save(controller.documentPath())
            if (closing) { if (saved) approveClose(); else cancelClose() }
        } else {
            closeAfterSave = closing
            if (typeof nativeCloseAvailable !== "undefined" && nativeCloseAvailable)
                controller.nativeSaveRequested()
            else saveDialog.open()
        }
    }
    function saveBeforeClosing() {
        closeDialog.close()
        saveDocument(true)
    }
    function finishSaveDialog(path) {
        var shouldClose = closeAfterSave
        closeAfterSave = false
        if (!path.length) { if (shouldClose) cancelClose(); return }
        var saved = controller.save(path)
        if (shouldClose) { if (saved) approveClose(); else cancelClose() }
    }
    readonly property color ink: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee")
    readonly property color muted: (ShellTheme.colors["#81939f"] || "#81939f")
    readonly property color accent: (ShellTheme.colors["#70d8c4"] || "#70d8c4")
    readonly property color danger: (ShellTheme.colors["#f08b83"] || "#f08b83")
    function localPath(url) {
        var s = decodeURIComponent(url.toString())
        if (s.indexOf("file://") === 0) s = s.substring(7)
        if (Qt.platform.os === "windows" && /^\/[A-Za-z]:/.test(s)) s = s.substring(1)
        return s
    }
    function commitEditor(next) {
        if (dateDialog.opened) return false
        if (!canvas.editing) return true
        if (editor.inputMethodComposing) return false
        // A rich-text editor serializes plain text as HTML even without user edits.
        if (editor.text === editor.initialText) canvas.endEdit()
        else if (!canvas.commitEditing(editor.text)) { editor.forceActiveFocus(); return false }
        canvas.forceActiveFocus()
        if (next === "child") controller.addChild()
        if (next === "sibling") controller.addSibling()
        return true
    }
    property bool useThemeLayouts: false
    function applyTheme(id) {
        if (!commitEditor("")) return false
        if (useThemeLayouts) {
            for (var i=0; i<controller.themes.length; ++i) {
                var theme = controller.themes[i]
                if (theme.id === id && theme.recipe.layout) {
                    var accepted = controller.applyThemeRecipe(id)
                    if (accepted) canvas.fit()
                    return accepted
                }
            }
        }
        controller.themeId = id
        return controller.themeId === id
    }

    component SmallButton: Inset.Button {
        compact: true
        font.pixelSize: 12
    }
    component IconButton: Inset.Button {
        id: iconButton
        required property string iconName
        implicitWidth: 36; implicitHeight: 36
        padding: 6; horizontalPadding: 6
        focusPolicy: Qt.StrongFocus
        flat: true
        Accessible.name: text
        ToolTip.visible: hovered || showFocusFeedback
        ToolTip.delay: hovered ? 500 : 0
        ToolTip.text: text
        icon.source: iconName.length ? "qrc:/qml/icons/" + iconName + ".svg" : ""
        icon.width: 19; icon.height: 19
        display: AbstractButton.IconOnly
    }
    component ZoomMenuItem: Inset.MenuItem {
        width: parent.width
        highlighted: hovered || activeFocus
    }
    component ToolbarPair: Rectangle {
        default property alias buttons: pair.data
        implicitWidth: pair.implicitWidth + 2; implicitHeight: pair.implicitHeight + 2
        radius: Inset.Style.radius; color: Inset.Style.surface; border.color: Inset.Style.line
        Row { id: pair; anchors.centerIn: parent; spacing: 1 }
        Rectangle { anchors.centerIn: parent; width: 1; height: 17; color: Inset.Style.line }
    }
    // Reachable from the keyboard (F6, then Left/Right or Tab) without taking
    // focus from the canvas on mouse clicks.
    component ToolbarButton: IconButton {
        focusPolicy: Qt.TabFocus
        showFocusFeedback: activeFocus && (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason)
        Keys.onRightPressed: { var next = nextItemInFocusChain(true); if (next) next.forceActiveFocus(Qt.TabFocusReason) }
        Keys.onLeftPressed: { var previous = nextItemInFocusChain(false); if (previous) previous.forceActiveFocus(Qt.BacktabFocusReason) }
        Keys.onEscapePressed: canvas.forceActiveFocus()
        implicitWidth: window.width < 800 ? 32 : 36
        implicitHeight: window.width < 800 ? 32 : 36
    }
    component MenuButton: ToolbarButton {
        id: trigger
        flat: false
        display: AbstractButton.TextBesideIcon
        readonly property bool narrow: window.width < 800
        rightPadding: narrow ? 21 : 27
        leftPadding: narrow ? 7 : 10
        spacing: narrow ? 5 : 7
        implicitWidth: narrow ? 83 : 98
        Impl.ColorImage {
            anchors.right: parent.right; anchors.rightMargin: trigger.narrow ? 5 : 9; anchors.verticalCenter: parent.verticalCenter
            sourceSize: Qt.size(15,15); color: trigger.labelColor
            rotation: trigger.checked ? -90 : 90
            source: "qrc:/qml/icons/chevron-right.svg"
        }
    }
    component MapOptionBar: Rectangle {
        id: bar
        required property var options
        required property string selectedValue
        property string optionPrefix: "map-option-"
        signal chosen(string value)
        Layout.fillWidth: true
        implicitHeight: 62
        radius: 10; color: Inset.Style.well; border.color: Inset.Style.line
        RowLayout {
            anchors.fill: parent; anchors.margins: 3; spacing: 3
            Repeater {
                id: mapOptions
                model: bar.options
                delegate: IconButton {
                    id: optionButton
                    required property var modelData
                    required property int index
                    objectName: bar.optionPrefix + modelData.value
                    Layout.fillWidth: true; Layout.fillHeight: true
                    Layout.preferredWidth: 0
                    iconName: ""; text: modelData.label
                    horizontalPadding: 1; verticalPadding: 3
                    checked: bar.selectedValue === modelData.value
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: checked
                    onClicked: bar.chosen(modelData.value)
                    Keys.onLeftPressed: { if(index>0) { mapOptions.itemAt(index-1).forceActiveFocus(); bar.chosen(bar.options[index-1].value) } }
                    Keys.onRightPressed: { if(index+1<bar.options.length) { mapOptions.itemAt(index+1).forceActiveFocus(); bar.chosen(bar.options[index+1].value) } }
                    contentItem: ColumnLayout {
                        spacing: 3
                        Image {
                            Layout.alignment: Qt.AlignHCenter
                            source: "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="' + optionButton.labelColor + '" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"><path d="' + optionButton.modelData.path + '"/></svg>')
                            sourceSize: Qt.size(20,20)
                        }
                        Text {
                            objectName: optionButton.objectName + "-label"
                            Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter
                            text: optionButton.modelData.value.charAt(0).toUpperCase() + optionButton.modelData.value.slice(1)
                            color: optionButton.labelColor; elide: Text.ElideRight
                            font.family: Inset.Style.family; font.pixelSize: 12
                            font.weight: optionButton.checked ? Font.DemiBold : Font.Medium
                        }
                    }
                }
            }
        }
    }
    component Caption: Label { color: Inset.Style.muted; font.family: Inset.Style.family; font.pixelSize: 11; font.letterSpacing: 1.3; font.bold: true }
    component Rule: Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: (ShellTheme.colors["#2a3943"] || "#2a3943") }

    property bool searchOpen: false
    property int searchIndex: -1
    property string searchQuery: ""
    readonly property var searchResults: { controller.outline; return controller.searchNodes(window.searchQuery) }
    onSearchResultsChanged: { if (searchIndex >= searchResults.length) searchIndex = -1 }
    function openSearch() {
        if (!window.commitEditor("")) return
        searchOpen = true
        searchField.forceActiveFocus(); searchField.selectAll()
    }
    Timer {
        id: searchDelay; interval: 300
        onTriggered: {
            if (!window.searchOpen) return
            window.searchQuery=searchField.text
            window.searchIndex=-1
            window.nextSearchResult()
        }
    }
    function nextSearchResult() {
        searchDelay.stop()
        if (searchQuery !== searchField.text) { searchQuery=searchField.text; searchIndex=-1 }
        if (!searchResults.length) { canvas.clearSearchHighlight(); return }
        searchIndex = (searchIndex + 1) % searchResults.length
        canvas.focusSearchResult(searchResults[searchIndex], searchQuery)
        searchField.forceActiveFocus()
    }
    Shortcut { enabled: window.visible && window.enabled && (typeof sharedWindowManaged === "undefined" || !sharedWindowManaged); sequences: [StandardKey.Close]; onActivated: window.requestClose(true, false) }
    Shortcut { enabled: window.visible && window.enabled && (typeof sharedWindowManaged === "undefined" || !sharedWindowManaged); sequences: [StandardKey.New]; onActivated: controller.newDocumentRequested() }
    Shortcut { enabled: window.visible && window.enabled; sequences: [StandardKey.Find]; onActivated: window.openSearch() }
    Shortcut { objectName: "focusToolbarShortcut"; enabled: window.visible && window.enabled && !window.modalInteraction; sequences: ["F6"]; onActivated: fileButton.forceActiveFocus(Qt.TabFocusReason) }
    Shortcut { enabled: window.visible && window.enabled; sequences: [StandardKey.Quit]; onActivated: controller.quitRequested() }
    Shortcut { enabled: window.visible && window.enabled; sequences: [StandardKey.Open]; onActivated: openDialog.open() }
    Shortcut { enabled: window.visible && window.enabled; sequences: [StandardKey.Save]; onActivated: window.saveDocument(false) }
    Shortcut { sequences: [StandardKey.Undo]; enabled: window.visible && window.enabled && !window.modalInteraction && !editor.activeFocus && !notes.activeFocus && !resourcePanel.editingResource; onActivated: controller.undo() }
    Shortcut { sequences: [StandardKey.Redo]; enabled: window.visible && window.enabled && !window.modalInteraction && !editor.activeFocus && !notes.activeFocus && !resourcePanel.editingResource; onActivated: controller.redo() }

    DateEntryDialog { id: dateDialog; controller: window.controller; canvas: canvas; parent: window.hostWindow.Overlay.overlay }

    CodingAgentDialog {
        id: codingAgentDialog; parent: window.hostWindow.Overlay.overlay; settings: typeof handoffSettings !== "undefined" ? handoffSettings : null
        width: Math.min(520, window.width - 40); anchors.centerIn: parent
    }
    UpdateDialog {
        id: updateDialog; parent: window.hostWindow.Overlay.overlay
        width: Math.min(640, window.width - 40); anchors.centerIn: parent
    }

    Popup {
        id: codingUpdateToast; objectName: "codingSessionUpdateToast"
        parent: window.hostWindow.Overlay.overlay
        x: Math.max(12, parent.width - width - 20); y: 18
        width: Math.min(420, parent.width - 24); padding: 14
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        background: Inset.Surface {}
        contentItem: RowLayout {
            spacing: 12
            Label { Layout.fillWidth: true; elide: Text.ElideRight; text: "Coding update · " + window.codingUpdateTitle }
            Inset.Button {
                text: "Show update"
                onClicked: { canvas.revealNode(window.codingUpdateNodeId || window.codingUpdateRootId); codingUpdateToast.close() }
            }
            Inset.ToolButton { objectName: "dismissCodingUpdate"; text: "×"; onClicked: codingUpdateToast.close() }
        }
        Timer { interval: 12000; running: codingUpdateToast.opened; onTriggered: codingUpdateToast.close() }
    }

    Dialog {
        id: closeDialog; objectName: "closeConfirmation"
        parent: window.hostWindow.Overlay.overlay
        modal: true; closePolicy: Popup.NoAutoClose
        Shortcut { sequence: "Escape"; enabled: window.visible && window.enabled && closeDialog.opened; onActivated: window.cancelClose() }
        width: Math.min(480, window.width - 40)
        x: (parent.width-width)/2; y: (parent.height-height)/2
        title: "Save changes before closing?"
        header: null
        padding: 24
        background: Inset.Surface {}
        contentItem: ColumnLayout {
            spacing: 24
            RowLayout {
                spacing: 16
                Image { source: "qrc:/assets/icons/mindarchy-64.png"; Layout.preferredWidth: 52; Layout.preferredHeight: 52 }
                ColumnLayout {
                    spacing: 5
                    Label {
                        Layout.fillWidth: true; text: closeDialog.title; wrapMode: Text.WordWrap
                        font.family: Inset.Style.family; font.pixelSize: 19; font.weight: Font.DemiBold; color: Inset.Style.ink
                    }
                    Label {
                        text: "Your changes will be lost if you don’t save them."; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        font.family: Inset.Style.family; font.pixelSize: 14; color: Inset.Style.muted
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true; spacing: 8
                Inset.Button { objectName: "closeDiscard"; text: "Discard"; flat: true; destructive: true; onClicked: window.approveClose() }
                Item { Layout.fillWidth: true }
                Inset.Button { objectName: "closeCancel"; text: "Cancel"; Layout.preferredWidth: 88; onClicked: window.cancelClose() }
                Inset.Button { objectName: "closeSave"; text: "Save"; Layout.preferredWidth: 88; highlighted: true; onClicked: window.saveBeforeClosing() }
            }
        }
    }

    FileDialog {
        id: openDialog; title: "Open Mindarchy document"; nameFilters: ["Mindmap documents (*.omm *.json)", "Open Mindmap (*.omm)", "Legacy JSON (*.json)"]
        onAccepted: { if (!window.commitEditor("")) return; controller.requestOpenDocument(window.localPath(selectedFile)); canvas.forceActiveFocus() }
    }
    FileDialog {
        id: saveDialog; title: "Save Mindarchy document"; fileMode: FileDialog.SaveFile
        nameFilters: ["Open Mindmap (*.omm)"]; defaultSuffix: "omm"
        onAccepted: window.finishSaveDialog(window.localPath(selectedFile))
        onRejected: window.finishSaveDialog("")
    }
    FileDialog {
        id: imageDialog; objectName: "exportImageDialog"; title: "Export map as PNG"; fileMode: FileDialog.SaveFile
        nameFilters: ["PNG image (*.png)"]; defaultSuffix: "png"
        onAccepted: { if (!window.commitEditor("")) return; canvas.exportPng(window.localPath(selectedFile)) }
    }

    ShareDialog {
        id: shareDialog
        parent: Overlay.overlay
        libraryOnly: window.welcomeVisible
        onClosed: if (!window.welcomeVisible) canvas.forceActiveFocus()
    }

    ColumnLayout {
        anchors.fill: parent; spacing: 0
        Rectangle {
            objectName: "mainToolbar"
            Layout.fillWidth: true; implicitHeight: 60
            color: ShellTheme.colors["#19242d"] || "#19242d"
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Inset.Style.line }
            MouseArea {
                objectName: "headerDragArea"
                anchors.fill: parent
                anchors.leftMargin: window.integratedMacToolbar && window.hostWindow.visibility !== Window.FullScreen ? 96 : 0
                anchors.rightMargin: window.windowsCaptionWidth
                enabled: window.integratedToolbar
                acceptedButtons: Qt.LeftButton
                onPressed: window.hostWindow.startSystemMove()
                onDoubleClicked: window.hostWindow.visibility === Window.Maximized ? window.hostWindow.showNormal() : window.hostWindow.showMaximized()
            }
            Row {
                objectName: "windowControls"
                anchors.right: parent.right
                height: parent.height
                visible: window.windowsCaptionWidth > 0
                Repeater {
                    model: 3
                    Button {
                        required property int index
                        objectName: ["minimizeWindow", "maximizeWindow", "closeWindow"][index]
                        focusPolicy: Qt.NoFocus
                        width: 46; height: 60
                        hoverEnabled: true
                        text: index === 0 ? "Minimize" : index === 1
                            ? (window.hostWindow.visibility === Window.Maximized ? "Restore" : "Maximize") : "Close"
                        background: Rectangle {
                            color: parent.down ? (parent.index === 2 ? "#b3261e" : (ShellTheme.colors["#35505a"] || "#455560"))
                                : parent.hovered ? (parent.index === 2 ? "#c42b1c" : (ShellTheme.colors["#2a3d48"] || "#344650")) : "transparent"
                        }
                        contentItem: Text {
                            text: parent.index === 0 ? "\ue921" : parent.index === 1
                                ? (window.hostWindow.visibility === Window.Maximized ? "\ue923" : "\ue922") : "\ue8bb"
                            font.family: "Segoe MDL2 Assets"; font.pixelSize: 11
                            color: parent.index === 2 && parent.hovered ? "white" : window.ink
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                        ToolTip.visible: hovered
                        ToolTip.text: text
                        onClicked: {
                            if (index === 0) window.hostWindow.showMinimized()
                            else if (index === 1) {
                                if (window.hostWindow.visibility === Window.Maximized) window.hostWindow.showNormal()
                                else window.hostWindow.showMaximized()
                            } else window.hostWindow.close()
                        }
                    }
                }
            }
                        ToolbarButton {
                            id: applicationMenuButton; objectName: "applicationMenuButton"
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                            ToolTip.visible: hovered && !applicationMenu.visible
                            visible: Qt.platform.os === "linux"; iconName: "menu"; text: "Application menu"
                            checked: applicationMenu.visible
                            onClicked: applicationMenu.visible ? applicationMenu.close() : applicationMenu.open()
                            Inset.Menu {
                                id: applicationMenu; objectName: "applicationMenu"
                                y: applicationMenuButton.height+4; x: applicationMenuButton.width-width
                                implicitWidth: 190
                                Component.onCompleted: {
                                    if (Qt.platform.os !== "linux") return
                                    applicationMenu.addMenu(desktopMenus.fileMenu)
                                    applicationMenu.addMenu(desktopMenus.windowMenu)
                                    applicationMenu.addMenu(desktopMenus.helpMenu)
                                }
                            }
                        }
            OmarchyUpdateButton {
                id: toolbarUpdate
                objectName: "toolbarUpdate"
                host: window.hostWindow
                visible: !window.outlineVisible && host.packageUpdate.length > 0
                iconOnly: window.width < 1120
                anchors.right: applicationMenuButton.left
                anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
            }
            Flickable {
                id: toolbarViewport; objectName: "toolbarViewport"
                anchors.fill: parent
                anchors.leftMargin: window.integratedMacToolbar && window.hostWindow.visibility !== Window.FullScreen ? 96 : 12
                anchors.rightMargin: 12 + window.windowsCaptionWidth + (applicationMenuButton.visible ? applicationMenuButton.width + 8 : 0) + (toolbarUpdate.visible ? toolbarUpdate.width + 6 : 0)
                interactive: contentWidth > width
                contentWidth: toolbarRow.width; contentHeight: height; clip: true
                flickableDirection: Flickable.HorizontalFlick
                Item {
                    id: toolbarRow
                    readonly property real groupGap: 12
                    width: Math.max(toolbarViewport.width, documentActions.width + editingActions.width + panelActions.width + groupGap * 2)
                    height: parent.height
                    RowLayout {
                        id: documentActions; objectName: "documentActions"
                        anchors.left: parent.left; height: parent.height
                        width: implicitWidth; spacing: window.width < 800 ? 4 : 6
                        Item {
                            id: documentTitleArea
                            // Compact name between 860 and 1100 px so the document stays identifiable.
                            visible: window.width >= 860
                            readonly property real maxNameWidth: window.width >= 1100 ? 180 : 110
                            readonly property bool canReveal: { controller.documentName; return window.integratedMacToolbar && controller.documentPath().length > 0 }
                            implicitWidth: Math.min(maxNameWidth, documentNameLabel.implicitWidth) + 20
                            implicitHeight: documentNameLabel.implicitHeight + documentEditedLabel.implicitHeight + 2
                            property real editedProgress: window.documentEdited ? 1 : 0
                            Behavior on editedProgress { NumberAnimation { duration: 240; easing.type: Easing.InOutCubic } }
                            Layout.leftMargin: 6; Layout.rightMargin: 12
                            Image {
                                source: "qrc:/qml/icons/folder-open.svg"
                                width: 16; height: 16
                                y: documentNameLabel.y + (documentNameLabel.height-height)/2
                                opacity: titleMouse.containsMouse && documentTitleArea.canReveal ? 1 : 0
                                Behavior on opacity { NumberAnimation { duration: 140 } }
                            }
                            Item {
                                id: documentTitleColumn
                                width: parent.width; height: parent.height
                            Label { id: documentNameLabel; objectName: "documentNameLabel"; text: controller.documentName; textFormat: Text.PlainText; width: Math.min(documentTitleArea.maxNameWidth, implicitWidth); elide: Text.ElideRight; font.pixelSize: window.width >= 1100 ? 16 : 14; font.bold: true; color: window.ink
                                x: titleMouse.containsMouse && documentTitleArea.canReveal ? 20 : 0
                                Behavior on x { NumberAnimation { duration: 140; easing.type: Easing.OutCubic } }
                                y: (parent.height-height)/2 - documentTitleArea.editedProgress*(documentEditedLabel.height+2)/2
                            }
                            Label {
                                id: documentEditedLabel; objectName: "documentEditedLabel"
                                y: documentNameLabel.y + documentNameLabel.height + 2
                                opacity: documentTitleArea.editedProgress; visible: opacity > 0
                                text: "Edited"; color: window.muted; font.pixelSize: 10
                            }
                            }
                            MouseArea {
                                id: titleMouse; objectName: "documentTitleMouse"
                                anchors.fill: parent; hoverEnabled: true
                                enabled: documentTitleArea.canReveal
                                acceptedButtons: Qt.RightButton
                                onClicked: function(mouse) {
                                    var point = mapToItem(null, mouse.x, mouse.y)
                                    controller.nativeFolderMenuRequested(point.x, point.y)
                                }
                            }
                        }
                        MenuButton {
                            id: fileButton; objectName: "fileMenuButton"
                            iconName: "files"; text: "File"
                            Accessible.name: "File menu"
                            ToolTip.text: "New, open, recent maps, save and export"
                            checked: fileMenu.visible
                            onClicked: fileMenu.visible ? fileMenu.close() : fileMenu.open()
                            Keys.onDownPressed: fileMenu.open()
                            Keys.onReturnPressed: fileMenu.open()
                            Inset.Menu {
                                id: fileMenu; objectName: "fileActionsMenu"
                                y: fileButton.height + 8; x: 0; width: 252
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                                onOpened: { currentIndex = 0; fileNew.forceActiveFocus() }
                                Inset.MenuItem {
                                    id: fileNew; objectName: "newDocumentButton"
                                    hint: (window.integratedMacToolbar ? "⌘+" : "Ctrl+") + "N"
                                    text: "New map"; icon.source: "qrc:/qml/icons/file-plus-2.svg"; icon.color: window.ink
                                    onTriggered: { fileMenu.close(); if (window.commitEditor("")) controller.newDocumentRequested() }
                                }
                                Inset.MenuItem {
                                    objectName: "openDocumentButton"
                                    hint: (window.integratedMacToolbar ? "⌘+" : "Ctrl+") + "O"
                                    text: "Open map…"; icon.source: "qrc:/qml/icons/folder-open.svg"; icon.color: window.ink
                                    onTriggered: { fileMenu.close(); openDialog.open() }
                                }
                                RecentMenu {
                                    objectName: "toolbarRecentMenu"
                                    controller: window.controller
                                    actionPrefix: "toolbar"
                                    onChosen: function(path) {
                                        fileMenu.close()
                                        if (!window.commitEditor("")) return
                                        notes.commitNotes()
                                        window.controller.requestOpenDocument(path)
                                    }
                                    onCleared: { fileMenu.close(); window.hostWindow.refreshWelcome() }
                                }
                                Inset.Separator {}
                                Inset.MenuItem {
                                    objectName: "saveDocumentButton"
                                    hint: (window.integratedMacToolbar ? "⌘+" : "Ctrl+") + "S"
                                    text: "Save map"; icon.source: "qrc:/qml/icons/save.svg"; icon.color: window.ink
                                    onTriggered: { fileMenu.close(); window.saveDocument(false) }
                                }
                                Inset.MenuItem {
                                    objectName: "exportDocumentButton"
                                    text: "Export map as PNG…"; icon.source: "qrc:/qml/icons/image-down.svg"; icon.color: window.ink
                                    onTriggered: { fileMenu.close(); if (window.commitEditor("")) imageDialog.open() }
                                }
                                Inset.Separator {}
                                Inset.MenuItem {
                                    id: fileQuit; objectName: "quitMindarchyButton"
                                    hint: (window.integratedMacToolbar ? "⌘+" : "Ctrl+") + "Q"
                                    text: Qt.platform.os === "windows" ? "Exit Mindarchy" : "Quit Mindarchy"; icon.source: "qrc:/qml/icons/log-out.svg"; icon.color: window.ink
                                    onTriggered: { fileMenu.close(); if (window.commitEditor("")) controller.quitRequested() }
                                }
                            }
                        }
                        MenuButton {
                            id: addMenuButton; objectName: "addMenuButton"
                            enabled: !controller.viewOnly
                            iconName: "plus"; text: "Add"
                            Accessible.name: "Add menu"
                            ToolTip.text: "New child, template or sibling nodes"
                            checked: addMenu.visible
                            onClicked: addMenu.visible ? addMenu.close() : addMenu.open()
                            Keys.onDownPressed: addMenu.open()
                            Keys.onReturnPressed: addMenu.open()
                            Inset.Menu {
                                id: addMenu; objectName: "addActionsMenu"
                                y: addMenuButton.height + 8; x: 0; width: 252
                                closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                                onOpened: { currentIndex = 0; addChildItem.forceActiveFocus() }
                                Inset.MenuItem {
                                    id: addChildItem; objectName: "addChildButton"
                                    text: "Add child"; hint: "Tab"; icon.source: "qrc:/qml/icons/corner-down-right.svg"; icon.color: window.ink
                                    onTriggered: { addMenu.close(); if (!window.commitEditor("")) return; canvas.forceActiveFocus(); controller.addChild() }
                                }
                                Inset.MenuItem {
                                    id: nodeTemplatesItem; objectName: "nodeTemplatesButton"
                                    text: "Add node template"; icon.source: "qrc:/qml/icons/calendar-week.svg"; icon.color: window.ink
                                    enabled: controller.selection.length === 1
                                    onTriggered: { addMenu.close(); if (!window.commitEditor("")) return;
                                        nodeTemplateDialog.open() }
                                }
                                Inset.MenuItem {
                                    objectName: "addSiblingButton"
                                    text: "Add sibling"; hint: window.integratedMacToolbar ? "Return" : "Enter"; icon.source: "qrc:/qml/icons/list-plus.svg"; icon.color: window.ink
                                    onTriggered: { addMenu.close(); if (!window.commitEditor("")) return; canvas.forceActiveFocus(); controller.addSibling() }
                                }
                            }
                            NodeTemplateDialog {
                                id: nodeTemplateDialog
                                controller: window.controller
                            }
                        }
                        ToolbarButton {
                            id: shareButton; objectName: "shareButton"
                            iconName: "share"
                            readonly property bool linked: shareDialog.sharingActive
                            readonly property string sync: linked ? ShareStatus.summary(share.signedIn, share.shareStatus, controller.viewOnly) : ""
                            readonly property int unreadCount: shareDialog.unreadCount
                            readonly property bool showText: window.width >= 1100 || (linked && (controller.viewOnly || window.width >= 860))
                            implicitWidth: showText ? Math.max(84, implicitContentWidth + 26) : window.width < 800 ? 32 : 36
                            implicitHeight: window.width < 800 ? 32 : 36
                            display: showText ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
                            text: linked ? sync : "Share"
                            readonly property string description: (linked ? "Sharing · " + ShareStatus.detail(share.signedIn, share.shareStatus, controller.viewOnly) : "Share map")
                                + (unreadCount ? " · " + unreadCount + " new" : "")
                            Accessible.name: description
                            ToolTip.text: description
                            checked: shareDialog.visible || linked
                            onClicked: window.openShareDialog(false)
                            Rectangle {
                                objectName: "shareNotificationBadge"
                                visible: shareButton.unreadCount > 0
                                width: Math.max(18, notificationCount.implicitWidth + 8)
                                height: 18
                                radius: 8
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.rightMargin: -3
                                anchors.topMargin: -3
                                color: "#e16c62"
                                border.color: ShellTheme.colors["#19242d"] || "#19242d"
                                border.width: 1
                                Text {
                                    id: notificationCount
                                    anchors.centerIn: parent
                                    text: typeof share !== "undefined" && share
                                        ? (share.unreadSharedMaps.length > 9 ? "9+" : share.unreadSharedMaps.length) : ""
                                    color: "white"
                                    font.pixelSize: 10
                                    font.bold: true
                                }
                                MouseArea {
                                    objectName: "shareNotificationBadgeArea"
                                    anchors.fill: parent; anchors.margins: -4
                                    cursorShape: Qt.PointingHandCursor
                                    Accessible.role: Accessible.Button
                                    Accessible.name: "Show maps shared with you"
                                    onClicked: window.openShareDialog(true)
                                }
                            }
                        }
                    }
                    RowLayout {
                        id: editingActions; objectName: "editingActions"
                        // Center in the window, including the macOS traffic-light
                        // inset, then clamp between the fixed outer groups.
                        x: Math.max(documentActions.width + toolbarRow.groupGap,
                            Math.min((window.width - width) / 2 - toolbarViewport.x,
                                panelActions.x - width - toolbarRow.groupGap))
                        height: parent.height; width: implicitWidth; spacing: window.width < 800 ? 4 : 6
                        ToolbarPair {
                            objectName: "historyActions"
                            enabled: !controller.viewOnly
                            ToolbarButton { iconName: "undo-2"; text: "Undo"; enabled: controller.canUndo; onClicked: { if (!window.commitEditor("")) return; controller.undo() } }
                            ToolbarButton { iconName: "redo-2"; text: "Redo"; enabled: controller.canRedo; onClicked: { if (!window.commitEditor("")) return; controller.redo() } }
                        }
                        ToolbarButton {
                            objectName: "foldBranch"
                            iconName: controller.selectedFolded ? "unfold-vertical" : "fold-vertical"
                            enabled: controller.selection.length > 0
                            text: controller.selectedFolded ? "Expand branch" : "Fold branch"
                            onClicked: { if (!window.commitEditor("")) return; controller.toggleFold() }
                        }
                    }
                    RowLayout {
                        id: panelActions; objectName: "panelActions"
                        anchors.right: parent.right; height: parent.height
                        width: implicitWidth; spacing: window.width < 800 ? 4 : 6
                        ToolbarButton { objectName: "searchButton"; iconName: "search"; text: "Search mind map"; checked: window.searchOpen; onClicked: window.openSearch() }
                        RowLayout {
                            visible: window.searchOpen; spacing: 4
                            TextField {
                                id: searchField; objectName: "mindmapSearchField"
                                Layout.preferredWidth: 180; placeholderText: "Search mind map…"; selectByMouse: true
                                Accessible.name: "Search mind map"
                                onTextChanged: { window.searchIndex=-1; canvas.clearSearchHighlight(); searchFlash.stop(); searchHighlight.opacity=0; searchDelay.restart() }
                                onAccepted: window.nextSearchResult()
                                Keys.onEscapePressed: { window.searchOpen=false; searchDelay.stop(); canvas.clearSearchHighlight(); searchFlash.stop(); searchHighlight.opacity=0; canvas.forceActiveFocus() }
                            }
                            Label { objectName: "searchResultCount"; text: searchField.text.trim().length ? (window.searchResults.length ? (window.searchIndex+1) + " / " + window.searchResults.length : "No matches") : ""; color: window.muted }
                            Inset.ToolButton { text: "×"; Accessible.name: "Close search"; focusPolicy: Qt.NoFocus
                                onClicked: { window.searchOpen=false; searchDelay.stop(); canvas.clearSearchHighlight(); searchFlash.stop(); searchHighlight.opacity=0; canvas.forceActiveFocus() } }
                        }
                        RowLayout {
                            id: zoomControls; objectName: "zoomControls"; spacing: 0
                            MenuButton {
                                id: zoomButton; objectName: "zoomPercentage"
                                iconName: ""; Layout.preferredWidth: 78; font.pixelSize: 13
                                text: (canvas.zoom * 100).toFixed(canvas.zoom < .1 ? 2 : 0) + "%"
                                Accessible.name: "Zoom options, " + text
                                checked: zoomMenu.visible
                                ToolTip.visible: hovered && !zoomMenu.visible
                                ToolTip.text: "Zoom options"
                                onClicked: zoomMenu.visible ? zoomMenu.close() : zoomMenu.open()
                                Popup {
                                    id: zoomMenu; objectName: "zoomMenu"
                                    focus: true
                                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
                                    onOpened: zoomInItem.forceActiveFocus()
                                    y: zoomButton.height + 4; x: zoomButton.width - width
                                    width: 228; padding: 6
                                    background: Inset.Surface {}
                                    contentItem: Column {
                                        ZoomMenuItem { id: zoomInItem; objectName: "zoomInAction"; text: "Zoom In"; hint: "+"; icon.source: "qrc:/qml/icons/zoom-in.svg"; onClicked: canvas.zoomIn(); KeyNavigation.down: zoomOutItem; KeyNavigation.up: zoomFitItem }
                                        ZoomMenuItem { id: zoomOutItem; objectName: "zoomOutAction"; text: "Zoom Out"; hint: "−"; icon.source: "qrc:/qml/icons/zoom-out.svg"; onClicked: canvas.zoomOut(); KeyNavigation.down: zoomActualItem; KeyNavigation.up: zoomInItem }
                                        Inset.Separator { width: parent.width }
                                        ZoomMenuItem { id: zoomActualItem; objectName: "zoomActualSizeAction"; text: "Actual Size (100%)"; icon.source: "qrc:/qml/icons/scan.svg"; onClicked: { canvas.resetZoom(); zoomMenu.close() } KeyNavigation.down: zoomFitItem; KeyNavigation.up: zoomOutItem }
                                        ZoomMenuItem { id: zoomFitItem; objectName: "zoomFitAction"; text: "Fit Map"; hint: controller.selectedId > 0 ? "" : "0"; icon.source: "qrc:/qml/icons/maximize.svg"; onClicked: { canvas.fit(); zoomMenu.close() } KeyNavigation.down: zoomInItem; KeyNavigation.up: zoomActualItem }
                                    }
                                }
                            }
                        }
                        Rectangle { implicitWidth: 1; implicitHeight: 24; color: (ShellTheme.colors["#34434c"] || "#34434c"); Layout.leftMargin: 4; Layout.rightMargin: 4 }
                        ToolbarPair {
                            ToolbarButton {
                                objectName: "outlineToggle"; iconName: "panel-left"; checkable: true; checked: window.outlineVisible
                                enabled: window.width >= 545
                                text: enabled ? "Toggle outline" : "Outline needs a wider window"
                                onClicked: window.hostWindow.outlineVisible = !window.hostWindow.outlineVisible
                            }
                            ToolbarButton { iconName: "panel-right"; text: "Toggle inspector"; checkable: true; checked: window.inspectorVisible; onClicked: window.hostWindow.inspectorVisible = !window.hostWindow.inspectorVisible }
                        }

                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true; Layout.fillHeight: true; spacing: 0
            Rectangle {
                objectName: "outlineSidebar"; visible: window.outlineVisible; Layout.minimumWidth: 224; Layout.maximumWidth: 224; Layout.preferredWidth: 224; Layout.fillHeight: true; color: (ShellTheme.colors["#17232c"] || "#17232c")
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 16; spacing: 14
                    RowLayout { Layout.fillWidth: true; Caption { text: "DOCUMENT" }
                Item { Layout.fillWidth: true }
                Label { text: controller.nodeCount; color: window.muted; font.pixelSize: 11 } }
                    Label { text: "Branch outline"; color: window.ink; font.pixelSize: 16; font.bold: true }
                    ListView {
                        id: outline; objectName: "outlineList"; Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                        model: controller.outline; spacing: 3
                        ScrollBar.vertical: ScrollBar {}
                        // Keyboard: Up/Down select, Left/Right fold or expand, Return edits on the canvas.
                        activeFocusOnTab: true
                        keyNavigationEnabled: false
                        Accessible.role: Accessible.Tree; Accessible.name: "Branch outline"
                        function selectedIndex() {
                            for (var i = 0; i < count; ++i) if (model[i].id === controller.selectedId) return i
                            return -1
                        }
                        function step(delta) {
                            if (!count || !window.commitEditor("")) return
                            var next = Math.max(0, Math.min(count - 1, selectedIndex() + delta))
                            controller.select(model[next].id)
                            positionViewAtIndex(next, ListView.Contain)
                        }
                        Keys.onUpPressed: step(-1)
                        Keys.onDownPressed: step(1)
                        Keys.onLeftPressed: { var i = selectedIndex(); if (i >= 0 && model[i].hasChildren && !model[i].folded && window.commitEditor("")) controller.toggleFold() }
                        Keys.onRightPressed: { var i = selectedIndex(); if (i >= 0 && model[i].folded && window.commitEditor("")) controller.toggleFold() }
                        Keys.onReturnPressed: { if (controller.selectedId > 0) canvas.beginEdit(controller.selectedId) }
                        Keys.onEscapePressed: canvas.forceActiveFocus()
                        Rectangle {
                            anchors.fill: parent; color: "transparent"; radius: 5; z: 10
                            visible: outline.activeFocus; border.color: window.accent
                        }
                        delegate: Rectangle {
                            required property var modelData
                            width: outline.width; height: 32; radius: 5
                            Accessible.role: Accessible.TreeItem
                            Accessible.name: modelData.text + (modelData.folded ? ", folded" : "") + (controller.selectedId === modelData.id ? ", selected" : "")
                            color: controller.selectedId === modelData.id ? (ShellTheme.colors["#29463f"] || "#29463f") : rowMouse.containsMouse ? (ShellTheme.colors["#22323d"] || "#22323d") : "transparent"
                            Label { anchors.left: parent.left; anchors.leftMargin: 8 + Math.min(modelData.depth, 7) * 10; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; text: (modelData.folded ? "▸ " : "· ") + modelData.text; textFormat: Text.PlainText; elide: Text.ElideRight; color: controller.selectedId === modelData.id ? window.accent : (ShellTheme.colors["#a5b5bf"] || "#a5b5bf"); font.pixelSize: 12 }
                            MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: function(mouse) { if (!window.commitEditor("")) return; controller.select(modelData.id, !!(mouse.modifiers & Qt.ShiftModifier)); canvas.forceActiveFocus() }
                onDoubleClicked: canvas.beginEdit(modelData.id) }
                        }
                    }
                    OmarchyUpdateButton { objectName: "outlineUpdate"; host: window.hostWindow; Layout.fillWidth: true }
                    Rule {}
                    Label { text: "Tab to grow a branch.\nReturn to add a sibling."; color: window.muted; font.pixelSize: 11; lineHeight: 1.5 }
                }
            }
            Rectangle { visible: window.outlineVisible; Layout.preferredWidth: 1; Layout.fillHeight: true; color: (ShellTheme.colors["#2a3943"] || "#2a3943") }
            Item {
                id: centerColumn; objectName: "centerWorkspace"
                Layout.fillWidth: true; Layout.fillHeight: true; Layout.minimumWidth: 320
                DocumentTabStrip {
                    id: documentStrip
                    anchors.top: parent.top; anchors.left: parent.left; anchors.right: parent.right
                    model: window.documentTabs; activeDocumentId: window.hostWindow.documentTabId
                    onActivateRequested: function(id) { controller.tabActionRequested("activate", id) }
                    onCloseRequested: function(id) { controller.tabActionRequested("close", id) }
                    onNewRequested: controller.tabActionRequested("new", 0)
                    onMoveRequested: function(id, targetIndex) { window.hostWindow.tabMoveRequested(id, targetIndex) }
                    onDetachRequested: function(id) { controller.tabActionRequested("detach", id) }
                    onDocumentFocusRequested: window.focusDocument()
                }
                Rectangle {
                    id: errorBanner; objectName: "documentErrorBanner"
                    // Sits below the Focus breadcrumb bar so neither hides the other.
                    anchors.top: focusBreadcrumbBar.visible ? focusBreadcrumbBar.bottom : documentStrip.bottom
                    anchors.left: parent.left; anchors.right: parent.right
                    property string dismissedError: ""
                    visible: controller.error.length > 0 && controller.error !== dismissedError; z: 30
                    height: errorLabel.implicitHeight + 20
                    color: ShellTheme.colors["#563832"] || "#563832"
                    Label {
                        id: errorLabel; anchors.left: parent.left; anchors.right: errorDismiss.left; anchors.verticalCenter: parent.verticalCenter; anchors.margins: 10
                        text: controller.error; color: ShellTheme.colors["#ffd3c7"] || "#ffd3c7"; wrapMode: Text.Wrap
                    }
                    Inset.ToolButton {
                        id: errorDismiss; objectName: "documentErrorDismiss"
                        anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                        text: "✕"; focusPolicy: Qt.NoFocus; Accessible.name: "Dismiss error"
                        onClicked: errorBanner.dismissedError = controller.error
                    }
                    Connections { target: controller; function onChanged() { if (!controller.error.length) errorBanner.dismissedError = "" } }
                }
                Connections { target: controller; function onClipboardMessage(message) { window.exportStatus=message; exportTimer.restart() } }
                Rectangle {
                    id: focusBreadcrumbBar; objectName: "focusBreadcrumbBar"
                    anchors.top: documentStrip.bottom; anchors.left: parent.left; anchors.right: parent.right
                    height: 36; z: 20; visible: canvas.focusActive
                    color: window.controller.canvasColor
                    RowLayout {
                        anchors.fill: parent; anchors.leftMargin: 12; anchors.rightMargin: 8
                        Flickable {
                            Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                            contentWidth: crumbs.width; contentHeight: height
                            Row {
                                id: crumbs; height: parent.height; spacing: 4
                                Repeater {
                                    model: canvas.focusBreadcrumb
                                    Inset.Button {
                                        required property var modelData
                                        compact: true; text: modelData.text; height: 32
                                        width: Math.min(220,implicitWidth)
                                        onClicked: { if(window.commitEditor("")) canvas.focusBranch(modelData.id); canvas.forceActiveFocus() }
                                    }
                                }
                            }
                        }
                        Inset.Button { compact: true; text: "Exit Focus · Esc"; onClicked: { if(window.commitEditor("")) canvas.exitFocus();canvas.forceActiveFocus() } }
                    }
                }
                MindCanvas {
                    id: canvas; objectName: "mindCanvas"; anchors.fill: parent; anchors.topMargin: documentStrip.height; engine: window.controller; focus: true
                    PresenceStrip {
                        objectName: "presenceStrip"
                        participants: typeof share !== "undefined" && share
                            ? share.presence.filter(person => (person.id || person.accountId || person) !== share.accountName)
                            : []
                        visible: participants && participants.length > 0
                        anchors.top: parent.top; anchors.right: parent.right
                        anchors.margins: 12
                        z: 11
                    }
                    NodeImageTools { id: nodeImageTools; anchors.fill: parent; z: 9; canvas: parent; controller: window.controller; hostWindow: window.hostWindow }
                    Item {
                        id: codingSessionIndicatorLayer
                        objectName: "codingSessionIndicatorLayer"
                        anchors.fill: parent
                        z: 8
                        enabled: false
                        Repeater {
                            model: canvas.codingSessionIndicators
                            delegate: Item {
                                id: codingSessionIndicator
                                objectName: "codingSessionIndicator"
                                required property var modelData
                                property color glowColor: modelData.state === "running" ? "#65aaff" : "#a5eeb4"
                                x: modelData.x; y: modelData.y
                                width: modelData.width; height: modelData.height
                                Rectangle {
                                    objectName: "codingSessionGlowOuter"
                                    x: -9; y: -9; width: parent.width + 18; height: parent.height + 18
                                    radius: Math.min(16, height / 2); color: "transparent"
                                    border.color: codingSessionIndicator.glowColor; border.width: 5; opacity: 0.10
                                }
                                Rectangle {
                                    objectName: "codingSessionGlowMiddle"
                                    x: -5; y: -5; width: parent.width + 10; height: parent.height + 10
                                    radius: Math.min(14, height / 2); color: "transparent"
                                    border.color: codingSessionIndicator.glowColor; border.width: 3; opacity: 0.18
                                }
                                Rectangle {
                                    objectName: "codingSessionGlowInner"
                                    x: -2; y: -2; width: parent.width + 4; height: parent.height + 4
                                    radius: Math.min(12, height / 2); color: "transparent"
                                    border.color: codingSessionIndicator.glowColor; border.width: 2; opacity: 0.36
                                }
                                BusyIndicator {
                                    objectName: "codingSessionSpinner"
                                    x: modelData.spinnerX - codingSessionIndicator.x
                                    y: modelData.spinnerY - codingSessionIndicator.y
                                    width: 16; height: 16
                                    visible: modelData.state === "running"
                                    running: visible
                                    palette.highlight: codingSessionIndicator.glowColor
                                }
                            }
                        }
                    }
                    Button {
                        id: splitSentenceAction
                        objectName: "splitNodeIntoSentences"
                        text: Qt.platform.os === "osx" ? qsTr("Split into sentences · ⇧⌘J") : qsTr("Split into sentences · Ctrl+Shift+J")
                        property color controlFill: canvas.creationHandleFill
                        property color controlInk: controller.canvasColor
                        readonly property bool selectionCanSplit: !controller.viewOnly && controller.selection.length === 1 &&
                            controller.selectedSentenceCount > 1
                        property bool actionAvailable: selectionCanSplit &&
                            canvas.selectedNodeActionRect.width > 0 && !canvas.editing
                        implicitWidth: 24; implicitHeight: 24
                        padding: 4
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        Accessible.name: qsTr("Split into sentences")
                        ToolTip.visible: hovered
                        ToolTip.delay: hovered ? 500 : 0
                        ToolTip.text: text
                        background: Rectangle {
                            objectName: "splitSentenceActionBackground"
                            radius: width / 2
                            color: splitSentenceAction.controlFill
                        }
                        icon.source: "qrc:/qml/icons/split-text.svg"
                        icon.color: controlInk
                        icon.width: 14; icon.height: 14
                        display: AbstractButton.IconOnly
                        visible: actionAvailable || opacity > 0
                        enabled: actionAvailable
                        opacity: actionAvailable ? 1 : 0
                        property real lastActionX: 8
                        property real lastActionY: 8
                        x: {
                            if (!actionAvailable) return lastActionX
                            var rect = canvas.selectedNodeActionRect
                            return Math.max(8, Math.min(canvas.width - width - 8, rect.right + 8))
                        }
                        y: {
                            if (!actionAvailable) return lastActionY
                            var rect = canvas.selectedNodeActionRect
                            return Math.max(8, Math.min(canvas.height - height - 8, rect.top - 8))
                        }
                        onXChanged: if (actionAvailable) lastActionX = x
                        onYChanged: if (actionAvailable) lastActionY = y
                        Behavior on opacity { NumberAnimation { duration: 110; easing.type: Easing.OutCubic } }
                        onClicked: {
                            if (window.commitEditor("")) {
                                controller.splitSelectedIntoSentences()
                                canvas.forceActiveFocus()
                            }
                        }
                        z: 12
                    }
                    onImageMenuRequested: function(id,x,y) { nodeImageTools.showMenu(id,x,y) }
                    onImagePreviewRequested: function(id) { nodeImageTools.preview(id) }
                    onCommitRequested: window.commitEditor("")
                    onSearchResultFocused: searchFlash.restart()
                    Rectangle {
                        id: searchHighlight; objectName: "searchResultFlash"
                        x: canvas.searchResultRect.x - 6; y: canvas.searchResultRect.y - 6
                        width: canvas.searchResultRect.width + 12; height: canvas.searchResultRect.height + 12
                        radius: 10; color: "transparent"; border.width: 4
                        border.color: controller.canvasColor.hslLightness > 0.5 ? "#6750b8" : "#ffe08a"
                        opacity: 0; z: 10
                        SequentialAnimation on opacity {
                            id: searchFlash; running: false
                            NumberAnimation { from: 0; to: 1; duration: 90 }
                            NumberAnimation { to: 0; duration: 650 }
                        }
                    }
                    onDateEditRequested: function(id, date, text) {
                        if (window.commitEditor("")) dateDialog.openEntry(id,date,text)
                    }
                    ToolTip {
                        objectName: "dateEntryTooltip"
                        text: canvas.dateHoverText
                        visible: canvas.dateHoverText.length>0 && !dateDialog.opened && !canvas.dragging
                        delay: 0
                        width: Math.min(implicitWidth, 300, canvas.width)
                        x: Math.max(0,Math.min(canvas.width-width,canvas.dateHoverPosition.x+12))
                        y: Math.max(0,Math.min(canvas.height-height,canvas.dateHoverPosition.y+16))
                    }
                    onEditRequested: function(id, text) { editor.text = text; editor.initialText = editor.text; canvas.attachEditorPaste(editor); editor.forceActiveFocus(); editor.selectAll() }
                    onReplaceEditingText: function(text) { editor.text = text; editor.cursorPosition = editor.length }
                    onExportFinished: function(path, success) { window.exportFailed = !success; window.exportStatus = success ? "Map exported as PNG" : "Couldn’t export the PNG. Check that the folder is writable."; exportTimer.restart() }
                    Item {
                        id: inlineEditor; objectName: "inlineNodeEditor"
                        visible: canvas.editing
                        x: canvas.editingRect.x; y: canvas.editingRect.y
                        width: canvas.editingRect.width / canvas.zoom
                        height: canvas.editingRect.height / canvas.zoom
                        scale: canvas.zoom; transformOrigin: Item.TopLeft
                        property var nodeAppearance: { controller.themeId; return canvas.appearanceForNode(canvas.editingId) }
                        property real textInset: 15 + (controller.selectedTask ? 20 : 0)
                        TextEdit {
                            id: editor; objectName: "titleEditor"
                            property string initialText: ""
                            property bool normalizingSize: false
                            x: inlineEditor.textInset
                            y: Math.max(8, (inlineEditor.height - contentHeight) / 2)
                            width: Math.max(1, inlineEditor.width - inlineEditor.textInset - 15)
                            height: Math.max(22, inlineEditor.height - y)
                            clip: true; textMargin: 0
                            textFormat: TextEdit.RichText; wrapMode: TextEdit.Wrap
                            font.family: controller.textFamily; font.pixelSize: inlineEditor.nodeAppearance.fontSize || 20
                            color: inlineEditor.nodeAppearance.text || "#f1fff9"; selectionColor: "#438b78"
                            onTextChanged: {
                                if (canvas.editing && !normalizingSize) {
                                    normalizingSize = true
                                    canvas.normalizeEditorSize(editor)
                                    normalizingSize = false
                                    canvas.updateEditingText(text)
                                }
                            }
                            Text {
                                visible: editor.length===0 && !editor.inputMethodComposing
                                text: controller.selectedEntryPrompt; color: "#718896"; font: editor.font
                                width: parent.width; elide: Text.ElideRight
                            }
                            selectByMouse: true; persistentSelection: true
                            Keys.onShortcutOverride: function(event) {
                                if (event.matches(StandardKey.Paste)) event.accepted = true
                            }
                            Keys.onPressed: function(event) {
                                if (inputMethodComposing) return
                                if (event.matches(StandardKey.Paste)) { canvas.pasteEditorText(editor); event.accepted = true; return }
                                if ((event.modifiers & (Qt.ControlModifier | Qt.MetaModifier)) && [Qt.Key_B, Qt.Key_I, Qt.Key_U].indexOf(event.key) >= 0) {
                                    canvas.formatText(editor, event.key === Qt.Key_B ? "bold" : event.key === Qt.Key_I ? "italic" : "underline")
                                    event.accepted = true
                                    return
                                }
                                if (event.key === Qt.Key_Escape) { event.accepted = true; window.commitEditor("") }
                                else if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !(event.modifiers & Qt.ShiftModifier)) { event.accepted = true; window.commitEditor("") }
                                else if (event.key === Qt.Key_Tab) { window.commitEditor("child"); event.accepted = true }
                            }
                        }
                    }
                }
            }
            Rectangle { visible: window.inspectorVisible; Layout.preferredWidth: 1; Layout.fillHeight: true; color: (ShellTheme.colors["#2a3943"] || "#2a3943") }
            Rectangle {
                objectName: "inspectorSidebar"; visible: window.inspectorVisible; Layout.minimumWidth: 274; Layout.maximumWidth: 274; Layout.preferredWidth: 274; Layout.fillHeight: true; color: (ShellTheme.colors["#19252e"] || "#19252e")
                ColumnLayout {
                    anchors.fill: parent; anchors.margins: 20; spacing: 15
                    Caption { text: "INSPECTOR" }
                    TabBar {
                        id: inspectorTabs; objectName: "inspectorTabs"; Layout.fillWidth: true
                        padding: 3
                        background: Rectangle { radius: 10; color: Inset.Style.well; border.color: Inset.Style.line }
                        Inset.TabButton { text: "Map"; icon.source: "qrc:/qml/icons/inspector-map.svg" }
                        Inset.TabButton { text: "Node"; icon.source: "qrc:/qml/icons/inspector-node.svg" }
                        Inset.TabButton { text: "Theme"; objectName: "themesTab"; icon.source: "qrc:/qml/icons/inspector-themes.svg" }
                    }
                    ScrollView {
                        objectName: "inspectorScroll"
                        Layout.fillWidth: true; Layout.fillHeight: true; clip: true
                        contentWidth: availableWidth
                        ColumnLayout {
                            width: parent.width; spacing: 18
                            ColumnLayout {
                                enabled: !controller.viewOnly
                                visible: inspectorTabs.currentIndex === 0; Layout.fillWidth: true; spacing: 12
                                Caption { text: "DIRECTION" }
                                MapOptionBar { selectedValue: controller.layout; options: [{"value": "Horizontal", "label": "Horizontal \u2014 branches expand sideways", "path": "M3 10h5v4H3z M16 3h5v4h-5z M16 17h5v4h-5z M8 12h4 M12 5v14 M12 5h4 M12 19h4"}, {"value": "Vertical", "label": "Vertical \u2014 branches expand downward", "path": "M10 3h4v5h-4z M3 16h4v5H3z M17 16h4v5h-4z M12 8v4 M5 12h14 M5 12v4 M19 12v4"}, {"value": "Compact", "label": "Compact \u2014 tightly arranged branches", "path": "M3 10h5v4H3z M16 3h5v4h-5z M16 10h5v4h-5z M16 17h5v4h-5z M8 12h8 M12 5v14 M12 5h4 M12 19h4"}]
                                    onChosen: function(value) { if (!window.commitEditor("")) return; controller.layout = value }
                                }
                                Caption { text: "SPACING" }
                                MapOptionBar { enabled: !controller.manual && controller.layout !== "Compact"; selectedValue: controller.spacing; options: [{"value": "Narrow", "label": "Narrow spacing", "path": "M3 5h18 M3 19h18 M8 10h8v4H8z M12 6v3 M10 7l2 2 2-2 M12 18v-3 M10 17l2-2 2 2"}, {"value": "Standard", "label": "Standard spacing", "path": "M3 3h18 M3 21h18 M8 10h8v4H8z M12 5v3 M10 6l2 2 2-2 M12 19v-3 M10 18l2-2 2 2"}, {"value": "Wide", "label": "Wide spacing", "path": "M3 2h18 M3 22h18 M8 10h8v4H8z M12 8V4 M10 6l2-2 2 2 M12 16v4 M10 18l2 2 2-2"}]
                                    onChosen: function(value) { if (!window.commitEditor("")) return; controller.spacing = value }
                                }
                                Label {
                                    objectName: "spacingDisabledReason"
                                    visible: controller.manual || controller.layout === "Compact"; Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: controller.layout === "Compact" ? "Compact layout uses its own fixed spacing." : "Spacing applies to automatic placement. Switch Placement to Automatic to use it."
                                    color: window.muted; font.pixelSize: 11
                                }
                                Caption { text: "CONNECTIONS" }
                                Inset.ComboBox {
                                    id: branchStylePicker
                                    objectName: "branchStylePicker"
                                    Layout.fillWidth: true
                                    leftPadding: 26
                                    Image {
                                        x: 11; anchors.verticalCenter: parent.verticalCenter
                                        sourceSize: Qt.size(18,18)
                                        readonly property string line: branchStylePicker.currentText === "Angular" ? "M2 18h10V6h10" : "M2 18h5c8 0 2-12 10-12h5"
                                        source: "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="' + line + '" stroke="' + Inset.Style.focus + '" stroke-width="2" fill="none" stroke-linecap="round"/></svg>')
                                    }
                                    model: controller.branchStyles
                                    currentIndex: controller.branchStyles.indexOf(controller.branchStyle)
                                    Accessible.name: "Branch style"
                                    onActivated: function(index) {
                                        if (window.commitEditor("")) controller.branchStyle = controller.branchStyles[index]
                                        currentIndex = Qt.binding(function() { return controller.branchStyles.indexOf(controller.branchStyle) })
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: ["Light beam", "Orbit", "Flight path"].indexOf(controller.branchStyle) >= 0
                                        ? "Connects at a point beside each topic. The point grows with the levels below it."
                                        : "Artistic branches adapt to light and dark map backgrounds."
                                    color: window.muted; font.pixelSize: 11
                                }
                                Caption { text: "PLACEMENT" }
                                MapOptionBar {
                                    enabled: controller.layout !== "Compact"
                                    selectedValue: controller.manual ? "Manual" : "Automatic"
                                    options: [
                                        { value: "Automatic", label: "Automatic placement — arrange branches automatically", path: "M3 3h6v6H3z M15 3h6v6h-6z M3 15h6v6H3z M15 15h6v6h-6z" },
                                        { value: "Manual", label: "Manual placement — drag nodes to position them freely", path: "M12 3v18 M3 12h18 M9 6l3-3 3 3 M9 18l3 3 3-3 M6 9l-3 3 3 3 M18 9l3 3-3 3" }
                                    ]
                                    onChosen: function(value) { if (!window.commitEditor("")) return; controller.manual = value === "Manual" }
                                }
                                Label {
                                    objectName: "placementDisabledReason"
                                    visible: controller.layout === "Compact"; Layout.fillWidth: true; wrapMode: Text.WordWrap
                                    text: "Compact layout always arranges branches automatically."
                                    color: window.muted; font.pixelSize: 11
                                }
                            }
                            ColumnLayout {
                                enabled: !controller.viewOnly
                                visible: inspectorTabs.currentIndex === 2; Layout.fillWidth: true; spacing: 12
                                Label { text: "Choose a theme"; color: window.ink; font.pixelSize: 17; font.bold: true }
                                Label { Layout.fillWidth: true; text: "Apply colors and node styles, or include the suggested layout and connections where a theme has them."; wrapMode: Text.Wrap; color: window.muted; font.pixelSize: 12 }
                                Inset.CheckBox { objectName: "useThemeLayouts"; text: "Use suggested layout"; checked: window.useThemeLayouts
                                    onClicked: window.useThemeLayouts = checked
                                    ToolTip.visible: hovered; ToolTip.text: "Some themes, including every Space theme, suggest a layout and connection style. Applies with the theme as one undoable change." }
                                Inset.ComboBox {
                                    id: themeCollection
                                    objectName: "themeCollectionPicker"
                                    Layout.fillWidth: true
                                    model: ["All themes", "Refined", "Space", "Omarchy", "Classic"]
                                    Accessible.name: "Theme collection"
                                }
                                Repeater {
                                    model: controller.themes
                                    delegate: ThemeCard {
                                        visible: themeCollection.currentIndex === 0 || modelData.collection === themeCollection.currentText
                                        required property var modelData
                                        Layout.fillWidth: true
                                        theme: modelData
                                        checked: controller.themeId === modelData.id
                                        onClicked: window.applyTheme(modelData.id)
                                    }
                                }
                            }
                            ColumnLayout {
                                id: nodeInspector; objectName: "nodeInspector"
                                visible: inspectorTabs.currentIndex === 1; Layout.fillWidth: true; spacing: 12
                                readonly property int count: controller.selection.length
                                readonly property bool single: count === 1
                                readonly property string plainTitle: controller.selectedText.replace(/<head[\s\S]*?<\/head>/gi, "").replace(/<style[\s\S]*?<\/style>/gi, "").replace(/<br\s*\/?>|<\/p>/gi, " ").replace(/<[^>]*>/g, "").replace(/\s+/g, " ").replace(/&nbsp;/g, " ").replace(/&lt;/g, "<").replace(/&gt;/g, ">").replace(/&amp;/g, "&").trim()
                                // Header: what the panel is acting on.
                                ColumnLayout {
                                    objectName: "nodeInspectorHeader"
                                    Layout.fillWidth: true; spacing: 4
                                    Label {
                                        Layout.fillWidth: true; color: window.ink; font.pixelSize: 15; font.bold: true
                                        elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; textFormat: Text.PlainText
                                        text: nodeInspector.count === 0 ? "No node selected"
                                            : nodeInspector.count > 1 ? nodeInspector.count + " nodes selected"
                                            : (nodeInspector.plainTitle || "Untitled node")
                                    }
                                    Label {
                                        Layout.fillWidth: true; color: window.muted; font.pixelSize: 11; wrapMode: Text.WordWrap
                                        text: controller.viewOnly ? "View only"
                                            : nodeInspector.count === 0 ? "Select a node on the canvas to edit its details and appearance."
                                            : nodeInspector.count > 1 ? "Appearance changes apply to every selected node. Select one node to edit notes, links and type."
                                            : (controller.selectedKind === "date" ? "Date node" : controller.selectedTask ? "Task" : "Text node")
                                              + (controller.selectedFolded ? " · folded" : "")
                                    }
                                }
                                // Content: only meaningful for one node.
                                ColumnLayout {
                                    objectName: "nodeContentSection"
                                    visible: nodeInspector.single; Layout.fillWidth: true; spacing: 12
                                    Rectangle {
                                        visible: !controller.viewOnly
                                        Layout.fillWidth: true; implicitHeight: typeGroup.height
                                        color: (ShellTheme.colors["#122029"] || "#122029"); radius: 8; border.color: (ShellTheme.colors["#2a3943"] || "#2a3943")
                                        Column {
                                            id: typeGroup; width: parent.width; spacing: 0
                                            MapOptionBar {
                                                width: parent.width; optionPrefix: "node-type-"
                                                enabled: controller.selection.length === 1
                                                selectedValue: controller.selectedKind === "date" ? "Date" : controller.selectedTask ? "Task" : "Text"
                                                options: [
                                                    {value: "Text", label: "Text", path: "M4 5h16 M12 5v14 M8 19h8"},
                                                    {value: "Task", label: "Task", path: "M9 11l3 3L22 4 M21 12v7a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h11"},
                                                    {value: "Date", label: "Date", path: "M8 2v4 M16 2v4 M3 10h18 M5 4h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2 M8 14h.01 M12 14h.01 M16 14h.01 M8 18h.01 M12 18h.01"}
                                                ]
                                                onChosen: function(value) {
                                                    if(!window.commitEditor("")) return
                                                    controller.setNodeKind(controller.selectedId,value.toLowerCase())
                                                    canvas.revealNode(controller.selectedId)
                                                }
                                            }
                                            Item {
                                                objectName: "nodeTypeOptions"
                                                width: parent.width
                                                visible: controller.selectedKind === "date" || controller.selectedTask
                                                height: visible ? typeOptions.implicitHeight + 24 : 0
                                                enabled: controller.selection.length === 1
                                                Rectangle { x: 12; width: parent.width-24; height: 1; color: (ShellTheme.colors["#2a3943"] || "#2a3943") }
                                                ColumnLayout {
                                                    id: typeOptions; x: 12; y: 12; width: parent.width-24; spacing: 8
                                                    Caption { visible: controller.selectedTask; text: "TASK" }
                                                    Inset.CheckBox {
                                                        objectName: "taskCompleted"; visible: controller.selectedTask && controller.selectedTaskChildren===0
                                                        text: "Completed"; checked: controller.selectedChecked
                                                        onClicked: { if(window.commitEditor("")) controller.toggleChecked() }
                                                    }
                                                    Label {
                                                        visible: controller.selectedTask && controller.selectedTaskChildren>0
                                                        text: controller.selectedCompletedTasks + " / " + controller.selectedTaskChildren + " tasks completed"
                                                        color: window.ink
                                                    }
                                                    DateNodePanel {
                                                        visible: controller.selectedKind === "date"; Layout.fillWidth: true
                                                        controller: window.controller; canvas: canvas; commitEditor: window.commitEditor
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    Caption { text: "NOTES" }
                                    TextArea { id: notes; objectName: "notesEditor"; readOnly: controller.viewOnly; enabled: controller.selection.length === 1; Layout.fillWidth: true; Layout.preferredHeight: 150; wrapMode: TextEdit.Wrap; property int loadedId: -1
                                        property string loadedNotes: ""
                                        // Notes save themselves: on focus loss, and for the previous node
                                        // before a selection change replaces the editor text.
                                        function commitNotes() {
                                            if (!controller.viewOnly && loadedId > 0 && text !== loadedNotes) controller.setNodeNotes(loadedId, text)
                                        }
                                        function syncNotes() {
                                            if (loadedId === controller.selectedId && loadedNotes === controller.selectedNotes) return
                                            var pendingId = loadedId, pendingText = text
                                            var dirty = pendingId > 0 && pendingId !== controller.selectedId && pendingText !== loadedNotes
                                            loadedId = controller.selectedId
                                            loadedNotes = controller.selectedNotes
                                            text = loadedNotes
                                            if (dirty && !controller.viewOnly) controller.setNodeNotes(pendingId, pendingText)
                                        }
                                        onActiveFocusChanged: if (!activeFocus) commitNotes()
                                        Component.onCompleted: syncNotes()
                                        Connections { target: controller; function onChanged() { notes.syncNotes() } }
                                        placeholderText: "Capture a detail…"; selectByMouse: true
                                        background: Rectangle {
                                            radius: 6; color: (ShellTheme.colors["#1e2c36"] || "#1e2c36")
                                            border.color: notes.activeFocus ? window.accent : (ShellTheme.colors["#32434d"] || "#32434d")
                                        }
                                    }
                                    Label { visible: !controller.viewOnly; text: "Notes save automatically."; color: window.muted; font.pixelSize: 11; Layout.topMargin: -6 }
                                    ResourcePanel { id: resourcePanel; Layout.fillWidth: true; controller: window.controller; commitEditor: window.commitEditor }
                                    ColumnLayout {
                                        objectName: "imagePlacementSection"
                                        visible: !controller.viewOnly && controller.selection.length === 1 && controller.selectedHasImage
                                        Layout.fillWidth: true; spacing: 8
                                        Caption { text: "IMAGE PLACEMENT" }
                                        MapOptionBar {
                                            Layout.fillWidth: true; optionPrefix: "image-placement-"
                                            selectedValue: controller.selectedImagePlacement
                                            options: [
                                                {value:"left",label:"Image on left",path:"M3 5h7v14H3z M14 7h7 M14 12h7 M14 17h7"},
                                                {value:"right",label:"Image on right",path:"M14 5h7v14h-7z M3 7h7 M3 12h7 M3 17h7"},
                                                {value:"top",label:"Image on top",path:"M5 3h14v7H5z M5 14h14 M5 19h14"},
                                                {value:"bottom",label:"Image on bottom",path:"M5 14h14v7H5z M5 4h14 M5 9h14"}
                                            ]
                                            onChosen: function(value) { if(window.commitEditor("")) controller.setImagePlacement(controller.selectedId,value) }
                                        }
                                    }
                                    MeetingPanel { enabled: !controller.viewOnly; Layout.fillWidth: true; controller: window.controller }
                                }
                                Rule { visible: !controller.viewOnly && nodeInspector.count > 0 }
                                // Appearance: works on any selection, collapsible to keep content in view.
                                Inset.Button {
                                    id: appearanceToggle; objectName: "nodeAppearanceToggle"
                                    visible: !controller.viewOnly && nodeInspector.count > 0
                                    property bool expanded: true
                                    Layout.fillWidth: true; flat: true; leftPadding: 0
                                    text: (expanded ? "▾  " : "▸  ") + "APPEARANCE"
                                    font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true
                                    contentItem: Label { text: appearanceToggle.text; font: appearanceToggle.font; color: window.muted }
                                    compact: true
                                    Accessible.name: (expanded ? "Collapse" : "Expand") + " appearance settings"
                                    onClicked: expanded = !expanded
                                }
                                NodeStylePanel {
                                    visible: !controller.viewOnly && nodeInspector.count > 0 && appearanceToggle.expanded
                                    calendarNode: controller.selectedKind === "date"; Layout.fillWidth: true; controller: window.controller; commitEditor: window.commitEditor
                                }
                                Rule { visible: !controller.viewOnly && nodeInspector.count > 0 }
                                // Actions
                                RowLayout {
                                    visible: !controller.viewOnly && nodeInspector.count > 0; Layout.fillWidth: true; spacing: 6
                                    SmallButton {
                                        visible: nodeInspector.single && controller.selectedKind !== "date"; text: "Edit title"; Layout.fillWidth: true
                                        ToolTip.visible: hovered; ToolTip.text: "Edit the title on the canvas (F2)"
                                        onClicked: { if (!window.commitEditor("")) return; canvas.editSelected() }
                                    }
                                    SmallButton {
                                        text: controller.selectedFolded ? "Expand branch" : "Fold branch"; Layout.fillWidth: true
                                        ToolTip.visible: hovered; ToolTip.text: (controller.selectedFolded ? "Show" : "Hide") + " this branch’s children (Alt+F)"
                                        onClicked: { if (!window.commitEditor("")) return; controller.toggleFold() }
                                    }
                                }
                                Inset.Button {
                                    objectName: "deleteBranchButton"
                                    visible: !controller.viewOnly && nodeInspector.count > 0; Layout.fillWidth: true; implicitHeight: 32; font.pixelSize: 12; focusPolicy: Qt.NoFocus
                                    text: nodeInspector.count > 1 ? "Delete " + nodeInspector.count + " branches" : "Delete branch"
                                    compact: true; destructive: true; flat: true
                                    ToolTip.visible: hovered; ToolTip.text: "Removes the node and everything under it (Delete). Undo brings it back."
                                    onClicked: { if (!window.commitEditor("")) return; controller.removeSelected(); canvas.forceActiveFocus() }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    // Export feedback remains available after removing the statistics footer.
    Rectangle {
        visible: window.exportStatus.length > 0
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 80
        width: exportMessage.implicitWidth + 28; height: 38; radius: 8; color: window.exportFailed ? (ShellTheme.colors["#563832"] || "#563832") : (ShellTheme.colors["#29463f"] || "#29463f")
        Label { id: exportMessage; anchors.centerIn: parent; text: window.exportStatus; color: window.ink }
    }
    Timer { id: exportTimer; interval: 5000; onTriggered: window.exportStatus = "" }
    Component.onCompleted: Qt.callLater(function() { canvas.initializeView(); if (window.visible) canvas.forceActiveFocus() })
}
