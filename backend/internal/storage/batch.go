package storage

import (
	"context"
	"encoding/json"
	"fmt"

	"mindarchy/backend/internal/protocol"
)

type Batch struct {
	Operations []protocol.OperationReceipt `json:"operations,omitempty"`
	ID         string                      `json:"id"`
	Parent     string                      `json:"parent"`
	Seq        uint64                      `json:"seq"`
	Account    protocol.AccountID          `json:"account"`
	DeviceID   protocol.DeviceID           `json:"deviceId"`
	Counter    uint64                      `json:"counter"`
	Hash       string                      `json:"hash"`
	ReceiptSeq uint64                      `json:"receiptSeq"`
	Changes    []byte                      `json:"changes"`
}

func BatchChain(ctx context.Context, store Store, mapID protocol.MapID) (protocol.Head, []Batch, error) {
	head, err := store.LoadHead(ctx, mapID)
	if err != nil {
		return protocol.Head{}, nil, err
	}
	chain := []Batch{}
	seen := map[string]bool{}
	for id := head.BatchID; id != ""; {
		if seen[id] {
			return protocol.Head{}, nil, fmt.Errorf("batch cycle at %s", id)
		}
		seen[id] = true
		payload, err := store.GetImmutable(ctx, id)
		if err != nil {
			return protocol.Head{}, nil, fmt.Errorf("load batch %s: %w", id, err)
		}
		var batch Batch
		if err := json.Unmarshal(payload, &batch); err != nil {
			return protocol.Head{}, nil, fmt.Errorf("decode batch %s: %w", id, err)
		}
		if batch.ID != id || batch.Seq == 0 || len(batch.Changes) == 0 {
			return protocol.Head{}, nil, fmt.Errorf("invalid batch %s", id)
		}
		if batch.Seq <= head.SnapshotSeq {
			break
		}
		chain = append(chain, batch)
		id = batch.Parent
	}
	for i, j := 0, len(chain)-1; i < j; i, j = i+1, j-1 {
		chain[i], chain[j] = chain[j], chain[i]
	}
	return head, chain, nil
}
