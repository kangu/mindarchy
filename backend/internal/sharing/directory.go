package sharing

import (
	"context"
	"encoding/json"
	"errors"
	"sort"
	"strings"
	"time"

	"mindarchy/backend/internal/protocol"
)

// ErrUnknownAccount reports an invitation addressed to a name nobody has
// signed in with on this server, so the invitation could never be accepted.
var ErrUnknownAccount = errors.New("unknown account")

// Member is one person with access to a map, or with a pending invitation.
type Member struct {
	AccountID protocol.AccountID `json:"accountId"`
	Name      string             `json:"name,omitempty"`
	Role      string             `json:"role"`
	Pending   bool               `json:"pending,omitempty"`
}

func accountNameKey(account protocol.AccountID) string { return "account-name:" + string(account) }

// RememberAccountName records the display name behind an account ID. Account
// IDs are derived from names, so the mapping is immutable once written.
func (s *Service) RememberAccountName(account protocol.AccountID, name string) {
	if account == "" || name == "" {
		return
	}
	s.mu.Lock()
	if s.names == nil {
		s.names = map[protocol.AccountID]string{}
	}
	if s.names[account] == name {
		s.mu.Unlock()
		return
	}
	s.names[account] = name
	store := s.persistence
	s.mu.Unlock()
	if store != nil {
		payload, _ := json.Marshal(map[string]string{"name": name})
		ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
		defer cancel()
		_ = store.PutImmutable(ctx, accountNameKey(account), payload)
	}
}

// AccountName returns the remembered display name for an account ID.
func (s *Service) AccountName(account protocol.AccountID) (string, bool) {
	s.mu.RLock()
	name, ok := s.names[account]
	store := s.persistence
	s.mu.RUnlock()
	if ok || store == nil || account == "" {
		return name, ok
	}
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	payload, err := store.GetImmutable(ctx, accountNameKey(account))
	if err != nil {
		return "", false
	}
	var record struct{ Name string }
	if json.Unmarshal(payload, &record) != nil || record.Name == "" {
		return "", false
	}
	s.mu.Lock()
	if s.names == nil {
		s.names = map[protocol.AccountID]string{}
	}
	s.names[account] = record.Name
	s.mu.Unlock()
	return record.Name, true
}

// knownInvitee rejects names that were never seen at sign-in. Raw account IDs
// stay accepted for compatibility with clients that invite by ID.
func (s *Service) knownInvitee(requested protocol.AccountID, resolved protocol.AccountID) bool {
	s.mu.RLock()
	resolver := s.accountResolver
	s.mu.RUnlock()
	if resolver == nil || strings.HasPrefix(string(requested), "acct_") {
		return true
	}
	_, ok := s.AccountName(resolved)
	return ok
}

// Members lists accepted members and pending invitations, owner first.
func (s *Service) Members(account protocol.AccountID, id protocol.MapID) ([]Member, error) {
	entry, err := s.Get(account, id)
	if err != nil {
		return nil, err
	}
	members := []Member{}
	for member, role := range entry.ACL {
		name, _ := s.AccountName(member)
		members = append(members, Member{AccountID: member, Name: name, Role: role})
	}
	now := time.Now()
	s.mu.RLock()
	pending := map[protocol.AccountID]string{}
	for _, invite := range s.invites {
		if invite.MapID == id && now.Before(invite.Expires) {
			if _, accepted := entry.ACL[invite.Account]; !accepted {
				pending[invite.Account] = invite.Role
			}
		}
	}
	s.mu.RUnlock()
	for member, role := range pending {
		name, _ := s.AccountName(member)
		members = append(members, Member{AccountID: member, Name: name, Role: role, Pending: true})
	}
	rank := map[string]int{"owner": 0, "editor": 1, "viewer": 2}
	sort.Slice(members, func(i, j int) bool {
		if members[i].Pending != members[j].Pending {
			return !members[i].Pending
		}
		if rank[members[i].Role] != rank[members[j].Role] {
			return rank[members[i].Role] < rank[members[j].Role]
		}
		return members[i].Name < members[j].Name
	})
	return members, nil
}
