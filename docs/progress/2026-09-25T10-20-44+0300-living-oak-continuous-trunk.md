# Living oak continuous trunk

## Initial Prompt

When Living Oak is set as connection types, the realistic branches are showing on the connections between parents and childs, but not below the nodes themselves, so it looks disconnected. Update the rendering so that all parts of the tree trunk are continuous and resemble tree branches.

## Plan

1. Render underline nodes with the same bark geometry used by artistic connectors.
2. Seat connector endpoints onto that trunk so the limbs overlap.
3. Share the path across the GPU canvas, the software canvas, and document previews.
4. Cover the geometry with the fast preview tests and rebuild the app.

## Proposed Next Steps

Check Living oak on a map whose deeper nodes use underline rules, in both light and dark themes. The same trunk treatment applies to the other artistic connection styles.

## Implementation Summary

Underline nodes now draw a constant-width bark limb under the label when an artistic connection style is active, including Living oak. Parent and child connectors tuck onto that limb so the wood overlaps instead of stopping at a flat rule. GPU, software, and preview renderers share `trunkGeometry` and `seatOnTrunk`. Rounded and Angular connections are unchanged.

Validation: `python3 scripts/dev.py check` passed 16 fast tests. The dev app was rebuilt. The installed Mindarchy session was left running.
