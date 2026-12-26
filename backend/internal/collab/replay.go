package collab

import (
	"context"
	"fmt"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

// Replay reconstructs only the chain reachable from the authoritative head.
// Orphan immutable documents are never applied.
func Replay(ctx context.Context, store storage.Store, mapID protocol.MapID) (protocol.Head, Document, error) {
	head, chain, err := storage.BatchChain(ctx, store, mapID)
	if err != nil {
		return protocol.Head{}, nil, err
	}
	var doc Document
	if head.SnapshotID != "" {
		snapshot, err := store.GetImmutable(ctx, head.SnapshotID)
		if err != nil {
			return protocol.Head{}, nil, fmt.Errorf("load snapshot: %w", err)
		}
		doc, err = Load(snapshot)
		if err != nil {
			return protocol.Head{}, nil, fmt.Errorf("decode snapshot: %w", err)
		}
	} else {
		doc = New()
	}
	for _, batch := range chain {
		if err := doc.Apply(batch.Changes); err != nil {
			return protocol.Head{}, nil, fmt.Errorf("apply batch %s: %w", batch.ID, err)
		}
	}
	return head, doc, nil
}
