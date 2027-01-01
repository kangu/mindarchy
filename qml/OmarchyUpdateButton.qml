import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl as Impl
import QtQuick.Layouts
import "inset" as Inset

Inset.Button {
    id: notice
    required property var host
    property bool iconOnly: false
    readonly property color tint: Inset.Style.legible(Inset.Style.accent, Inset.Style.surface)
    visible: host.packageUpdate.length > 0
    flat: true
    compact: true
    implicitHeight: 42
    implicitWidth: iconOnly ? 40 : 178
    text: qsTr("Mindarchy update available, version %1").arg(host.packageUpdate)
    Accessible.name: text
    ToolTip.visible: hovered
    ToolTip.text: text
    onClicked: host.showPackageUpdate()
    contentItem: RowLayout {
        spacing: 9
        Impl.IconImage {
            source: "qrc:/qml/icons/download.svg"
            sourceSize: Qt.size(19, 19)
            color: notice.tint
            Layout.alignment: Qt.AlignCenter
            Accessible.ignored: true
        }
        Column {
            visible: !notice.iconOnly
            Layout.fillWidth: true
            Label {
                text: qsTr("Update available")
                color: notice.tint
                font.pixelSize: 13
                font.weight: Font.DemiBold
            }
            Label {
                width: parent.width
                text: qsTr("v%1").arg(notice.host.packageUpdate)
                textFormat: Text.PlainText
                color: Inset.Style.muted
                font.pixelSize: 11
                elide: Text.ElideRight
            }
        }
        Rectangle {
            visible: !notice.iconOnly
            implicitWidth: 6
            implicitHeight: 6
            radius: 3
            color: notice.tint
            Accessible.ignored: true
        }
    }
}
