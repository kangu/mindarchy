import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "inset" as Inset

Dialog {
    id: dialog
    objectName: "omarchyUpdateDialog"
    required property var updates
    property bool launchFailed: false
    modal: true
    focus: true
    anchors.centerIn: parent
    width: Math.min(440, parent.width - 40)
    padding: 24
    onAboutToShow: launchFailed = false
    background: Inset.Surface {}
    contentItem: ColumnLayout {
        spacing: 16
        Label {
            Layout.fillWidth: true
            text: qsTr("Mindarchy %1 is available").arg(dialog.updates.version)
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.pixelSize: 19
            font.weight: Font.DemiBold
            color: Inset.Style.ink
        }
        Label {
            Layout.fillWidth: true
            color: Inset.Style.muted
            wrapMode: Text.WordWrap
            font.pixelSize: 14
            text: qsTr("Omarchy updates Mindarchy along with the rest of your system. Save your work first, then review and confirm the update in the terminal.")
        }
        Label {
            objectName: "updateLaunchError"
            visible: dialog.launchFailed
            Layout.fillWidth: true
            color: Inset.Style.danger
            wrapMode: Text.WordWrap
            text: qsTr("Couldn’t open the updater. Run “omarchy update” in a terminal.")
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 6
            Item { Layout.fillWidth: true }
            Inset.Button {
                objectName: "updateLater"
                text: qsTr("Later")
                flat: true
                onClicked: dialog.reject()
            }
            Inset.Button {
                objectName: "openOmarchyUpdate"
                text: qsTr("Open system updater")
                highlighted: true
                onClicked: {
                    if (dialog.updates.openSystemUpdate()) dialog.accept()
                    else dialog.launchFailed = true
                }
            }
        }
    }
}
