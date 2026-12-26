package sharing

import (
	"context"
	"errors"
	"testing"
	"time"

	"mindarchy/backend/internal/protocol"
)

func TestLegacyCodeWorksOnlyWithoutANewerOffer(t *testing.T) {
	svc := NewService()
	entry := svc.Create("owner", []byte(`{}`), "Project")
	for _, account := range []protocol.AccountID{"first", "second"} {
		svc.invites[codeKey(string(account))] = invitation{
			MapID: entry.ID, Account: account, Role: "editor", Expires: time.Now().Add(time.Hour),
		}
	}
	if _, err := svc.Accept("second", "first"); !errors.Is(err, ErrNotFound) {
		t.Fatal("wrong account could claim a legacy invitation")
	}
	if member, err := svc.Accept("first", "first"); err != nil || member.ACL["first"] != "editor" {
		t.Fatalf("valid legacy code: %v %v", member.ACL, err)
	}
	if _, err := svc.Invite("owner", entry.ID, "second", "viewer"); err != nil {
		t.Fatal(err)
	}
	if _, err := svc.Accept("second", "second"); !errors.Is(err, ErrNotFound) {
		t.Fatal("an older code overrode the new invitation")
	}
	pending, err := svc.PendingInvitations(context.Background(), "second")
	if err != nil || len(pending) != 1 || pending[0].Role != "viewer" {
		t.Fatalf("pending invitation: %v %v", pending, err)
	}
	if _, err := svc.Accept("second", pending[0].Token); err != nil {
		t.Fatal(err)
	}
}

func namedService() *Service {
	svc := NewService()
	svc.SetAccountIDResolver(func(name string) protocol.AccountID { return protocol.AccountID("acct_" + name) })
	return svc
}

func TestInviteRejectsNamesNobodySignedInWith(t *testing.T) {
	svc := namedService()
	svc.RememberAccountName("acct_owner", "owner")
	entry := svc.Create("acct_owner", []byte(`{}`), "Plan")
	if _, err := svc.Invite("acct_owner", entry.ID, "typo", "editor"); !errors.Is(err, ErrUnknownAccount) {
		t.Fatalf("invite unknown name err = %v, want ErrUnknownAccount", err)
	}
	svc.RememberAccountName("acct_ada", "ada")
	if _, err := svc.Invite("acct_owner", entry.ID, "ada", "editor"); err != nil {
		t.Fatalf("invite known name: %v", err)
	}
	if _, err := svc.Invite("acct_owner", entry.ID, "acct_unseen", "viewer"); err != nil {
		t.Fatalf("invite by raw account ID stays compatible: %v", err)
	}
}

func TestMembersListsNamesRolesAndPendingInvites(t *testing.T) {
	svc := namedService()
	svc.RememberAccountName("acct_owner", "owner")
	svc.RememberAccountName("acct_ada", "ada")
	svc.RememberAccountName("acct_bob", "bob")
	entry := svc.Create("acct_owner", []byte(`{}`), "Plan")
	token, err := svc.Invite("acct_owner", entry.ID, "ada", "editor")
	if err != nil {
		t.Fatal(err)
	}
	if _, err := svc.Invite("acct_owner", entry.ID, "bob", "viewer"); err != nil {
		t.Fatal(err)
	}
	if _, err := svc.Accept("acct_ada", token); err != nil {
		t.Fatal(err)
	}
	members, err := svc.Members("acct_ada", entry.ID)
	if err != nil {
		t.Fatal(err)
	}
	want := []Member{
		{AccountID: "acct_owner", Name: "owner", Role: "owner"},
		{AccountID: "acct_ada", Name: "ada", Role: "editor"},
		{AccountID: "acct_bob", Name: "bob", Role: "viewer", Pending: true},
	}
	if len(members) != len(want) {
		t.Fatalf("members = %+v", members)
	}
	for i := range want {
		if members[i] != want[i] {
			t.Fatalf("member %d = %+v, want %+v", i, members[i], want[i])
		}
	}
	if _, err := svc.Members("acct_bob", entry.ID); err == nil {
		t.Fatal("pending invitee could list members before accepting")
	}
}
