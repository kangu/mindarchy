# Initial Prompt
Can we make it so that on mac os, the spotlight search from the system is able to search through content on mindarchy locally saved mindmaps?

# Plan
Add a sandboxed Spotlight file-import extension for the org.mindarchy.omm type. Extract plain text from the saved JSON with Foundation only, cover titles, notes, calendar entries, and resource names, and keep image bytes, styles, and addresses out of the index. Register the extension in the app bundle and the release signer, and test the extractor offscreen.

# Proposed Next Steps
Install or launch a build that contains the extension, then search Spotlight for a phrase that exists only inside a saved .omm file. For a file already on disk, ask Spotlight to revisit it with mdimport -m -y org.mindarchy.omm -u file:///path/to/Map.omm. Legacy .json copies stay on the system JSON importer.

# Implementation Summary
macOS builds now include Contents/PlugIns/OMMSpotlight.appex. Spotlight loads that extension for .omm files and receives the map title plus plain text from node titles, notes, calendar entry text, and resource names. Rich-text titles are reduced to text. Colors, image payloads, and resource addresses are not indexed. The extension does not link Qt. The release packager signs it with the app. Offscreen spotlight_test passed. System Spotlight uses the extension only after Launch Services registers the app that contains it.
