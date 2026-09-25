# Test and use coding-agent handoff

1. **Build the app and sender** from `qt-prototype`:

   ```sh
   cmake --build build-release-macos/arm64 --target mindarchy mindarchy-handoff --parallel 4
   ```

2. **Open Mindarchy and choose a map** where you want the session recorded. From the repo, launch the built app with `open build-release-macos/arm64/mindarchy.app`.

3. **Enable the local receiver.** In Mindarchy, choose **Help → Coding Agent Handoff… → Enable**. The status should say it is listening on this device. Mindarchy stores the sender credential in the macOS Keychain; the receiver listens only on localhost.

4. **Send a smoke-test session.** In a second Terminal window, from `qt-prototype`, run:

   ```sh
   HANDOFF="$PWD/build-release-macos/arm64/mindarchy.app/Contents/MacOS/mindarchy-handoff"
   SESSION_ID=$(uuidgen | tr '[:upper:]' '[:lower:]')
   EVENT_ID=$(uuidgen | tr '[:upper:]' '[:lower:]')
   cat > /tmp/mindarchy-handoff-start.json <<EOF
   {"protocol":"mindarchy.handoff.v1","sessionId":"$SESSION_ID","eventId":"$EVENT_ID","sequence":1,"type":"session.started","timestamp":"$(date -u +%Y-%m-%dT%H:%M:%SZ)","task":{"title":"Handoff smoke test","requestSummary":"Check that a coding session appears in this map."}}
   EOF
   "$HANDOFF" send /tmp/mindarchy-handoff-start.json
   ```

   `delivered` means Mindarchy accepted it; `queued` means the event is saved locally for later. A new session branch should appear under **Coding Sessions**. Progress and the final review are added as you send more events.

5. **Try the Codex skill.** Install it for your user, then start a substantive coding task in Codex:

   ```sh
   mkdir -p ~/.codex/skills/mindarchy-handoff
   cp -R skills/mindarchy-handoff/. ~/.codex/skills/mindarchy-handoff/
   ```

   The skill sends a start event, meaningful progress updates, and a final review. It reports whether events were delivered or queued.

6. **Replay queued events deliberately.** Reopen Mindarchy and the intended map, then list available open maps and choose the destination ID:

   ```sh
   "$HANDOFF" documents
   "$HANDOFF" flush --document DOCUMENT_ID
   ```

   `flush` binds queued session starts to the ID you provide. Use **Turn off** in the handoff dialog when you want to stop accepting local events; **Rotate access** invalidates the current sender credential.
