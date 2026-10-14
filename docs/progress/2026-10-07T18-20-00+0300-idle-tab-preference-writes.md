# Initial Prompt
When the app is idle on macos, its cpu usage sits around 23% - that's a lot - can we bring that down somehow?

# Plan
Sample the idle process. The main thread was inside MacApplication::saveTabs, called every 500 ms, and each call synced macOS preferences. Skip that write unless window geometry, visibility, tabs, or sidebars changed, and skip unchanged placement keys.

# Proposed Next Steps
Quit the installed 0.1.11 app and launch this build. Activity Monitor should show Mindarchy near 0% while the window sits still. Moving or resizing the window should still restore that frame after a restart.

# Implementation Summary
A three-second sample of the idle Mindarchy process (pid 40127, version 0.1.11) spent essentially the whole main thread in MacApplication::saveTabs. A 500 ms timer called it unconditionally, and each call wrote CFPreferences synchronously. The timer still checks every 500 ms, but it now compares an in-memory snapshot of tab identity, titles, edited state, sidebar visibility, and window geometry, and it writes only when that snapshot changes. Window placement and the copied default settings also skip keys that are already stored. The offscreen window-placement test passed. The running Applications copy is still 0.1.11, so this drop shows up after launching the rebuilt app.
