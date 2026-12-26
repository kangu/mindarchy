import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.CheckBox {
    id: control
    implicitHeight: Math.max(32, implicitContentHeight + 8)
    horizontalPadding: 2
    verticalPadding: 4
    spacing: 8
    font.family: Style.family
    font.pixelSize: 13
    palette.windowText: Style.ink
    hoverEnabled: true
    opacity: enabled ? 1 : .45
    indicator: Rectangle {
        implicitWidth: 18; implicitHeight: 18
        x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
        y: (control.height - height) / 2
        radius: 5
        color: control.checked ? Style.accent : control.down ? Style.pressed : control.hovered ? Style.hover : Style.well
        border.color: control.checked ? Style.accent : control.visualFocus || control.hovered ? Style.focus : Style.muted
        Text {
            anchors.centerIn: parent
            text: "✓"; visible: control.checked
            color: Style.accentInk; font.pixelSize: 13; font.bold: true
        }
        Rectangle {
            visible: control.visualFocus
            anchors.fill: parent; anchors.margins: -2
            color: "transparent"; radius: 7; border.color: Style.focus
        }
    }
}
