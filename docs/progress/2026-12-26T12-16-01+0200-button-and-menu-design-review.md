# Mindarchy button and menu design review

## Initial Prompt

I want to do an update app-wide for a new set of design for buttons and menu/submenu entries. Evaluate high quality design resources for such elements and present me with 3 options mocked up on top of the mindarchy interface so i can review them

## Plan Followed

1. Inspect the Qt toolbar, application menu, inspector and close confirmation. Capture a sample map with the existing desktop build in light and dark themes.
2. Compare the guidance from [Fluent 2](https://fluent2.microsoft.design/components/web/react/core/menu/usage), [IBM Carbon](https://carbondesignsystem.com/components/menu/usage/), [GNOME](https://developer.gnome.org/hig/patterns/controls/buttons.html) and the [W3C menu pattern](https://www.w3.org/WAI/ARIA/apg/patterns/menubar/).
3. Mock up three control styles on the same captured canvas and verify the review interactions, text contrast and framing.

## Proposed Next Steps

Review Inset first. Its 36 px rows fit the current toolbar, and the parent and child highlights keep the open route visible. Compare Compact for smaller windows and Gallery for file recognition. Decide separately whether to expose Open Recent on the toolbar and show template choices in a submenu.

## Implementation Summary

Created a [standalone interactive review](/home/radu/Documents/WorkingScreens/Mindarchy-Controls-vWjaTk/Mindarchy.html) and a [comparison](/home/radu/Documents/WorkingScreens/Mindarchy-Controls-vWjaTk/Compare.html) with the three alternatives. The captures use a fictional Bookshop map at 78% zoom, the Macchiato Core and Catppuccin Latte shells, and Mindarchy’s own icon and type assets. No application code, keyboard shortcuts, or user documents were changed for this task.

The offscreen application reported an initialization error in the Linux application menu. The mockups use the QML command definitions for the menus. The prototype simulates control states over a fixed canvas and performs no document operations.

Verified all seven review views at 320, 390, 728, 1024 and 1440 px. Pointer and keyboard checks passed in both themes. The lowest sampled enabled text contrast in the settled mockup states was 4.99 to 1.
