import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColumnLayout {
    id: account
    required property var sheet
    readonly property var service: sheet.service
    readonly property bool signingIn: sheet.pending === "signin" || (service && service.reconnecting && !sheet.signedIn)
    readonly property var servers: service ? service.presets.concat(["Custom address…"]) : []
    readonly property bool custom: serverBox.currentIndex === servers.length - 1
    readonly property string selectedServer: custom ? customUrl.text.trim() : serverBox.currentText
    readonly property bool changed: service && selectedServer.length > 0
                                   && selectedServer.replace(/\/+$/, "") !== service.serverUrl.replace(/\/+$/, "")
    spacing: 16

    function focusFirst() {
        if (sheet.settingsExpanded) serverBox.forceActiveFocus(Qt.TabFocusReason)
        else username.forceActiveFocus()
    }
    function clearPassword() {
        password.clear()
        reveal.checked = false
    }
    function showSettings() {
        const index = service.presets.indexOf(service.serverUrl)
        serverBox.currentIndex = index < 0 ? servers.length - 1 : index
        customUrl.text = index < 0 ? service.serverUrl : ""
        sheet.resetFeedback()
        sheet.settingsExpanded = true
        focusFirst()
    }
    function useServer() {
        if (!connectButton.enabled) return
        sheet.resetFeedback()
        if (!service.chooseServer(selectedServer)) {
            if (!sheet.feedback) sheet.say("Enter a server address such as https://share.example.com.", true)
            if (custom) customUrl.forceActiveFocus()
            return
        }
        clearPassword()
        username.clear()
        sheet.back()
    }

    ColumnLayout {
        visible: !account.sheet.settingsExpanded
        Layout.fillWidth: true
        spacing: 16
        RowLayout {
            Layout.fillWidth: true
            spacing: 6
            ShareControls.Hint {
                objectName: "shareServerName"
                text: account.sheet.serverHost
                elide: Text.ElideMiddle
                maximumLineCount: 1
                wrapMode: Text.NoWrap
            }
            ShareControls.Push {
                objectName: "shareSettingsToggle"
                compact: true
                flat: true
                text: "Change server…"
                enabled: !account.sheet.pending
                onClicked: account.showSettings()
            }
        }
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: credentials.implicitHeight + 2
            color: account.sheet.palette.base
            border.color: account.sheet.palette.mid
            radius: 11
            ColumnLayout {
                id: credentials
                x: 1
                y: 1
                width: parent.width - 2
                spacing: 0
                enabled: !account.signingIn
                ShareControls.Field {
                    id: username
                    objectName: "shareSignInAccount"
                    grouped: true
                    leftPadding: 112
                    Accessible.name: "Username"
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onAccepted: password.forceActiveFocus()
                    Label {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Username"
                        color: account.sheet.ink
                        font.pixelSize: 14
                    }
                }
                Rectangle { Layout.fillWidth: true; Layout.leftMargin: 14; implicitHeight: 1; color: account.sheet.palette.mid }
                ShareControls.Field {
                    id: password
                    objectName: "shareSignInPassword"
                    grouped: true
                    leftPadding: 112
                    rightPadding: reveal.width + 10
                    echoMode: reveal.checked ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                    Accessible.name: "Password"
                    onAccepted: if (signIn.enabled) signIn.clicked()
                    Label {
                        x: 14
                        anchors.verticalCenter: parent.verticalCenter
                        text: "Password"
                        color: account.sheet.ink
                        font.pixelSize: 14
                    }
                    ShareControls.Push {
                        id: reveal
                        objectName: "shareRevealPassword"
                        anchors.right: parent.right
                        anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        flat: true
                        compact: true
                        checkable: true
                        text: checked ? "Hide" : "Show"
                        Accessible.name: checked ? "Hide password" : "Show password"
                        onClicked: password.forceActiveFocus()
                    }
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ShareControls.Hint {
                text: account.service && account.service.rememberedLogin
                      ? "Your login is saved on this device."
                      : "Use the account your server administrator gave you. Mindarchy remembers it on this device."
            }
            ShareControls.Push {
                objectName: "shareForgetLogin"
                text: "Forget login"
                visible: account.service && account.service.rememberedLogin
                flat: true
                compact: true
                enabled: !account.sheet.pending
                onClicked: { account.clearPassword(); account.sheet.resetFeedback(); account.service.signOut() }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            ShareControls.Push {
                visible: account.sheet.sharingActive && !account.sheet.libraryOnly
                text: "Stop syncing…"
                compact: true
                flat: true
                enabled: !account.sheet.pending
                onClicked: {
                    account.sheet.resetFeedback()
                    account.sheet.confirmStop = true
                    account.sheet.focusFirst()
                }
            }
            Item { Layout.fillWidth: true }
            ShareControls.Push {
                objectName: "shareCancelSignIn"
                text: "Cancel"
                onClicked: account.sheet.close()
            }
            ShareControls.Push {
                id: signIn
                objectName: "shareSignIn"
                text: account.sheet.pending === "signin" ? "Signing in…" : account.signingIn ? "Connecting…" : "Sign in"
                highlighted: true
                enabled: account.service && !account.signingIn && !account.sheet.pending
                         && username.text.trim().length > 0 && password.length > 0
                onClicked: {
                    account.sheet.begin("signin")
                    reveal.checked = false
                    account.service.signIn(username.text.trim(), password.text)
                }
            }
        }
    }

    ColumnLayout {
        visible: account.sheet.settingsExpanded
        Layout.fillWidth: true
        spacing: 14
        RowLayout {
            visible: account.sheet.signedIn
            Layout.fillWidth: true
            spacing: 10
            ShareControls.Avatar { name: account.sheet.userName }
            ColumnLayout {
                spacing: 2
                ShareControls.Heading { text: account.sheet.userName; maximumLineCount: 1; elide: Text.ElideRight }
                ShareControls.Hint { text: account.sheet.serverHost; maximumLineCount: 1; elide: Text.ElideMiddle }
            }
            ShareControls.Push {
                objectName: "shareSignOut"
                compact: true
                text: "Sign out"
                enabled: !account.sheet.pending
                onClicked: {
                    account.clearPassword()
                    account.sheet.resetFeedback()
                    account.service.signOut()
                    account.sheet.back()
                }
            }
        }
        ShareControls.Heading { visible: account.sheet.signedIn; text: "Sharing server"; Layout.topMargin: 6 }
        ShareControls.Choice {
            id: serverBox
            objectName: "shareServerBox"
            model: account.servers
            Accessible.name: "Sharing server"
            Layout.fillWidth: true
            onActivated: if (account.custom) customUrl.forceActiveFocus()
        }
        ShareControls.Field {
            id: customUrl
            objectName: "shareCustomUrl"
            visible: account.custom
            placeholderText: "https://share.example.com"
            Accessible.name: "Custom server address"
            inputMethodHints: Qt.ImhUrlCharactersOnly
            onAccepted: account.useServer()
        }
        ShareControls.Hint {
            text: account.sheet.sharingActive && account.changed
                  ? "Changing servers stops sync for this copy. Other people keep their access on the current server."
                  : "Each server has its own accounts and maps. You can switch back to your saved login."
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            ShareControls.Push { text: "Back"; onClicked: account.sheet.back() }
            ShareControls.Push {
                id: connectButton
                objectName: "shareConnect"
                text: account.sheet.sharingActive && account.changed ? "Stop sync and switch" : "Use server"
                highlighted: true
                enabled: account.changed && !account.sheet.pending
                onClicked: account.useServer()
            }
        }
    }
}
