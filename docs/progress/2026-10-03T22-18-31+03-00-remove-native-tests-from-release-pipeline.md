# Remove native window tests from release pipelines

## Initial Prompt
Let's drop the native window tests from the build pipeline.

## Plan Followed
1. Inspect CMake test targets and macOS/Windows release profiles.
2. Remove native test execution from full release mode and native dependencies from the general test build target.
3. Preserve the explicit native test command and update release policy, CLI help, Windows metadata, and documentation.
4. Run fast checks and inspect generated build dependencies and CTest selection without launching native tests.

## Proposed Next Steps
Future release builds use the updated pipeline. Use python3 scripts/dev.py native only when explicitly diagnosing native window behavior. No release artifact rebuild is needed for this pipeline-only change.

## Implementation Summary
- macOS --full-tests and Windows -FullTests now build and run offscreen suites only; removed the native CTest leg.
- mindarchy-tests excludes native test executable dependencies. mindarchy-tests-native and dev.py native remain available explicitly.
- Updated agents.md to remove the mandatory native release gate, plus release documentation, macOS help text and Windows preparation metadata.
- Validation: python3 scripts/dev.py check passed all 16 fast suites; generated Makefile2 confirmed native targets absent from mindarchy-tests; CTest listing confirmed 18 non-native suites and 4 opt-in native suites; release-macos.py --help succeeded; git diff --check passed.
- Windows PowerShell runtime validation unavailable on this Mac; reviewed the small Windows script changes.
- No application code or shortcuts changed. No native tests, packaging, signing, deployment, or app restart performed for this task.
- Preserved pre-existing workspace changes.
