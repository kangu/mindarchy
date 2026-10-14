# Initial Prompt
I want to be able to click and drag the + icon that adds a child node and place it into a picked position between its sibling nodes (in auto layout mode) while dragging it - right now it always gets placed at the last position no matter where i drag the icon

# Plan
While the + icon is dragged in automatic layout, compare the pointer with existing sibling centers on the cross axis, draw the same insertion line used for reordering, and pass that sibling into child creation so the new node is inserted in front of it. A click that does not drag still appends. Manual layout keeps free placement.

# Proposed Next Steps
Drag the + through a parent that already has several children in Horizontal, Vertical, and Compact layouts and confirm the gold marker and the resulting order. Manual layout should still drop the child at the pointer.

# Implementation Summary
Automatic layout now inserts a dragged new child at the sibling gap under the pointer instead of always appending it. The gap is the first visible sibling whose center is past the pointer on the vertical axis (Horizontal and Compact) or the horizontal axis (Vertical). A gold insertion line marks that gap while the icon is dragged. Releasing in front of a sibling inserts there; releasing past the last sibling appends. A click without a drag still appends. Manual layout still places the child at the pointer and ignores sibling order. `Engine::add` accepts an optional sibling to insert before. Offscreen `canvas_test` cases `dragCreationInsertsAmongSiblingsInAutoLayout` and `dragCreationPositionsOnlyInManualLayout` passed.
