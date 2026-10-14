import QtQuick
import Mindarchy 1.0
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: panel
    required property var controller
    readonly property bool meeting: controller.selectedMeeting.date !== undefined
    // Fields are loaded per node (not bound) so an unfinished edit can be
    // committed to the node it was typed for before another node loads.
    property int loadedId: -1
    property bool dirty: false
    readonly property bool dateValid: /^\d{4}-\d{2}-\d{2}$/.test(date.text) && !isNaN(Date.parse(date.text))
    readonly property bool timeValid: time.text === "" || /^([01]\d|2[0-3]):[0-5]\d$/.test(time.text)
    visible: meeting
    spacing: 8
    function applyDetails() {
        if (!dirty || loadedId < 0 || !dateValid || !timeValid) return
        dirty = false
        controller.updateNodeMeeting(loadedId, date.text, time.text, attendees.text)
    }
    function sync() {
        if (loadedId === controller.selectedId && !dirty) {
            var details = controller.selectedMeeting
            if (!date.activeFocus) date.text = details.date || ""
            if (!time.activeFocus) time.text = details.time || ""
            if (!attendees.activeFocus) attendees.text = details.attendees || ""
            return
        }
        if (loadedId === controller.selectedId) return
        applyDetails()
        dirty = false
        loadedId = controller.selectedId
        var next = controller.selectedMeeting
        date.text = next.date || ""; time.text = next.time || ""; attendees.text = next.attendees || ""
    }
    Component.onCompleted: sync()
    Connections { target: panel.controller; function onChanged() { panel.sync() } }
    Label { text: "MEETING DETAILS"; color: (ShellTheme.colors["#81939f"] || "#81939f"); font.pixelSize: 10; font.letterSpacing: 1.3; font.bold: true }
    RowLayout {
        Layout.fillWidth: true
        TextField {
            id: date; objectName: "meetingDate"; Layout.fillWidth: true; Layout.preferredWidth: 130
            placeholderText: "YYYY-MM-DD"; selectByMouse: true
            Accessible.name: "Meeting date"
            onTextEdited: panel.dirty = true
            onEditingFinished: panel.applyDetails()
        }
        TextField {
            id: time; objectName: "meetingTime"; Layout.preferredWidth: 70
            placeholderText: "HH:mm"; selectByMouse: true
            Accessible.name: "Meeting time (optional)"
            onTextEdited: panel.dirty = true
            onEditingFinished: panel.applyDetails()
        }
    }
    TextField {
        id: attendees; objectName: "meetingAttendees"; Layout.fillWidth: true
        placeholderText: "Attendees"; selectByMouse: true
        Accessible.name: "Meeting attendees"
        onTextEdited: panel.dirty = true
        onEditingFinished: panel.applyDetails()
    }
    Label {
        objectName: "meetingValidation"
        visible: panel.meeting && (!panel.dateValid || !panel.timeValid)
        Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pixelSize: 11
        color: (ShellTheme.colors["#f08b83"] || "#f08b83")
        text: !panel.dateValid ? "Use a date like 2026-10-09. Changes save once the date is valid."
                               : "Use a 24-hour time like 14:30, or leave it empty."
    }
}
