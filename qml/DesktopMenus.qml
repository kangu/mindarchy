import QtQuick
import "inset" as Inset
import QtQuick.Controls

Item {
    id: menus
    required property var host
    required property var controller
    required property var shortcutsWindow
    property var agentSettings
    readonly property var updater: (typeof appUpdater !== "undefined") ? appUpdater : null
    property alias fileMenu: fileMenu
    property alias windowMenu: windowMenu
    property alias helpMenu: helpMenu
    readonly property bool popupOpen: recentMenu.opened || fileMenu.opened || windowMenu.opened || helpMenu.opened
    signal commandChosen()
    signal menusClosed()
    signal handoffSettingsRequested()
    function closeMenus() { recentMenu.close(); fileMenu.close(); windowMenu.close(); helpMenu.close() }
    function tabLabel(action, fallback) {
        const entries = controller.tabShortcutHelp
        for (let entry of entries) if (entry.action === action) return entry.label + "\t" + entry.shortcut
        return fallback
    }
    function cycle(direction) { controller.cycleApplicationWindow(direction) }
    Inset.Menu {
        id: fileMenu; objectName: "desktopFileMenu"; title: qsTr("&File"); implicitWidth: 294; icon.source: "qrc:/qml/icons/files.svg"
        onClosed: menus.menusClosed()
        Inset.MenuItem { objectName: "desktopNewAction"; text: menus.tabLabel("window", qsTr("Welcome Window")); onTriggered: { menus.commandChosen(); controller.newDocumentRequested() } }
        Inset.MenuItem { text: menus.tabLabel("new", qsTr("New Tab")); onTriggered: { menus.commandChosen(); controller.tabActionRequested("new",0) } }
        Inset.MenuItem { text: qsTr("&Open…"); hint: "Ctrl+O"; onTriggered: { menus.commandChosen(); host.openDocumentMenu() } }
        RecentMenu {
            id: recentMenu; objectName: "desktopRecentMenu"
            controller: menus.controller
            actionPrefix: ""
            onChosen: function(path) {
                menus.commandChosen()
                if (menus.host.welcomeVisible || menus.host.commitEditor("")) menus.controller.requestOpenDocument(path)
            }
            onCleared: { menus.commandChosen(); menus.host.refreshWelcome() }
        }
        Inset.MenuItem { text: qsTr("&Save"); hint: "Ctrl+S"; onTriggered: { menus.commandChosen(); host.saveDocument(false) } }
        Inset.Separator {}
        Inset.MenuItem { text: menus.tabLabel("close", qsTr("Close Document")); onTriggered: { menus.commandChosen(); host.requestClose(true,false) } }
        Inset.MenuItem { text: qsTr("E&xit Mindarchy"); hint: "Ctrl+Q"; onTriggered: { menus.commandChosen(); controller.quitRequested() } }
    }
    Inset.Menu {
        id: windowMenu; objectName: "desktopWindowMenu"; title: qsTr("&Window"); implicitWidth: 340; icon.source: "qrc:/qml/icons/window.svg"
        property var openWindows: []
        onAboutToShow: openWindows=controller.applicationWindows()
        onClosed: menus.menusClosed()
        Inset.MenuItem { text: qsTr("Minimize"); onTriggered: { menus.commandChosen(); host.showMinimized() } }
        Inset.MenuItem { text: qsTr("Zoom"); onTriggered: { menus.commandChosen(); host.visibility===Window.Maximized ? host.showNormal() : host.showMaximized() } }
        Inset.MenuItem {
            text: qsTr("Center"); enabled: Qt.platform.os !== "linux"
            onTriggered: { menus.commandChosen(); host.x=host.screen.virtualX+(host.screen.width-host.width)/2; host.y=host.screen.virtualY+(host.screen.height-host.height)/2 }
        }
        Inset.MenuItem { text: host.visibility===Window.FullScreen ? qsTr("Exit Full Screen") : qsTr("Enter Full Screen"); onTriggered: { menus.commandChosen(); host.visibility===Window.FullScreen ? host.showNormal() : host.showFullScreen() } }
        Inset.Separator {}
        Inset.MenuItem { text: qsTr("Next Window"); enabled: windowMenu.openWindows.length>1; onTriggered: { menus.commandChosen(); menus.cycle(1) } }
        Inset.MenuItem { text: qsTr("Previous Window"); enabled: windowMenu.openWindows.length>1; onTriggered: { menus.commandChosen(); menus.cycle(-1) } }
        Inset.Separator {}
        Inset.MenuItem { text: menus.tabLabel("previous", qsTr("Show Previous Tab")); enabled: host.documentTabs.length>1; onTriggered: controller.tabActionRequested("previous",0) }
        Inset.MenuItem { text: menus.tabLabel("next", qsTr("Show Next Tab")); enabled: host.documentTabs.length>1; onTriggered: controller.tabActionRequested("next",0) }
        Inset.MenuItem { text: qsTr("Move Tab to New Window"); enabled: host.documentTabs.length>1; onTriggered: controller.tabActionRequested("detach",0) }
        Inset.MenuItem { text: qsTr("Merge All Windows"); enabled: host.canMergeWindows; onTriggered: controller.tabActionRequested("merge",0) }
        Inset.Separator {}
        Inset.MenuItem { text: qsTr("Bring All to Front"); enabled: windowMenu.openWindows.length>0; onTriggered: { menus.commandChosen(); for(let entry of windowMenu.openWindows) controller.activateApplicationWindow(entry.pid) } }
        Inset.Separator { visible: windowMenu.openWindows.length>0 }
        Instantiator {
            model: windowMenu.openWindows
            delegate: Inset.MenuItem {
                required property var modelData
                text: modelData.title.replace(/&/g, "&&"); checkable: true; checked: modelData.current || false
                onTriggered: { menus.commandChosen(); controller.activateApplicationWindow(modelData.pid) }
            }
            onObjectAdded: function(index,object) { windowMenu.insertItem(15+index,object) }
            onObjectRemoved: function(index,object) { windowMenu.removeItem(object) }
        }
    }
    Inset.Menu {
        id: helpMenu; objectName: "desktopHelpMenu"; title: qsTr("&Help"); icon.source: "qrc:/qml/icons/help.svg"
        onClosed: menus.menusClosed()
        Inset.MenuItem {
            objectName: "desktopKeyboardShortcutsAction"; text: qsTr("Keyboard &Shortcuts")
            onTriggered: { menus.commandChosen(); shortcutsWindow.show(); shortcutsWindow.raise(); shortcutsWindow.requestActivate() }
        }
        Inset.Separator { visible: menus.updater !== null }
        Inset.MenuItem {
            objectName: "checkForUpdatesAction"; visible: menus.updater !== null
            implicitHeight: menus.updater !== null ? Inset.Style.rowHeight : 0
            text: qsTr("Check for &Updates…")
            onTriggered: { menus.commandChosen(); if (menus.updater) menus.updater.checkNow() }
        }
        Inset.Separator { visible: !!menus.agentSettings }
        Inset.MenuItem {
            objectName: "codingAgentHandoffAction"; visible: !!menus.agentSettings
            implicitHeight: menus.agentSettings ? Inset.Style.rowHeight : 0
            text: qsTr("Coding Agent Handoff…")
            onTriggered: { menus.commandChosen(); menus.handoffSettingsRequested() }
        }
    }
}
