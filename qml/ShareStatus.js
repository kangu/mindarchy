.pragma library

function roleLabel(role) {
    return role === "owner" ? "Owner" : role === "editor" ? "Can edit" : role === "viewer" ? "Can view" : ""
}

// Keep the toolbar short. The sheet has room for the reason and recovery steps.
function summary(signedIn, status, viewOnly) {
    if (!signedIn) return "Sign in"
    if (status === "Saved" || status === "Live") return viewOnly ? "View only" : "Live"
    if (status === "Syncing" || status === "Live · saving") return "Saving…"
    if (/^(Connecting|Online|Signed in)/.test(status)) return "Connecting…"
    if (/^(Offline|Shared · offline)/.test(status)) return "Offline"
    return "Check sync"
}

function detail(signedIn, status, viewOnly) {
    if (viewOnly) {
        if (status === "Saved" || status === "Live") return "View only · Live"
        return "View only · " + detail(signedIn, status, false)
    }
    if (!signedIn) return "Sign in to resume syncing."
    if (status === "Saved") return "Live · Saved to server"
    if (status === "Live") return "Live · Syncing changes"
    if (status === "Live · saving" || status === "Syncing") return "Saving changes…"
    if (/^(Connecting|Online|Signed in)/.test(status)) return "Connecting to this map…"
    return status
}
