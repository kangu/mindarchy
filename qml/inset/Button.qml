import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Button {
    id: control
    property bool destructive: false
    property bool compact: false
    property bool showFocusFeedback: visualFocus
    readonly property color labelColor: highlighted ? (enabled ? Style.accentInk : Style.muted) : destructive ? Style.danger
        : checked ? Style.selectedInk : Style.ink
    implicitHeight: compact ? 32 : Style.rowHeight
    implicitWidth: Math.max(compact ? 32 : 72, implicitContentWidth + leftPadding + rightPadding)
    horizontalPadding: compact ? 9 : 14
    verticalPadding: 4
    spacing: 7
    font.family: Style.family
    font.pixelSize: compact ? 13 : 14
    font.weight: highlighted || checked ? Font.DemiBold : Font.Medium
    hoverEnabled: true
    opacity: enabled || highlighted ? 1 : .45
    icon.width: 18
    icon.height: 18
    icon.color: labelColor
    palette.buttonText: labelColor
    palette.windowText: labelColor
    palette.brightText: labelColor
    palette.highlight: labelColor
    background: Rectangle {
        radius: Style.radius
        color: control.highlighted && !control.enabled ? Style.hover : control.highlighted
            ? Style.mix(Style.accent, Style.accentInk, control.down ? .15 : control.hovered ? .06 : 0)
            : control.destructive && (control.hovered || control.down) ? Style.mix(Style.surface, Style.danger, .13)
            : control.down ? Style.pressed : control.checked ? Style.selected : control.hovered ? Style.hover
            : control.flat ? "transparent" : Style.surface
        border.width: control.showFocusFeedback || control.checked ? 1 : 0
        border.color: control.showFocusFeedback ? Style.focus : Style.accent
        Rectangle {
            anchors.fill: parent
            visible: !control.flat && !control.highlighted && !parent.border.width
            radius: parent.radius
            color: "transparent"
            border.color: control.hovered ? Style.muted : Style.line
        }
        Rectangle {
            visible: control.showFocusFeedback
            anchors.fill: parent; anchors.margins: -2
            color: "transparent"; radius: parent.radius + 2
            border.color: Style.focus
        }
    }
}
