# Inset buttons, menus and recent map previews

## Initial Prompt

I want to do an update app-wide for a new set of design for buttons and menu/submenu entries. Evaluate high quality design resources for such elements and present me with 3 options mocked up on top of the mindarchy interface so i can review them

Let's go with option 1 augumented with previews and the additional button labels from option 3, and implement it app-wide. Also proceed with the recommended update for Open Recent in the toolbar

Be aware that there is a sharing session update currently running. wait for changes to stabilize there before applying the visual update in that section

## Plan Followed

1. Compare Inset and Gallery against the existing toolbar, inspector and menu actions. Preserve the existing shortcuts and template picker.
2. Build reusable Qt Quick controls with shell theme colors and apply them to the application-owned controls, menus, dialogs and tabs.
3. Share one Open Recent menu between the toolbar and desktop QML menus. Use the existing asynchronous local renderer, keep the full history and test pointer and keyboard navigation at small window sizes.
4. Wait for the sharing interface to settle, compare its source again and integrate the shared styles. Verify account, permission, viewer and welcome flows.
5. Build the application, run fast tests, the critical UI smoke test and targeted offscreen UI tests. Check screenshots in both light and dark themes.

## Proposed Next Steps

Include these controls in the next normal release. Check platform-specific window chrome and native dialogs during regular Windows and macOS release testing.

## Implementation Summary

Applied Inset to the toolbar, application and context menus, tab controls, inspector, pickers, dialogs, welcome screen and sharing sheet. Added visible option labels and keyboard shortcut hints. Kept the template picker, native system menus and file choosers in their existing workflows. Corrected Linux application menu initialization and guarded the presence list when its service is destroyed.

Toolbar File → Open Recent now shares the desktop history of up to 15 maps, with previews, folder names, unavailable states and Clear Menu. Previews load asynchronously for rows in or near the viewport. Only menu thumbnails use the extra stroke weight for small branches. Welcome still shows six maps sorted by modification time. Scrolling and keyboard navigation work through Clear Menu at 640 × 660.

The build, all 18 fast test groups, the critical UI smoke test, 43 targeted UI cases and the light-theme subset passed. Rechecked menus, preview rendering and the welcome screen after the final thumbnail adjustment. The Qt offscreen plugin reports that raising a window is unsupported during the desktop menu check. No native desktop suite or installation was run. The installed Linux session was left running to protect open work.

Captured the built [dark workspace](/home/radu/Documents/WorkingScreens/Mindarchy-Inset-FXxCmK/Bookshop-Dark.png) and [light workspace](/home/radu/Documents/WorkingScreens/Mindarchy-Inset-FXxCmK/Bookshop-Light.png), plus [Open Recent](/home/radu/Documents/WorkingScreens/Mindarchy-Inset-FXxCmK/dark.png) and the [sharing menu](/home/radu/Documents/WorkingScreens/Mindarchy-Inset-FXxCmK/sharing/permission.png) with test data.
