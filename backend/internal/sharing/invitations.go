package sharing

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"maps"
	"regexp"
	"time"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

var ErrAlreadyMember = errors.New("already a member")

// Invitation is the metadata delivered to exactly one account. A live event
// can carry the original code. On reconnect Token is an account-bound reference.
type Invitation struct {
	protocol.PendingInvitation
	MapID   protocol.MapID
	Name    string
	Owner   protocol.AccountID
	Account protocol.AccountID
	Token   string
}

// The membership grant and consumption of its invitation are one head write.
// Copy both maps so even a failed CAS cannot alter cached or in-memory state.
func (s *Service) editSharing(ctx context.Context, id protocol.MapID, edit func(*protocol.Head) error) error {
	if s.persistence == nil {
		s.mu.Lock()
		defer s.mu.Unlock()
	}
	for attempt := 0; attempt < 8; attempt++ {
		var head protocol.Head
		if s.persistence == nil {
			entry := s.maps[id]
			if entry == nil {
				return ErrNotFound
			}
			head = entry.head
			head.ACL, head.Name = entry.ACL, entry.Name
		} else {
			var err error
			head, err = s.persistence.LoadHead(ctx, id)
			if err != nil {
				return err
			}
		}
		if head.Deleted || len(head.ACL) == 0 {
			return ErrNotFound
		}
		head.ACL = maps.Clone(head.ACL)
		head.PendingInvitations = maps.Clone(head.PendingInvitations)
		now := time.Now().Unix()
		for recipient, pending := range head.PendingInvitations {
			if pending.ExpiresAt <= now || head.ACL[recipient] != "" {
				delete(head.PendingInvitations, recipient)
			}
		}
		if err := edit(&head); err != nil {
			return err
		}
		if s.persistence == nil {
			s.maps[id].head, s.maps[id].ACL = head, head.ACL
			return nil
		}
		_, err := s.persistence.CompareAndSwapHead(ctx, id, head.Rev, head)
		if !errors.Is(err, storage.ErrConflict) {
			return err
		}
	}
	return storage.ErrConflict
}

func codeKey(token string) string {
	digest := sha256.Sum256([]byte(token))
	return hex.EncodeToString(digest[:])
}

func mapOwner(head protocol.Head) protocol.AccountID {
	for account, role := range head.ACL {
		if role == "owner" {
			return account
		}
	}
	return ""
}

func (s *Service) Invite(owner protocol.AccountID, id protocol.MapID, account protocol.AccountID, role string) (string, error) {
	issued, err := s.IssueInvitation(context.Background(), owner, id, account, role)
	return issued.Token, err
}

func (s *Service) IssueInvitation(ctx context.Context, owner protocol.AccountID, id protocol.MapID, requested protocol.AccountID, role string) (Invitation, error) {
	if role != "editor" && role != "viewer" {
		return Invitation{}, ErrForbidden
	}
	account := s.resolveAccountID(requested)
	if requested == "" || account == "" || !s.knownInvitee(requested, account) {
		return Invitation{}, ErrUnknownAccount
	}
	invite := invitation{ID: randomID(), MapID: id, Account: account, Role: role, Expires: time.Now().Add(7 * 24 * time.Hour)}
	issued := Invitation{MapID: id, Account: account, Owner: owner, Token: randomID() + randomID(),
		PendingInvitation: protocol.PendingInvitation{ID: invite.ID, Role: role, ExpiresAt: invite.Expires.Unix()}}
	key := codeKey(issued.Token)
	stored := false
	err := s.editSharing(ctx, id, func(head *protocol.Head) error {
		if head.ACL[owner] != "owner" {
			return ErrForbidden
		}
		if head.ACL[account] != "" {
			return ErrAlreadyMember
		}
		// Store the code lookup first. An orphaned lookup cannot be accepted
		// unless its independent ID is committed in the authoritative head.
		if s.persistence == nil {
			for previous, offer := range s.invites {
				if (offer.Account == account && offer.MapID == id) || !time.Now().Before(offer.Expires) {
					delete(s.invites, previous)
				}
			}
			s.invites[key] = invite
		} else if !stored {
			payload, err := json.Marshal(invite)
			if err != nil {
				return err
			}
			if err := s.persistence.PutImmutable(ctx, "invite:"+key, payload); err != nil {
				return err
			}
			stored = true
		}
		if head.PendingInvitations == nil {
			head.PendingInvitations = make(map[protocol.AccountID]protocol.PendingInvitation)
		}
		head.PendingInvitations[account] = issued.PendingInvitation
		issued.Name = nonEmpty(head.Name, string(id))
		return nil
	})
	if err != nil {
		return Invitation{}, err
	}
	return issued, nil
}

