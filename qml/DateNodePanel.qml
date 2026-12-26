import QtQuick
import "inset" as Inset
import Mindarchy 1.0
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: panel
    required property var controller
    required property var canvas
    required property var commitEditor
    readonly property var settings: controller.selectedCalendar
    readonly property bool monthMode: settings.view === "month"
    readonly property var anchorParts: (settings.anchor || "").split("-")
    readonly property int anchorYear: anchorParts.length >= 2 ? parseInt(anchorParts[0]) : 2026
    readonly property int anchorMonth: anchorParts.length >= 2 ? parseInt(anchorParts[1]) : 1
    spacing: 8
    component Action: Inset.Button {
        required property string iconName
        property bool showLabel: false
        compact: true; flat: true
        implicitWidth: showLabel ? implicitContentWidth + 18 : 28
        horizontalPadding: showLabel ? 8 : 4
        Accessible.name: text
        ToolTip.visible: hovered || activeFocus
        ToolTip.text: text
        icon.source: "qrc:/qml/icons/" + iconName + ".svg"
        display: showLabel ? AbstractButton.TextBesideIcon : AbstractButton.IconOnly
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 4
        Label { text: "DATE"; Layout.fillWidth: true; color: (ShellTheme.colors["#81939f"] || "#81939f"); font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true }
        Action {
            showLabel: true; objectName: "dateNodeWeek"; iconName: "calendar-week"; text: "Week"; checked: panel.settings.view==="week"
            onClicked: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,"week",panel.settings.anchor) }
        }
        Action {
            showLabel: true; objectName: "dateNodeMonth"; iconName: "calendar-days"; text: "Month"; checked: panel.settings.view==="month"
            onClicked: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,"month",panel.settings.anchor) }
        }
    }
    Label { visible: !panel.monthMode; text: panel.settings.title; Layout.fillWidth: true; wrapMode: Text.Wrap }
    RowLayout {
        visible: !panel.monthMode
        Layout.fillWidth: true; spacing: 2
        TextField {
            objectName: "dateNodeAnchor"; Layout.fillWidth: true; Layout.minimumWidth: 100; Layout.preferredWidth: 100
            implicitHeight: 32; leftPadding: 6; rightPadding: 6; font.pixelSize: 11
            text: panel.settings.anchor; placeholderText: "YYYY-MM-DD"; selectByMouse: true
            Accessible.name: "Date within displayed week or month"
            onEditingFinished: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,panel.settings.view,text) }
        }
        Action { objectName: "dateNodeToday"; iconName: "calendar-today"; text: "Today"
            onClicked: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,panel.settings.view,Qt.formatDate(new Date(),"yyyy-MM-dd")) } }
    }
    RowLayout {
        visible: panel.monthMode
        Layout.fillWidth: true; spacing: 2
        Inset.ToolButton {
            objectName: "dateMonthPrev"; icon.source: "qrc:/qml/icons/chevron-left.svg"
            icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 16; icon.height: 16
            implicitWidth: 28; implicitHeight: 32
            Accessible.name: "Previous month"; display: AbstractButton.IconOnly
            onClicked: { if(panel.commitEditor("")) controller.shiftDateNode(controller.selectedId,-1) }
        }
        Inset.Button {
            id: monthTitle
            objectName: "dateMonthTitle"; Layout.fillWidth: true
            implicitHeight: 32; hoverEnabled: true
            text: panel.settings.title
            Accessible.name: "Choose month"
            Accessible.description: "Open the month picker"
            onClicked: monthPicker.open()
            compact: true; flat: true; font.bold: true; horizontalPadding: 3
        }
        Inset.ToolButton {
            objectName: "dateMonthNext"; icon.source: "qrc:/qml/icons/chevron-right.svg"
            icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 16; icon.height: 16
            implicitWidth: 28; implicitHeight: 32
            Accessible.name: "Next month"; display: AbstractButton.IconOnly
            onClicked: { if(panel.commitEditor("")) controller.shiftDateNode(controller.selectedId,1) }
        }
        Action { objectName: "dateNodeToday"; iconName: "calendar-today"; text: "Today"
            onClicked: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,panel.settings.view,Qt.formatDate(new Date(),"yyyy-MM-dd")) } }
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 4
        Inset.ComboBox {
            id: day; objectName: "dateNodeDay"; Layout.fillWidth: true; Layout.minimumWidth: 0; Layout.preferredWidth: 140
            implicitHeight: 32; font.pixelSize: 11
            model: panel.settings.days; textRole: "label"; valueRole: "date"; Accessible.name: "Calendar day"
        }
        Action { text: "Edit selected day"; iconName: "pencil"; objectName: "dateNodeEditDay"; enabled: day.currentIndex>=0
            onClicked: { if(panel.commitEditor("")) canvas.editDateEntry(controller.selectedId,day.currentValue) } }
    }
    Dialog {
        id: monthPicker
        objectName: "dateMonthPicker"
        parent: Overlay.overlay
        modal: true
        title: "Choose month"
        property int pickerYear: panel.anchorYear
        width: parent ? Math.max(0, Math.min(300, parent.width - 32)) : 300
        x: parent ? (parent.width - width) / 2 : 0
        y: parent ? (parent.height - height) / 2 : 0
        padding: 16
        onOpened: { pickerYear = panel.anchorYear }
        background: Inset.Surface {}
        header: Label { text: "CHOOSE MONTH"; color: (ShellTheme.colors["#94a9b7"] || "#94a9b7"); font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true; padding: 16; bottomPadding: 0 }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                Inset.ToolButton {
                    objectName: "dateMonthPickerPrevYear"; icon.source: "qrc:/qml/icons/chevron-left.svg"
                    icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 14; icon.height: 14
                    implicitWidth: 28; implicitHeight: 28
                    Accessible.name: "Previous year"; display: AbstractButton.IconOnly
                    enabled: monthPicker.pickerYear > 1
                    onClicked: monthPicker.pickerYear = Math.max(1, monthPicker.pickerYear - 1)
                }
                Label { text: String(monthPicker.pickerYear); color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); font.pixelSize: 16; font.bold: true; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter }
                Inset.ToolButton {
                    objectName: "dateMonthPickerNextYear"; icon.source: "qrc:/qml/icons/chevron-right.svg"
                    icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 14; icon.height: 14
                    implicitWidth: 28; implicitHeight: 28
                    Accessible.name: "Next year"; display: AbstractButton.IconOnly
                    enabled: monthPicker.pickerYear < 9999
                    onClicked: monthPicker.pickerYear = Math.min(9999, monthPicker.pickerYear + 1)
                }
            }
            GridLayout {
                columns: 3; rowSpacing: 6; columnSpacing: 6; Layout.fillWidth: true
                Repeater {
                    model: ["January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"]
                    Inset.Button {
                        required property string modelData
                        required property int index
                        objectName: "dateMonth_" + (index + 1)
                        Layout.fillWidth: true; implicitHeight: 30
                        hoverEnabled: true
                        Accessible.name: modelData
                        Accessible.role: Accessible.RadioButton
                        Accessible.checked: monthPicker.pickerYear === panel.anchorYear && (index + 1) === panel.anchorMonth
                        onClicked: {
                            var m = index + 1
                            var iso = monthPicker.pickerYear + "-" + String(m).padStart(2, "0") + "-01"
                            if (panel.commitEditor("")) {
                                if (controller.configureDateNode(controller.selectedId, "month", iso)) monthPicker.close()
                            }
                        }
                        compact: true; flat: true; horizontalPadding: 4; checked: Accessible.checked
                        Layout.preferredWidth: 0
                        text: modelData
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Inset.Button { objectName: "dateMonthPickerCancel"; text: "Cancel"; implicitHeight: 30; onClicked: monthPicker.close() }
            }
        }
    }
}
