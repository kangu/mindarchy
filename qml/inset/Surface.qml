import QtQuick

Rectangle {
    id: surface
    radius: 13
    color: Style.surface
    border.color: Style.line
    // A soft edge also works on the software scene graph.
    Repeater {
        model: 4
        Rectangle {
            required property int index
            anchors.fill: parent
            anchors.margins: -1 - index * 2
            radius: surface.radius + index * 2
            z: -1
            color: "transparent"
            border.width: 2
            border.color: Qt.alpha("#060818", (Style.dark ? .15 : .075) / (index + 1))
        }
    }
}
