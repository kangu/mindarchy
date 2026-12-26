package couch

import (
	"bytes"
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"sync"
	"time"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

var ownerName = regexp.MustCompile(`^[a-z][a-z0-9_-]{0,127}$`)
var mapName = regexp.MustCompile(`^[a-z0-9][a-z0-9-]{0,63}$`)

func MapDatabaseName(owner protocol.AccountID, id protocol.MapID) (string, error) {
	if !ownerName.MatchString(string(owner)) || !mapName.MatchString(string(id)) {
		return "", fmt.Errorf("invalid map database identity")
	}
	return string(owner) + "_" + string(id), nil
}

// MapStore keeps only routing and membership candidates in the catalog. The
// authoritative head, snapshots, receipts, invitations and GC live per map.
// Missing routes use the legacy catalog so existing maps remain accessible.
type MapStore struct {
	catalog *StoreClient
	mu      sync.RWMutex
	routes  map[protocol.MapID]string
}

func NewMapStore(base, database, user, password string) *MapStore {
	return &MapStore{catalog: NewStore(base, database, user, password), routes: map[protocol.MapID]string{}}
}
func (s *MapStore) Ping(ctx context.Context) error          { return s.catalog.Ping(ctx) }
func (s *MapStore) EnsureIndexes(ctx context.Context) error { return s.catalog.EnsureIndexes(ctx) }
func (s *MapStore) Close() error {
	s.catalog.client.CloseIdleConnections()
	return nil
}
func (s *MapStore) physical(database string) *StoreClient {
	c := *s.catalog
	c.db = database
	return &c
}
func (s *MapStore) resolve(ctx context.Context, id protocol.MapID) (*StoreClient, error) {
	s.mu.RLock()
	cached := s.routes[id]
	s.mu.RUnlock()
	if cached != "" {
		return s.physical(cached), nil
	}
	route, err := s.catalog.get(ctx, headID(id))
	if errors.Is(err, ErrNotFound) {
		return s.catalog, nil
	}
	if err != nil {
		return nil, err
	}
	if route.Database == "" {
		return s.catalog, nil
	}
	expected, err := MapDatabaseName(route.MapOwner, id)
	if err != nil || expected != route.Database {
		return nil, fmt.Errorf("invalid map route")
	}
	s.mu.Lock()
	if len(s.routes) >= 4096 {
		s.routes = map[protocol.MapID]string{}
	}
	s.routes[id] = route.Database
	s.mu.Unlock()
	return s.physical(route.Database), nil
}
func (s *MapStore) InitializeMap(ctx context.Context, id protocol.MapID, owner protocol.AccountID, name string) error {
	database, err := MapDatabaseName(owner, id)
	if err != nil {
		return err
	}
	existing, err := s.catalog.get(ctx, headID(id))
	if err == nil {
		if existing.Database != database || existing.MapOwner != owner {
			return ErrConflict
		}
		return s.physical(database).Ping(ctx)
	}
	if !errors.Is(err, ErrNotFound) {
		return err
	}
	// Record intent before provisioning. A crash before the ownership marker is
	// written remains explicitly discoverable for manual recovery, never adopted
	// blindly. Later failures can resume by verifying the marker's nonce.
	intentID := "provision:" + string(id)
	var intent struct {
		MapID    protocol.MapID
		Owner    protocol.AccountID
		Database string
		Nonce    string
	}
	intentBody, intentErr := s.catalog.GetImmutable(ctx, intentID)
	if errors.Is(intentErr, ErrNotFound) {
		nonce := make([]byte, 16)
		if _, err := rand.Read(nonce); err != nil {
			return err
		}
		intent.MapID = id
		intent.Owner = owner
		intent.Database = database
		intent.Nonce = hex.EncodeToString(nonce)
		intentBody, _ = json.Marshal(intent)
		if err := s.catalog.PutImmutable(ctx, intentID, intentBody); err != nil {
			return err
		}
	} else if intentErr != nil {
		return intentErr
	}
	if json.Unmarshal(intentBody, &intent) != nil || intent.MapID != id || intent.Owner != owner || intent.Database != database || intent.Nonce == "" {
		return ErrConflict
	}
	req, err := http.NewRequestWithContext(ctx, http.MethodPut, s.catalog.base+"/"+url.PathEscape(database), nil)
	if err != nil {
		return err
	}
	req.SetBasicAuth(s.catalog.user, s.catalog.pass)
	res, err := s.catalog.client.Do(req)
	if err != nil {
		return err
	}
	res.Body.Close()
	target := s.physical(database)
	markerID := "map:" + string(id) + ":provision"
	if res.StatusCode == http.StatusPreconditionFailed {
		marker, err := target.GetImmutable(ctx, markerID)
		if err != nil || !bytes.Equal(marker, intentBody) {
			return fmt.Errorf("map database exists without matching provisioning marker; inspect %s in catalog before recovery", intentID)
		}
	} else if res.StatusCode == 201 || res.StatusCode == 202 {
		if err := target.PutImmutable(ctx, markerID, intentBody); err != nil {
			return err
		}
	} else {
		return fmt.Errorf("create map database: %d", res.StatusCode)
	}
	// Deny direct access to application users; all reads/writes go through Go ACLs.
	if err := target.restrictAccess(ctx); err != nil {
		return err
	}
	// Publishing this route happens only after the empty database is protected.
	return s.catalog.put(ctx, document{ID: headID(id), Kind: "head", Database: database, MapOwner: owner,
		Head: &protocol.Head{Name: name, ACL: map[protocol.AccountID]string{owner: "owner"}}})
}
func mapIDFromRecord(id string) (protocol.MapID, bool) {
	parts := strings.SplitN(id, ":", 3)
	if len(parts) != 3 || parts[0] != "map" || parts[1] == "" {
		return "", false
	}
	return protocol.MapID(parts[1]), true
}
func (s *MapStore) recordStore(ctx context.Context, id string) (*StoreClient, error) {
	if mapID, ok := mapIDFromRecord(id); ok {
		return s.resolve(ctx, mapID)
	}
	return s.catalog, nil
}
func (s *MapStore) LoadHead(ctx context.Context, id protocol.MapID) (protocol.Head, error) {
	target, err := s.resolve(ctx, id)
	if err != nil {
		return protocol.Head{}, err
	}
	return target.LoadHead(ctx, id)
}
func (s *MapStore) GetImmutable(ctx context.Context, id string) ([]byte, error) {
	target, err := s.recordStore(ctx, id)
	if err != nil {
		return nil, err
	}
	if strings.HasPrefix(id, "invite:") {
		route, err := s.catalog.get(ctx, id)
		if err != nil {
			return nil, err
		}
		if route.Kind == "invite-route" {
			var link struct{ MapID protocol.MapID }
			if json.Unmarshal(route.Payload, &link) != nil || link.MapID == "" {
				return nil, fmt.Errorf("invalid invitation route")
			}
			target, err = s.resolve(ctx, link.MapID)
			if err != nil {
				return nil, err
			}
			if target.db == s.catalog.db {
				return nil, fmt.Errorf("missing invitation database")
			}
		}
	}
	return target.GetImmutable(ctx, id)
}
func (s *MapStore) PutImmutable(ctx context.Context, id string, payload []byte) error {
	target, err := s.recordStore(ctx, id)
	if err != nil {
		return err
	}
	if strings.HasPrefix(id, "invite:") {
		var invite struct{ MapID protocol.MapID }
		if err := json.Unmarshal(payload, &invite); err != nil || invite.MapID == "" {
			return fmt.Errorf("invalid invitation")
		}
		target, err = s.resolve(ctx, invite.MapID)
		if err != nil {
			return err
		}
		if target.db != s.catalog.db {
			if err := target.PutImmutable(ctx, id, payload); err != nil {
				return err
			}
			link, _ := json.Marshal(invite)
			err = s.catalog.put(ctx, document{ID: id, Kind: "invite-route", Payload: link})
			if errors.Is(err, ErrConflict) {
				old, e := s.catalog.get(ctx, id)
				if e != nil {
					return e
				}
				if old.Kind == "invite-route" && bytes.Equal(old.Payload, link) {
					return nil
				}
			}
			return err
		}
	}
	return target.PutImmutable(ctx, id, payload)
}
func (s *MapStore) PutImmutables(ctx context.Context, values map[string][]byte) error {
	groups := map[string]map[string][]byte{}
	for id, value := range values {
		if _, ok := mapIDFromRecord(id); !ok {
			return fmt.Errorf("bulk writes require map records")
		}
		target, err := s.recordStore(ctx, id)
		if err != nil {
			return err
		}
		if groups[target.db] == nil {
			groups[target.db] = map[string][]byte{}
		}
		groups[target.db][id] = value
	}
	for database, group := range groups {
		if err := s.physical(database).PutImmutables(ctx, group); err != nil {
			return err
		}
	}
	return nil
}
func (s *MapStore) DeleteImmutable(ctx context.Context, id string) error {
	target, err := s.recordStore(ctx, id)
	if err != nil {
		return err
	}
	return target.DeleteImmutable(ctx, id)
}

// Candidate membership is a monotonic superset, published BEFORE the real ACL.
// Listing rechecks the authoritative map head. Partial writes cannot expose a
// revoked map or hide a successfully granted membership after a crash.
func (s *MapStore) ensureCandidates(ctx context.Context, id protocol.MapID, next protocol.Head) error {
	for attempt := 0; attempt < 8; attempt++ {
		doc, err := s.catalog.get(ctx, headID(id))
		if err != nil {
			return err
		}
		if doc.Database == "" {
			return nil
		}
		if doc.Head == nil {
			return fmt.Errorf("invalid map catalog entry")
		}
		changed := false
		if doc.Head.ACL == nil {
			doc.Head.ACL = map[protocol.AccountID]string{}
		}
		for account, role := range next.ACL {
			if doc.Head.ACL[account] == "" {
				doc.Head.ACL[account] = role
				changed = true
			}
		}
		// Publish only an expiry upper bound before the map CAS. Never
		// shrink it on a concurrent accept or a failed replacement.
		now := time.Now().Unix()
		for account, expiry := range doc.InvitationCandidates {
			if expiry <= now {
				delete(doc.InvitationCandidates, account)
				changed = true
			}
		}
		for account, invite := range next.PendingInvitations {
			if invite.ExpiresAt > now && invite.ExpiresAt > doc.InvitationCandidates[account] {
				if doc.InvitationCandidates == nil {
					doc.InvitationCandidates = make(map[protocol.AccountID]int64)
				}
				doc.InvitationCandidates[account] = invite.ExpiresAt
				changed = true
			}
		}
		if !changed {
			return nil
		}
		err = s.catalog.put(ctx, doc)
		if errors.Is(err, ErrConflict) {
			continue
		}
		return err
	}
	return ErrConflict
}
func (s *MapStore) CompareAndSwapHead(ctx context.Context, id protocol.MapID, rev string, next protocol.Head) (protocol.Head, error) {
	target, err := s.resolve(ctx, id)
	if err != nil {
		return protocol.Head{}, err
	}
	if target.db != s.catalog.db {
		if err := s.ensureCandidates(ctx, id, next); err != nil {
			return protocol.Head{}, err
		}
	}
	return target.CompareAndSwapHead(ctx, id, rev, next)
}
func (s *MapStore) InvitationCandidates(ctx context.Context, account protocol.AccountID, now int64) ([]protocol.MapID, error) {
	return s.catalog.InvitationCandidates(ctx, account, now)
}

func (s *MapStore) ListAccountMaps(ctx context.Context, account protocol.AccountID, after string, limit int) ([]MapSummary, string, error) {
	if limit < 1 || limit > 200 {
		return nil, "", fmt.Errorf("invalid page size")
	}
	result := []MapSummary{}
	cursor := after
	for {
		candidates, next, err := s.catalog.ListAccountMaps(ctx, account, cursor, limit)
		if err != nil {
			return nil, "", err
		}
		for _, candidate := range candidates {
			head, err := s.LoadHead(ctx, candidate.ID)
			if errors.Is(err, ErrNotFound) {
				continue
			}
			if err != nil {
				return nil, "", err
			}
			entry, visible := storage.Summary(candidate.ID, account, head)
			if !visible {
				continue
			}
			result = append(result, entry)
			if len(result) > limit {
				return result[:limit], string(result[limit-1].ID), nil
			}
		}
		if next == "" {
			return result, "", nil
		}
		cursor = next
	}
}
