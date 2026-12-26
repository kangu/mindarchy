import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.SpinBox {
    id: control
    implicitHeight: 32
    font.family: Style.family
    font.pixelSize: 13
    palette.text: Style.ink
    hoverEnabled: true
    opacity: enabled ? 1 : .45
    component Step: Rectangle {
        required property bool increase
        readonly property bool down: increase ? control.up.pressed : control.down.pressed
        readonly property bool hovered: increase ? control.up.hovered : control.down.hovered
        implicitWidth: 28
        height: control.height - 4
        x: increase !== control.mirrored ? control.width - width - 2 : 2
        y: 2; radius: 6
        color: down ? Style.pressed : hovered ? Style.hover : "transparent"
        Text {
            anchors.centerIn: parent
            text: parent.increase ? "+" : "−"
            color: enabled ? Style.ink : Style.muted; font.pixelSize: 17
        }
    }
    up.indicator: Step { increase: true }
    down.indicator: Step { increase: false }
    background: Rectangle {
        radius: Style.radius
        color: Style.surface
        border.color: control.activeFocus ? Style.focus : Style.line
    }
}
