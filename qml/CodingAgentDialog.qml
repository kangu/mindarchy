import QtQuick
import "inset" as Inset
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    background: Inset.Surface {}
    id: dialog
    objectName: "codingAgentHandoffDialog"
    required property var settings
    modal: true
    title: "Coding Agent Handoff"
    property bool confirmRotate: false
    property string notice: ""
    onClosed: { confirmRotate = false; notice = "" }
    contentItem: ColumnLayout {
        spacing: 14
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap
            text: "Let a local coding agent (such as Codex or Claude Code) add concise progress and a final review to the current map. The receiver stays on this device and accepts local requests only."
        }
        Label {
            objectName: "codingAgentState"; font.bold: true
            // stateText() is a method; reading the NOTIFY properties makes the binding refresh.
            text: { if (!dialog.settings) return "Unavailable"; dialog.settings.enabled; dialog.settings.error; return dialog.settings.stateText() }
        }
        Label { text: "Local endpoint"; opacity: 0.72 }
        TextField { Layout.fillWidth: true; readOnly: true; selectByMouse: true; text: dialog.settings ? dialog.settings.endpoint : "" }
        Label {
            Layout.fillWidth: true; wrapMode: Text.WordWrap; opacity: 0.75
            text: "The sender reads its access credential from the operating system credential store; it is never shown here."
        }
        Label { Layout.fillWidth: true; visible: dialog.settings && dialog.settings.error.length > 0; color: "#ef7e79"; wrapMode: Text.WordWrap; text: dialog.settings ? dialog.settings.error : "" }
        Label { Layout.fillWidth: true; visible: dialog.notice.length > 0; wrapMode: Text.WordWrap; text: dialog.notice }
        RowLayout {
            Layout.fillWidth: true
            visible: dialog.confirmRotate
            Label { Layout.fillWidth: true; wrapMode: Text.WordWrap; text: "Rotate access? Connected agents stop working until they read the new credential." }
            Inset.Button { text: "Cancel"; onClicked: dialog.confirmRotate = false }
            Inset.Button {
                destructive: true; text: "Rotate"
                onClicked: {
                    dialog.confirmRotate = false
                    dialog.notice = dialog.settings.rotateCredential() ? "A new access credential is stored. Restart connected agents so they pick it up." : ""
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Inset.Button { text: "Rotate access…"; enabled: dialog.settings && dialog.settings.enabled && !dialog.confirmRotate; onClicked: { dialog.notice = ""; dialog.confirmRotate = true } }
            Item { Layout.fillWidth: true }
            Inset.Button { text: "Done"; onClicked: dialog.close() }
            Inset.Button {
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
