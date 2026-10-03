# Smoother branch thickness

## Initial Prompt

The angles and cuts look unnatural, make it be more smooth, even from a thinner branch to a thicker one. Try to determine branch thickness dynamically based on how many levels deep there are. Creating more levels should not get branches more and more thin, but there should be a minimal thickness level, then increases in thickness are to be applied to the parent branches.

## Plan

1. Size each limb from how many levels sit below it, with a shared minimum for every twig.
2. Ease connector width from the parent thickness to the child thickness and round the cut ends.
3. Keep the departure tangent aligned with the trunk longer so forks bend instead of kinking.

## Proposed Next Steps

Look at a deep underline map in Living oak. Parents of deeper subtrees should read thicker than leaves, and adding another level should thicken the ancestors rather than shrink the new twig.

## Implementation Summary

Artistic limbs now use a minimum twig thickness. Each extra level below a node adds thickness to that node and its ancestors. A connector eases from the parent thickness to the child thickness, leaves along the trunk tangent, and ends in a round cap so a thin branch meets a thick one without a flat cut. Underline trunks use the same thickness as the node they belong to.

Validation: preview geometry test passed after fixing the reach argument. `python3 scripts/dev.py check` had previously passed the other fast tests in the same edit; the corrected preview case was rerun on its own.
