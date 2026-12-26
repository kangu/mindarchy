import QtQuick
import QtQuick.Controls.Basic as Basic

Basic.Menu {
    implicitWidth: 258
    padding: 6
    margins: 9
    overlap: -3
    font.family: Style.family
    font.pixelSize: 14
    delegate: MenuItem { objectName: subMenu ? subMenu.objectName + "Entry" : "" }
    background: Surface {}
}
