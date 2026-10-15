import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Mindarchy 1.0

Dialog {
    id: dialog
    objectName: "updateDialog"
    modal: true
    focus: true
    title: updater && updater.phase === "available" ? qsTr("Update available") : qsTr("Software Update")
    closePolicy: Popup.NoAutoClose
    padding: 24
    property var updater: (typeof appUpdater !== "undefined") ? appUpdater : null
    readonly property color surface: ShellTheme.colors["#172129"] || "#172129"
    readonly property color panel: ShellTheme.colors["#111920"] || "#111920"
    readonly property color line: ShellTheme.colors["#34434c"] || "#34434c"
    function inkFor(background) {
        var luminance = 0.2126 * background.r + 0.7152 * background.g + 0.0722 * background.b
        return luminance > 0.62 ? "#142028" : "#f7fbfd"
    }
    readonly property color ink: inkFor(surface)
    readonly property color notesInk: inkFor(panel)
    palette.window: surface
    palette.windowText: ink
    palette.text: notesInk
    palette.button: ShellTheme.colors["#253540"] || "#253540"
    palette.buttonText: ink
    palette.highlight: ShellTheme.colors["#317d73"] || "#317d73"
    palette.highlightedText: inkFor(palette.highlight)
    background: Rectangle {
        color: dialog.surface
        border.color: dialog.line
        radius: 12
    }
    header: Label {
        text: dialog.title
        color: dialog.ink
        font.pixelSize: 18
        font.bold: true
        wrapMode: Text.WordWrap
        leftPadding: 24
        rightPadding: 24
        topPadding: 20
        bottomPadding: 4
    }

    function dismiss() {
        if (dialog.updater && dialog.updater.phase !== "installing") dialog.updater.dismiss()
        dialog.close()
    }

    Shortcut {
        sequence: "Escape"
        enabled: dialog.opened && (!dialog.updater || dialog.updater.phase !== "installing")
        onActivated: dialog.dismiss()
    }

    contentItem: ColumnLayout {
        spacing: 16
        Label {
            objectName: "updateStatusLabel"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            color: dialog.ink
            text: dialog.updater && dialog.updater.message.length ? dialog.updater.message : qsTr("Checking for updates…")
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: notes.text.length === 0 ? 0 : Math.min(340, notes.implicitHeight + 20)
            visible: notes.text.length > 0 && dialog.updater && (dialog.updater.phase === "available" || dialog.updater.phase === "downloading" || dialog.updater.phase === "verifying")
            color: dialog.panel
            radius: 8
            border.color: dialog.line
            border.width: 1
            Flickable {
                id: notesFlick
                anchors.fill: parent
                anchors.margins: 10
                contentWidth: width
                contentHeight: notes.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.VerticalFlick
                Text {
                    id: notes
                    width: notesFlick.width
                    textFormat: Text.PlainText
                    wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                    color: dialog.notesInk
                    font.pixelSize: 15
                    lineHeight: 1.35
                    lineHeightMode: Text.ProportionalHeight
                    text: dialog.updater ? dialog.updater.notes : ""
                }
                ScrollBar.vertical: ScrollBar {
                    policy: ScrollBar.AsNeeded
                    contentItem: Rectangle {
                        implicitWidth: 6
                        radius: 3
                        color: dialog.notesInk
                        opacity: 0.55
                    }
                }
            }
        }
        ProgressBar {
            objectName: "updateProgress"
            Layout.fillWidth: true
            from: 0
            to: 1
            value: dialog.updater && dialog.updater.progress >= 0 ? dialog.updater.progress : 0
            indeterminate: !dialog.updater || dialog.updater.progress < 0
            visible: dialog.updater && dialog.updater.phase === "downloading"
        }
        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            Button {
                objectName: "updateLaterButton"
                visible: !dialog.updater || dialog.updater.phase !== "installing"
                text: dialog.updater && (dialog.updater.phase === "current" || dialog.updater.phase === "error") ? qsTr("Close") : qsTr("Later")
                onClicked: dialog.dismiss()
            }
            Button {
                objectName: "updateInstallButton"
                highlighted: true
                visible: dialog.updater && dialog.updater.phase === "available"
                text: qsTr("Download and Install")
                onClicked: dialog.updater.downloadAndInstall()
            }
        }
    }
}
