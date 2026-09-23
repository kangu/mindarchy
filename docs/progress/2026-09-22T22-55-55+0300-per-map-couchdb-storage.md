# Per-map CouchDB storage

## Initial Prompt
When setting up sharing through the go server, i want each mindmap to have its own couchdb database created with the name [user_id]_[map_id] and all its history and state to be managed through those databases.

## Plan
1. Inspect current storage, membership listing, invitations and maintenance.
2. Add per-map routing while preserving legacy map access and API compatibility.
3. Secure provisioning, crash recovery and permission-aware catalog listing.
4. Test storage isolation and live WebSocket editing against bare-metal CouchDB; review and rebuild.

## Next Steps
Restart the Go server manually using backend/run.sh and existing configuration. The CouchDB account must have database creation and security privileges. Existing maps remain in legacy storage unless an explicit migration is requested. Back up catalog and map databases together; measure production capacity at larger database counts.

## Implementation Summary
Implemented per-map CouchDB storage for newly shared maps named <owner_account_id>_<map_id>. Snapshots, authoritative heads/ACLs, live batches, receipts, invitation bodies and retention records route to the dedicated database. The configured legacy database remains a routing/candidate-membership catalog and continues serving existing maps without migration. Listings recheck authoritative ACLs; database security restricts direct access to the service/admin accounts. Provisioning intents and nonce markers support verified retries, with fail-closed manual recovery for the pre-marker crash gap. Updated server and maintenance entry points, added bounded route caching, documentation and regressions. Verified go test -race ./..., go vet ./..., provisioning fault tests and all four real-CouchDB integration tests, including two-client v2 sharing on per-map storage. Tested only disposable databases on the existing bare-metal CouchDB. Independent review found no remaining important issues after provisioning recovery changes. Rebuilt backend/mindarchy-server and backend/mindarchy-maintenance. No production server restart, migration, deletion or Qt rebuild performed.
