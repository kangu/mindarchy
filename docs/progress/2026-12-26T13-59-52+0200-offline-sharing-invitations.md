# Offline sharing invitations

## Initial Prompt

Can we make it so offline recipients get the invitation automatically when they next open Mindarchy?

## Plan Followed

1. Trace invitation creation, acceptance, remembered sign-in and the account WebSocket.
2. Store pending offers in the authoritative map head and index them by recipient and expiry.
3. Replay pending offers on sign-in or reconnect, preserve read state and show the sender, map, role and expiry before acceptance.
4. Verify cold starts, restarts, contact with a live map, replacement, expiry, authorization and concurrent edits.
5. Roll out the tested CouchDB build, verify the live process and index, then restart the local desktop safely.

## Proposed Next Steps

Include the new Welcome prompt and invitation expiry display in the next regular desktop release. Older clients that already handle account invitation events can receive replay through their existing connection.

## Implementation Summary

New invitations reach an offline recipient on the next authenticated connection. Welcome shows **Review invitation**. The map stays private until **Accept**. Each offer lasts seven days. Owners can still copy a code, and a replacement invalidates the previous offer. No pre-upgrade invitations were pending on production.

A single map revision grants membership and removes the invitation. The catalog holds recipient and expiry hints for routed maps. Replay checks the current map head and submits an account-bound reference through the existing accept endpoint. Plaintext invitation codes and replay references stay out of desktop preferences. Marking an invitation read survives restarts. The live room reloads permissions when a recipient joins and retries revision conflicts during initial opening and saving.

The desktop build, all 18 fast checks, critical UI smoke and targeted sharing tests passed. The three-account Qt workflow covered remembered login, offline delivery, reconnects, explicit acceptance and editing. Repeated conflict tests passed. The Linux x86_64 production binary passed a real CouchDB test with two process restarts. The current development workspace also passed Go race tests, vet and isolated CouchDB and SQLite sharing checks.

Deployed the invitation changes on the previous production CouchDB base, keeping the separate self-hosting refactor out of the release. Verified the live binary with SHA-256 `2b675884ce48daa30c91f73c85f8545acdf52b8c1e1f3799707db51a70c8957f`. Public health and readiness returned HTTP 200, signed-out event access returned HTTP 401 and the production inbox view answered a read-only query. No test accounts or maps were created in production. A rollback copy of the pre-inbox server is retained on the host. The local desktop is running the updated build with `https://share.mindarchy.xyz` selected.
