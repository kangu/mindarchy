import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.TabButton {
    id: tab
    implicitHeight: 34
    padding: 3
    spacing: 4
    font.family: Style.family
    font.pixelSize: 13
    font.weight: checked ? Font.DemiBold : Font.Medium
    palette.windowText: Style.ink
    palette.brightText: Style.muted
    icon.width: 16
    icon.height: 16
    icon.color: checked ? Style.ink : Style.muted
    hoverEnabled: true
    background: Rectangle {
        radius: 7
        color: tab.down ? Style.pressed : tab.checked ? (Style.dark ? Style.hover : Style.surface)
            : tab.hovered ? Style.surface : "transparent"
        border.width: tab.visualFocus || tab.checked ? 1 : 0
        border.color: tab.visualFocus ? Style.focus : Style.line
    }
}
