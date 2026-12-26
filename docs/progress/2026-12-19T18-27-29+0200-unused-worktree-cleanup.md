# Unused worktree cleanup

## Initial Prompt

Let's clean up the worktrees that are not used anymore

## Plan Followed

1. Check worktree activity, branch history, local changes and ignored files.
2. Save pending changes and verify the snapshot against the original files and staging area before removal.
3. Remove the inactive checkout and verify the remaining worktree and recovery options.

## Proposed Next Steps

No further cleanup is needed. To resume the September work from the repository root, run these commands while the local stash remains available.

```sh
git worktree add .worktrees/shared-document-tabs feat/shared-document-tabs
git -C .worktrees/shared-document-tabs stash apply --index d5eb5c4413d3692c9288aa43edb10a5c9398f71c
```

## Implementation Summary

- Removed the inactive `.worktrees/shared-document-tabs` checkout, including its 473 MiB generated macOS build directory. Its last file activity was September 14. Its branch was 94 commits behind main with no unique commits.
- Kept `feat/shared-document-tabs` at `e56b87c`. Saved 30 modified files and four untracked files in local Git stash `d5eb5c4413d3692c9288aa43edb10a5c9398f71c`. Verified the base commit and the staged, working and untracked trees against their pre-cleanup snapshots.
- Verified that only the main checkout remains and Git reports no stale worktree registrations. No application changes or restart were needed.
