import QtQuick
QtObject {
    property bool signedIn: true
    property bool canInvite: true
    property bool accessRemoved: false
    property bool reconnecting: false
    property bool rememberedLogin: true
    property string accountName: "acct_test"
    property string displayName: "Ada"
    property string shareStatus: "Saved"
    property string role: "owner"
    property string mapId: "map-test"
    property string invitationCode: "invite-test-code"
    property bool automaticInvitationDelivery: true
    property string serverUrl: "https://share.mindarchy.xyz"
    property var presets: ["https://share.mindarchy.xyz","http://localhost:8080"]
    property var sharedMaps: []
    property var unreadSharedMaps: []
    property var pendingInvitations: []
    property string accountNotice: ""
    property string linkWarning: ""
    property string mapsError: ""
    property bool mapsLoading: false
    property bool membersLoading: false
    property string membersError: ""
    property var members: [
        {accountId: "acct_test", name: "Ada", role: "owner"},
        {accountId: "acct_sam", name: "Sam Lee", role: "editor"},
        {accountId: "acct_bob", name: "Robin", role: "viewer", pending: true}
    ]
    property var invited: []
    property string accepted: ""
    property bool disconnected: false
    property int uploads: 0
    signal operationSucceeded(string action)
    signal operationFailed(string message)
    signal sharedMapOpened(string mapId, string title)
    signal sharedMapWindowRequested(string serverUrl, string mapId)
    function refreshSharedMaps() {}
    function refreshMembers() {}
    function cancelMapOpen() {}
    function shareCurrentMap() { uploads++ }
    function inviteOnMap(account, role) { invited = invited.concat([account + ":" + role]) }
    function acceptInvitation(token) { accepted = token }
    function disconnectSharing() { disconnected = true; mapId = ""; return true }
    function signOut() { signedIn = false; rememberedLogin = false }
    function canReplaceCurrentDocument() { return false }
    function openSharedMap(id) { sharedMapWindowRequested(serverUrl, id) }
}
