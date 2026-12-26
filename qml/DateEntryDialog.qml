import QtQuick
import "inset" as Inset
import Mindarchy 1.0
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    background: Inset.Surface {}
    id: dialog; objectName: "dateEntryDialog"
    required property var controller
    required property var canvas
    property int nodeId: -1
    property string day: ""
    property bool existing: false
    property string initialText: ""
    readonly property bool entryModified: opened && entry.text !== initialText
    property bool confirmDiscard: false
    // Errors raised before this dialog opened belong to other actions.
    property string errorAtOpen: ""
    function requestCancel() {
        if (entryModified && !confirmDiscard) { confirmDiscard = true; return }
        close()
    }
    modal: true; closePolicy: Popup.NoAutoClose
    width: Math.min(400, parent.width - 32)
    x: (parent.width-width)/2; y: (parent.height-height)/2
    title: (existing ? "Edit date entry · " : "New date entry · ") + day
    function openEntry(id, date, text) {
        nodeId=id; day=date; existing=text.length>0; entry.text=text; initialText=text; open()
    }
    function recoveryDraft() {
        return opened ? {nodeId: nodeId, day: day, text: entry.text, initialText: initialText} : null
    }
    function restoreRecoveryDraft(state) {
        openEntry(state.nodeId, state.day, state.initialText)
        entry.text = state.text
    }
    function saveEntry() {
        if(entry.text.trim().length && controller.setDateEntry(nodeId,day,entry.text)) close()
    }
    onOpened: { errorAtOpen = controller.error; confirmDiscard = false; entry.forceActiveFocus(); entry.selectAll() }
    onClosed: { confirmDiscard = false; canvas.forceActiveFocus() }
    Shortcut { enabled: dialog.opened; sequences: ["Escape"]; onActivated: dialog.requestCancel() }
    contentItem: ColumnLayout {
        spacing: 12
        Label { text: "Shown when this day is hovered."; wrapMode: Text.Wrap; Layout.fillWidth: true }
        TextArea {
            id: entry; objectName: "dateEntryText"
            onTextChanged: dialog.confirmDiscard = false; Layout.fillWidth: true; Layout.preferredHeight: 110
            textFormat: TextEdit.PlainText; wrapMode: TextEdit.Wrap; selectByMouse: true
            placeholderText: "Add a detail for this date…"
            Keys.onPressed: function(event) {
                if(inputMethodComposing) return
                if(event.key===Qt.Key_Escape) { dialog.requestCancel(); event.accepted=true }
                else if((event.key===Qt.Key_Return || event.key===Qt.Key_Enter) && (event.modifiers & (Qt.ControlModifier|Qt.MetaModifier))) {
                    dialog.saveEntry(); event.accepted=true
                }
            }
        }
        Label {
            objectName: "dateEntryDiscardPrompt"; visible: dialog.confirmDiscard; Layout.fillWidth: true; wrapMode: Text.Wrap
            text: "Discard your changes to this entry? Press Esc again to discard, or keep editing."
            color: (ShellTheme.colors["#efaa96"] || "#efaa96")
        }
        Label { visible: controller.error.length>0 && controller.error !== dialog.errorAtOpen; text: controller.error; color: (ShellTheme.colors["#efaa96"] || "#efaa96"); wrapMode: Text.Wrap; Layout.fillWidth: true }
        RowLayout {
            Layout.fillWidth: true
            Inset.Button { objectName: "dateEntryRemove"; destructive: true; text: "Remove"; visible: dialog.existing
                onClicked: { if(controller.setDateEntry(dialog.nodeId,dialog.day,"")) dialog.close() } }
            Item { Layout.fillWidth: true }
            Inset.Button { objectName: "dateEntryCancel"; destructive: dialog.confirmDiscard; text: dialog.confirmDiscard ? "Discard" : "Cancel"; onClicked: dialog.confirmDiscard ? dialog.close() : dialog.requestCancel() }
            Inset.Button { objectName: "dateEntrySave"; highlighted: true; text: "Save"; enabled: entry.text.trim().length>0; onClicked: dialog.saveEntry() }
        }
    }
}
