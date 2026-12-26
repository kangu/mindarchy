import QtQuick
import "inset" as Inset
import QtQuick.Controls.Basic
import QtQuick.Layouts

QtObject {
    component Glyph: Image {
        required property string path
        required property color ink
        property int size: 20
        sourceSize: Qt.size(size, size)
        source: "data:image/svg+xml," + encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="'
            + ink + '" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="' + path + '"/></svg>')
        Accessible.ignored: true
    }

    component Heading: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: palette.windowText
        font.pixelSize: 14
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
    }

    component Hint: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        color: palette.placeholderText
        font.pixelSize: 13
        wrapMode: Text.Wrap
        lineHeight: 1.15
    }

    component Push: Inset.Button {
        // Match the height of the text fields in invitation and account forms.
        implicitHeight: compact ? 32 : 40
        focusPolicy: Qt.StrongFocus
        Keys.onReturnPressed: function(event) { if (!event.isAutoRepeat) { if (checkable) toggle(); clicked() } }
        Keys.onEnterPressed: function(event) { if (!event.isAutoRepeat) { if (checkable) toggle(); clicked() } }
    }

    component Field: TextField {
        id: field
        property bool grouped: false
        Layout.fillWidth: true
        Layout.minimumWidth: 60
        implicitHeight: grouped ? 46 : 40
        leftPadding: 12
        rightPadding: 12
        selectByMouse: true
        font.pixelSize: 14
        color: palette.text
        placeholderTextColor: palette.placeholderText
        background: Rectangle {
            radius: 9
            color: field.grouped ? "transparent" : field.palette.base
            border.width: field.activeFocus ? 2 : field.grouped ? 0 : 1
            border.color: field.activeFocus ? field.palette.highlight : field.palette.mid
        }
    }

    component Choice: Inset.ComboBox {
        implicitHeight: 40
        font.pixelSize: 14
    }

    component Segment: Inset.TabButton {}

    component Avatar: Control {
        id: avatar
        required property string name
        property bool pending: false
        implicitWidth: 34
        implicitHeight: 34
        background: Rectangle {
            radius: width / 2
            color: avatar.pending ? "transparent" : avatar.palette.alternateBase
            border.color: avatar.pending ? avatar.palette.mid : "transparent"
        }
        contentItem: Text {
            text: {
                const words = avatar.name.trim().split(/\s+/)
                return ((words[0].charAt(0) || "?") + (words.length > 1 ? words[words.length - 1].charAt(0) : "")).toUpperCase()
            }
            color: avatar.pending ? avatar.palette.placeholderText : avatar.palette.windowText
            font.pixelSize: 13
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        Accessible.ignored: true
    }
}
