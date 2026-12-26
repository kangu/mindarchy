# Sharing server deployment

## Initial Prompt

Deploy the sharing server

## Plan Followed

1. Identify the production service and check readiness.
2. Test the v0.1.15 backend and build for Linux x86_64.
3. Save the previous binary, replace it atomically, restart and verify the live process.

## Proposed Next Steps

Check a shared map with the new themes in an authenticated client session.

## Implementation Summary

Deployed v0.1.15 (5d3fbfc) to share.mindarchy.xyz. Go race tests and vet passed. For Go 1.27.4, the temporary build excluded Darwin archives and stripped embedded LLVM bitcode from the vendored Linux Automerge libraries. The repository and production configuration were unchanged.

Verified the running binary SHA-256 b53d30539e55621b0cb4d46f91b8b613909f4276bc5f0a7f424f7dc5d084e88b and HTTP 200 from /healthz and /readyz over public HTTPS. The previous binary is retained on the host for rollback.