var inboxReference = regexp.MustCompile(`^inbox\.([a-z0-9][a-z0-9-]{0,63})\.([0-9a-f-]{36})$`)

func (s *Service) Accept(account protocol.AccountID, token string) (Map, error) {
	joined, err := s.AcceptInvitation(context.Background(), account, token)
	if err != nil {
		return Map{}, err
	}
	return s.Get(account, joined.ID)
}

// Return the membership metadata from the successful commit. A later snapshot
// read can fail independently and must not turn a successful join into a 503.
func (s *Service) AcceptInvitation(ctx context.Context, account protocol.AccountID, token string) (Map, error) {
	var invite invitation
	if parts := inboxReference.FindStringSubmatch(token); parts != nil {
		invite.MapID, invite.ID = protocol.MapID(parts[1]), parts[2]
	} else {
		key := codeKey(token)
		if s.persistence != nil {
			payload, err := s.persistence.GetImmutable(ctx, "invite:"+key)
			if err != nil {
				return Map{}, err
			}
			if err := json.Unmarshal(payload, &invite); err != nil {
				return Map{}, err
			}
		} else {
			s.mu.RLock()
			invite = s.invites[key]
			s.mu.RUnlock()
		}
		if invite.MapID == "" || invite.Account != account || !time.Now().Before(invite.Expires) {
			return Map{}, ErrNotFound
		}
	}
	var joined Map
	err := s.editSharing(ctx, invite.MapID, func(head *protocol.Head) error {
		pending, exists := head.PendingInvitations[account]
		owner := mapOwner(*head)
		if owner == "" || head.ACL[account] != "" {
			return ErrNotFound
		}
		role := invite.Role
		if invite.ID != "" {
			if !exists || pending.ID != invite.ID {
				return ErrNotFound
			}
			role = pending.Role
		} else if exists {
			// A code issued before inbox support cannot override a newer offer.
			return ErrNotFound
		}
		if role != "viewer" && role != "editor" {
			return ErrNotFound
		}
		head.ACL[account] = role
		delete(head.PendingInvitations, account)
		joined = Map{ID: invite.MapID, Owner: owner, Name: nonEmpty(head.Name, string(invite.MapID)), ACL: maps.Clone(head.ACL)}
		if s.persistence == nil {
			for key, saved := range s.invites {
				if saved.Account == account && saved.MapID == invite.MapID {
					delete(s.invites, key)
				}
			}
		}
		return nil
	})
	if err != nil {
		return Map{}, err
	}
	return joined, nil
}

type invitationIndex interface {
	InvitationCandidates(context.Context, protocol.AccountID, int64) ([]protocol.MapID, error)
}

// PendingInvitations validates each hint against the current map head. It
// never reads map contents or trusts a catalog hint as permission to join.
func (s *Service) PendingInvitations(ctx context.Context, account protocol.AccountID) ([]Invitation, error) {
	var candidates []protocol.MapID
	if s.persistence == nil {
		s.mu.RLock()
		defer s.mu.RUnlock()
		for id, entry := range s.maps {
			if _, ok := entry.head.PendingInvitations[account]; ok {
				candidates = append(candidates, id)
			}
		}
	} else {
		index, ok := s.persistence.(invitationIndex)
		if !ok {
			return nil, errors.New("invitation index unavailable")
		}
		var err error
		candidates, err = index.InvitationCandidates(ctx, account, time.Now().Unix())
		if err != nil {
			return nil, err
		}
	}
	var result []Invitation
	for _, id := range candidates {
		var head protocol.Head
		if s.persistence == nil {
			head = s.maps[id].head
		} else {
			var err error
			head, err = s.persistence.LoadHead(ctx, id)
			if errors.Is(err, ErrNotFound) {
				continue
			}
			if err != nil {
				return nil, err
			}
		}
		pending, ok := head.PendingInvitations[account]
		if !ok || head.Deleted || head.ACL[account] != "" || pending.ID == "" || pending.ExpiresAt <= time.Now().Unix() {
			continue
		}
		if owner := mapOwner(head); owner != "" {
			result = append(result, Invitation{PendingInvitation: pending, MapID: id,
				Name: nonEmpty(head.Name, string(id)), Account: account, Owner: owner,
				Token: "inbox." + string(id) + "." + pending.ID})
		}
	}
	return result, nil
}
