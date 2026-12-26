import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls.impl as Impl
import QtQuick.Layouts

Basic.MenuItem {
    id: row
    property string hint: text.split("\t")[1] || ""
    property bool destructive: false
    readonly property bool expanded: !!subMenu && subMenu.visible
    readonly property bool active: highlighted || hovered || visualFocus
    readonly property string caption: text.split("\t")[0].replace(/&(&?)/g, "$1")
    readonly property color labelColor: expanded ? Style.selectedInk : destructive && active ? Style.danger : Style.ink
    implicitHeight: Style.rowHeight
    implicitWidth: implicitContentWidth + leftPadding + rightPadding
    horizontalPadding: 10
    verticalPadding: 0
    opacity: enabled ? 1 : .45
    font.family: Style.family
    font.pixelSize: 14
    font.weight: expanded ? Font.DemiBold : Font.Medium
    hoverEnabled: true
    arrow: null
    indicator: null
    background: Rectangle {
        radius: 7
        color: row.expanded ? Style.selected : row.down ? Style.pressed : row.active ? Style.hover : "transparent"
        border.width: row.visualFocus ? 1 : 0
        border.color: Style.focus
    }
    contentItem: RowLayout {
        spacing: 10
        Impl.ColorImage {
            visible: source.toString().length > 0
            source: row.icon.source
            color: row.expanded ? Style.selectedInk : Style.foreground
            sourceSize: Qt.size(18,18)
            Layout.preferredWidth: 18; Layout.preferredHeight: 18
        }
        Text {
            text: row.caption; textFormat: Text.PlainText
            font: row.font; color: row.labelColor
            Layout.fillWidth: true; elide: Text.ElideRight
        }
        Row {
            visible: row.hint.length > 0
            spacing: 3
            Repeater {
                model: row.hint.length > 1 ? row.hint.split("+") : row.hint ? [row.hint] : []
                Rectangle {
                    required property string modelData
                    implicitHeight: 19; implicitWidth: Math.max(19, key.implicitWidth + 8)
                    radius: 5; color: Style.hover; border.color: Style.line
                    Text {
                        id: key; anchors.centerIn: parent
                        text: parent.modelData; color: Style.muted
                        font.family: Style.family; font.pixelSize: 11; font.weight: Font.Medium
                    }
                }
            }
        }
        Text { visible: row.checked; text: "✓"; color: Style.focus; font.pixelSize: 15 }
        Impl.ColorImage {
            visible: !!row.subMenu
            source: "qrc:/qml/icons/chevron-right.svg"
            sourceSize: Qt.size(16,16); color: row.expanded ? Style.selectedInk : Style.muted
            mirror: row.mirrored || (!!row.subMenu && !!row.menu && row.menu.opened && !!row.Window.window
                && row.mapToItem(null, row.width, 0).x + row.subMenu.implicitWidth > row.Window.window.width)
        }
    }
}
