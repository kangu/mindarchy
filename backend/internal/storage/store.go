// Package storage defines the persistence contract shared by both server variants.
package storage

import (
	"context"
	"errors"

	"mindarchy/backend/internal/protocol"
)

var (
	ErrNotFound = errors.New("not_found")
	ErrConflict = errors.New("conflict")
)

type Store interface {
	LoadHead(context.Context, protocol.MapID) (protocol.Head, error)
	GetImmutable(context.Context, string) ([]byte, error)
	PutImmutable(context.Context, string, []byte) error
	CompareAndSwapHead(context.Context, protocol.MapID, string, protocol.Head) (protocol.Head, error)
}

// Backend requires the indexed reads, durable receipts and maintenance support
// that are optional for small in-memory test doubles.
type Backend interface {
	Store
	Ping(context.Context) error
	PutImmutables(context.Context, map[string][]byte) error
	DeleteImmutable(context.Context, string) error
	ListAccountMaps(context.Context, protocol.AccountID, string, int) ([]MapSummary, string, error)
	InvitationCandidates(context.Context, protocol.AccountID, int64) ([]protocol.MapID, error)
}

// Summaries deliberately omit map contents and other members' identities.
type MapSummary struct {
	ID    protocol.MapID
	Name  string
	Owner protocol.AccountID
	ACL   map[string]string
	// OwnerName is filled by the HTTP layer from the account directory.
	OwnerName string `json:"OwnerName,omitempty"`
}

// Summary rechecks membership against the authoritative head and exposes only
// the caller's role. Neither the full ACL nor invitation hints belong in lists.
func Summary(id protocol.MapID, account protocol.AccountID, head protocol.Head) (MapSummary, bool) {
	if head.Deleted || head.ACL[account] == "" {
		return MapSummary{}, false
	}
	name := head.Name
	if name == "" {
		name = string(id)
	}
	entry := MapSummary{ID: id, Name: name, ACL: map[string]string{string(account): head.ACL[account]}}
	for member, role := range head.ACL {
		if role == "owner" {
			entry.Owner = member
			break
		}
	}
	return entry, true
}
