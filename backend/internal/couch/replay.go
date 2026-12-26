package couch

import (
	"context"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

type Batch = storage.Batch

func ReplayBatched(ctx context.Context, store Store, mapID protocol.MapID) (protocol.Head, [][]byte, error) {
	head, chain, err := storage.BatchChain(ctx, store, mapID)
	if err != nil {
		return protocol.Head{}, nil, err
	}
	changes := make([][]byte, 0, len(chain))
	for _, batch := range chain {
		changes = append(changes, batch.Changes)
	}
	return head, changes, nil
}
