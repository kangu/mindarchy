# Update notes legibility

## Initial Prompt
The download instructions in the update dialog cannot be read properly. Make them legible, including on a dark background.

## Plan Followed
1. Turn the GitHub release body into plain text: drop heading marks, turn file links into filenames, turn other links into a label and URL, and turn the download table into one line per installer.
2. Show that text in a wider dialog, inside a scrollable panel, at 15px, wrapping long tokens so URLs and filenames stay on screen.
3. Paint the dialog and the notes panel from the shell colors, and pick near-white or near-black text from the background luminance so a dark panel keeps light text.

## Proposed Next Steps
Open Help → Check for Updates… in the development build to read the 0.1.11 notes. Confirming Download and Install replaces `/Applications/Mindarchy.app` with 0.1.11.

## Implementation Summary
- Release notes no longer appear as raw Markdown. Headings, the website link, and the download table become short lines such as `macos · arm64 · Mindarchy-0.1.11-macos-arm64.pkg`, and the installation section stays as sentences.
- The notes sit in a scrollable panel up to 340px tall inside a dialog up to 640px wide. Text is 15px and wraps at word boundaries, or mid-token when a filename or URL would otherwise run off the panel.
- The dialog surface and the notes panel use the shell background colors. Text color is chosen from the panel luminance, so a dark background gets `#f7fbfd` and a light background gets `#142028`. The title, status line, and buttons use the same rule against the dialog surface.
- Validation: `updater` passed, including the release-notes formatting case. `python3 scripts/dev.py ui` passed UI smoke. An earlier parallel `sharesettings` failure did not repeat when that test ran alone. The development app was restarted with `--no-window-state`. The installed `/Applications/Mindarchy.app` session was left running.
