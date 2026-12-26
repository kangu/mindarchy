import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "inset" as Inset

Inset.Menu {
    id: recent
    required property var controller
    required property string actionPrefix
    property var documents: []
    signal chosen(string path)
    signal cleared()
    title: qsTr("Open &Recent")
    icon.source: actionPrefix ? "qrc:/qml/icons/history.svg" : ""
    implicitWidth: 276
    readonly property int previewHeight: 58
    readonly property int entriesHeight: documents.length ? documents.length * previewHeight : Inset.Style.rowHeight
    // Keep every command in the focus chain even when the list scrolls.
    contentItem: ListView {
        model: recent.contentModel
        clip: true
        cacheBuffer: recent.entriesHeight
        // Leave part of the next row visible as a cue that more maps follow.
        implicitHeight: Math.min(recent.previewHeight * 8.5,
            recent.entriesHeight + divider.implicitHeight + clearItem.implicitHeight)
        interactive: contentHeight > height
        // Let Menu skip disabled files and separators when the user presses Down.
        keyNavigationEnabled: false
        currentIndex: recent.currentIndex
        highlightMoveDuration: 0
        ScrollIndicator.vertical: ScrollIndicator {}
    }
    onAboutToShow: documents = controller.recentDocuments()
    onOpened: {
        contentItem.forceLayout()
        contentItem.positionViewAtBeginning()
        // Items are rebuilt on demand, after the parent menu handled Right.
        for (let i = 0; i < count; ++i) {
            const item = itemAt(i)
            if (item && item.visible && item.enabled && item.focusPolicy !== Qt.NoFocus) {
                currentIndex = i
                item.forceActiveFocus(Qt.TabFocusReason)
                break
            }
        }
    }

    Inset.MenuItem {
        text: qsTr("No Recent Files")
        enabled: false
        visible: recent.documents.length === 0
        implicitHeight: recent.documents.length === 0 ? Inset.Style.rowHeight : 0
    }
    Instantiator {
        model: recent.documents
        delegate: Inset.MenuItem {
            id: entry
            required property var modelData
            required property int index
            // Only request previews in or immediately adjacent to the viewport.
            readonly property real offset: y - recent.contentItem.contentY
            readonly property bool nearViewport: offset + 2 * height > 0 && offset < recent.availableHeight + height
            objectName: recent.actionPrefix + "RecentItem" + index
            text: modelData.name.replace(/&/g, "&&")
            hint: ""
            enabled: modelData.available
            implicitHeight: recent.previewHeight
            Accessible.name: modelData.name
            Accessible.description: modelData.path
            ToolTip.visible: hovered || visualFocus
            ToolTip.delay: 650
            ToolTip.text: modelData.path
            onTriggered: recent.chosen(modelData.path)
            contentItem: RowLayout {
                spacing: 12
                Rectangle {
                    Layout.preferredWidth: 56; Layout.preferredHeight: 38
                    radius: 6; color: Inset.Style.well; border.color: Inset.Style.line
                    Image {
                        id: preview
                        objectName: recent.actionPrefix + "RecentPreview" + entry.index
                        anchors.fill: parent; anchors.margins: 2
                        asynchronous: true
                        sourceSize: Qt.size(208,136); mipmap: true
                        source: recent.visible && entry.enabled && entry.nearViewport ? entry.modelData.thumbnail + "/menu" : ""
                        fillMode: Image.PreserveAspectFit
                    }
                    Image {
                        visible: preview.status !== Image.Ready
                        anchors.centerIn: parent
                        source: "qrc:/assets/icons/mindarchy-32.png"
                        width: 22; height: 22
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 2
                    Text {
                        Layout.fillWidth: true; elide: Text.ElideMiddle
                        text: entry.modelData.name; textFormat: Text.PlainText
                        font.family: Inset.Style.family; font.pixelSize: 14; font.weight: Font.DemiBold
                        color: Inset.Style.ink
                    }
                    Text {
                        Layout.fillWidth: true; elide: Text.ElideLeft
                        text: entry.enabled ? entry.modelData.folder : qsTr("File unavailable")
                        textFormat: Text.PlainText
                        font.family: Inset.Style.family; font.pixelSize: 12
                        color: Inset.Style.muted
                    }
                }
            }
        }
        onObjectAdded: function(index, item) { recent.insertItem(index, item) }
        onObjectRemoved: function(index, item) { recent.removeItem(item) }
    }
    Inset.Separator { id: divider }
    Inset.MenuItem {
        id: clearItem
        objectName: recent.actionPrefix ? recent.actionPrefix + "ClearRecentAction" : "clearRecentAction"
        text: qsTr("Clear Menu")
        icon.source: "qrc:/qml/icons/trash.svg"
        enabled: recent.documents.length > 0
        onTriggered: {
            recent.controller.clearRecentDocuments()
            recent.documents = []
            recent.cleared()
        }
    }
}
