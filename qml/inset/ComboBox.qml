import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Controls.impl as Impl

Basic.ComboBox {
    id: control
    implicitHeight: Style.rowHeight
    font.family: Style.family
    font.pixelSize: 13
    hoverEnabled: true
    opacity: enabled ? 1 : .45
    palette.buttonText: Style.ink
    palette.text: Style.ink
    rightPadding: 32
    indicator: Impl.ColorImage {
        x: control.width - width - 10
        y: (control.height - height) / 2
        source: "qrc:/qml/icons/chevron-right.svg"
        sourceSize: Qt.size(16,16); rotation: control.down ? -90 : 90
        color: Style.muted
    }
    background: Rectangle {
        implicitWidth: 140
        radius: Style.radius
        color: control.hovered ? Style.hover : Style.surface
        border.color: control.down || control.visualFocus ? Style.focus : Style.line
    }
    delegate: Basic.ItemDelegate {
        id: option
        required property int index
        width: ListView.view.width
        implicitHeight: Style.rowHeight
        text: control.textAt(index)
        highlighted: control.highlightedIndex === index
        hoverEnabled: true
        horizontalPadding: 10
        contentItem: Text {
            text: option.text; textFormat: Text.PlainText
            rightPadding: 20; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            color: Style.ink; font: control.font
            Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                text: "✓"; color: Style.focus; visible: control.currentIndex === option.index }
        }
        background: Rectangle {
            radius: 7; color: option.down ? Style.pressed : option.highlighted || option.hovered ? Style.hover : "transparent"
        }
    }
    popup: Basic.Popup {
        y: control.height + 4
        width: control.width
        margins: 8; padding: 6
        implicitHeight: Math.min(contentItem.implicitHeight + 12, 380)
        background: Surface {}
        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            Basic.ScrollIndicator.vertical: Basic.ScrollIndicator {}
        }
    }
}
