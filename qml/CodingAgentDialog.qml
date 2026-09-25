import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: dialog
    objectName: "codingAgentHandoffDialog"
    required property var settings
    modal: true
    title: "Coding agent handoff"
    contentItem: ColumnLayout {
        spacing: 14
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: "Let Codex add concise progress and a final review to the current map. The receiver stays on this device and accepts local requests only."
        }
        Label { text: dialog.settings ? dialog.settings.stateText() : "Unavailable"; font.bold: true }
        Label { text: "Local endpoint"; opacity: 0.72 }
        TextField { Layout.fillWidth: true; readOnly: true; selectByMouse: true; text: dialog.settings ? dialog.settings.endpoint : "" }
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap; opacity: 0.75
            text: "The sender reads its access credential from the operating system credential store; it is never shown here."
        }
        Label { Layout.fillWidth: true; visible: dialog.settings && dialog.settings.error.length > 0; color: "#ef7e79"; wrapMode: Text.WordWrap; text: dialog.settings ? dialog.settings.error : "" }
        RowLayout {
            Layout.fillWidth: true
            Button { text: "Rotate access"; enabled: dialog.settings && dialog.settings.enabled; onClicked: dialog.settings.rotateCredential() }
            Item { Layout.fillWidth: true }
            Button { text: "Done"; onClicked: dialog.close() }
            Button {
                highlighted: true
                text: dialog.settings && dialog.settings.enabled ? "Turn off" : "Enable"
                onClicked: {
                    if (!dialog.settings) return
                    if (dialog.settings.enabled) dialog.settings.disable()
                    else dialog.settings.enable()
                }
            }
        }
    }
}
