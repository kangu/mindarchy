import QtQuick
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
    component Action: Button {
        required property string iconName
        implicitWidth: 28; implicitHeight: 32; padding: 6
        hoverEnabled: true
        Accessible.name: text
        ToolTip.visible: hovered || activeFocus
        ToolTip.text: text
        background: Rectangle {
            radius: 6
            color: parent.down ? (ShellTheme.colors["#35505a"] || "#35505a") : parent.checked ? (ShellTheme.colors["#29463f"] || "#29463f") : parent.hovered ? (ShellTheme.colors["#2a3d48"] || "#2a3d48") : "transparent"
            border.width: parent.checked || parent.activeFocus ? 1 : 0
            border.color: (ShellTheme.colors["#70d8c4"] || "#70d8c4")
        }
        icon.source: "icons/" + iconName + ".svg"
        icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee")
        display: AbstractButton.IconOnly
    }
    RowLayout {
        Layout.fillWidth: true; spacing: 4
        Label { text: "DATE"; Layout.fillWidth: true; color: (ShellTheme.colors["#81939f"] || "#81939f"); font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true }
        Action {
            objectName: "dateNodeWeek"; iconName: "calendar-week"; text: "Week"; checked: panel.settings.view==="week"
            onClicked: { if(panel.commitEditor("")) controller.configureDateNode(controller.selectedId,"week",panel.settings.anchor) }
        }
        Action {
            objectName: "dateNodeMonth"; iconName: "calendar-days"; text: "Month"; checked: panel.settings.view==="month"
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
        ToolButton {
            objectName: "dateMonthPrev"; icon.source: "qrc:/qml/icons/chevron-left.svg"
            icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 16; icon.height: 16
            implicitWidth: 28; implicitHeight: 32
            Accessible.name: "Previous month"; display: AbstractButton.IconOnly
            onClicked: { if(panel.commitEditor("")) controller.shiftDateNode(controller.selectedId,-1) }
        }
        Button {
            id: monthTitle
            objectName: "dateMonthTitle"; Layout.fillWidth: true
            implicitHeight: 32; hoverEnabled: true
            text: panel.settings.title
            Accessible.name: "Choose month"
            Accessible.description: "Open the month picker"
            onClicked: monthPicker.open()
            background: Rectangle {
                radius: 6
                color: parent.down ? (ShellTheme.colors["#35505a"] || "#35505a") : parent.hovered || parent.activeFocus ? (ShellTheme.colors["#2a3d48"] || "#2a3d48") : "transparent"
                border.width: parent.activeFocus ? 1 : 0
                border.color: (ShellTheme.colors["#70d8c4"] || "#70d8c4")
            }
            contentItem: Label { text: monthTitle.text; color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); font.pixelSize: 14; font.bold: true; horizontalAlignment: Text.AlignHCenter }
        }
        ToolButton {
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
        ComboBox {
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
        background: Rectangle {
            color: (ShellTheme.colors["#17232c"] || "#17232c")
            radius: 12
            border.color: (ShellTheme.colors["#40545f"] || "#40545f")
        }
        header: Label { text: "CHOOSE MONTH"; color: (ShellTheme.colors["#94a9b7"] || "#94a9b7"); font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true; padding: 16; bottomPadding: 0 }
        contentItem: ColumnLayout {
            spacing: 10
            RowLayout {
                Layout.fillWidth: true
                ToolButton {
                    objectName: "dateMonthPickerPrevYear"; icon.source: "qrc:/qml/icons/chevron-left.svg"
                    icon.color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); icon.width: 14; icon.height: 14
                    implicitWidth: 28; implicitHeight: 28
                    Accessible.name: "Previous year"; display: AbstractButton.IconOnly
                    enabled: monthPicker.pickerYear > 1
                    onClicked: monthPicker.pickerYear = Math.max(1, monthPicker.pickerYear - 1)
                }
                Label { text: String(monthPicker.pickerYear); color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); font.pixelSize: 16; font.bold: true; Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter }
                ToolButton {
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
                    Button {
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
                        background: Rectangle {
                            radius: 6
                            color: parent.down ? (ShellTheme.colors["#35505a"] || "#35505a")
                                : monthPicker.pickerYear === panel.anchorYear && (index + 1) === panel.anchorMonth ? (ShellTheme.colors["#29463f"] || "#29463f")
                                : parent.hovered || parent.activeFocus ? (ShellTheme.colors["#2a3d48"] || "#2a3d48")
                                : (ShellTheme.colors["#22313b"] || "#22313b")
                            border.width: parent.hovered || parent.activeFocus ? 1 : 0
                            border.color: (ShellTheme.colors["#70d8c4"] || "#70d8c4")
                        }
                        contentItem: Label { text: modelData; color: (ShellTheme.colors["#e0e9ee"] || "#e0e9ee"); font.pixelSize: 12; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button { objectName: "dateMonthPickerCancel"; text: "Cancel"; implicitHeight: 30; onClicked: monthPicker.close() }
            }
        }
    }
}
