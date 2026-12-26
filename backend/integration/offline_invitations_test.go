package integration

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"maps"
	"net/http"
	"strings"
	"testing"
	"time"

	"github.com/coder/websocket"
	"github.com/coder/websocket/wsjson"
	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/rooms"
	"mindarchy/backend/internal/sharing"
)

func readInbox(t *testing.T, client *http.Client, base string, count int) []map[string]any {
	t.Helper()
	ctx, cancel := context.WithTimeout(context.Background(), 4*time.Second)
	defer cancel()
	socket, _, err := websocket.Dial(ctx, strings.Replace(base, "http://", "ws://", 1)+"/v1/events", &websocket.DialOptions{HTTPClient: client})
	if err != nil {
		t.Fatal(err)
	}
	defer socket.CloseNow()
	if err := wsjson.Write(ctx, socket, map[string]string{"type": "subscribe", "deviceId": "returning-device"}); err != nil {
		t.Fatal(err)
	}
	var ready struct {
		Type          string
		InvitationIDs []string
	}
	if err := wsjson.Read(ctx, socket, &ready); err != nil || ready.Type != "ready" || ready.InvitationIDs == nil || len(ready.InvitationIDs) != count {
		t.Fatalf("unexpected inbox handshake: %+v, %v (want %d invitations)", ready, err, count)
	}
	result := make([]map[string]any, count)
	for i, id := range ready.InvitationIDs {
		if err := wsjson.Read(ctx, socket, &result[i]); err != nil || result[i]["type"] != "map_invitation" || id == "" || result[i]["invitationId"] != id {
			t.Fatalf("invitation %d: %v, %v", i, result[i], err)
		}
	}
	return result
}

func TestOfflineInvitationSurvivesRestartAndReconnectUntilAccepted(t *testing.T) {
	server, store, _, prod := newLiveHarness(t)
	owner := loginAs(t, server.URL, "owner")
	loginAs(t, server.URL, "invitee") // Known account, no subscribed devices.
	id := createMapAs(t, owner, server.URL)
	var issued struct {
		Token             string
		AutomaticDelivery bool
	}
	decode(t, doJSON(t, owner, http.MethodPost, server.URL+"/v1/maps/"+id+"/invites",
		strings.NewReader(`{"account":"invitee","role":"editor"}`), http.StatusCreated), &issued)
	if !issued.AutomaticDelivery || issued.Token == "" {
		t.Fatal("automatic delivery not confirmed or fallback code missing")
	}
	prod.Close()
	server.Close()
	for _, payload := range store.docs {
		if bytes.Contains(payload, []byte(issued.Token)) {
			t.Fatal("raw code saved in an immutable record")
		}
	}
	headJSON, _ := json.Marshal(store.heads)
	if bytes.Contains(headJSON, []byte(issued.Token)) {
		t.Fatal("raw code saved in a map")
	}
	fresh, _ := v2ServerWithStore(t, store)
	recipient := loginAs(t, fresh.URL, "invitee")
	unrelated := loginAs(t, fresh.URL, "other")
	readInbox(t, unrelated, fresh.URL, 0)
	received := readInbox(t, recipient, fresh.URL, 1)[0]
	if received["mapId"] != id || received["ownerName"] != "owner" || received["role"] != "editor" ||
		received["expiresAt"].(float64) <= float64(time.Now().Unix()) || received["token"] == issued.Token {
		t.Fatalf("unexpected offline delivery: %v", received)
	}
	if repeat := readInbox(t, recipient, fresh.URL, 1)[0]; !maps.Equal(received, repeat) {
		t.Fatal("reconnecting changed the pending invitation")
	}
	// The recipient still chooses whether to join. No content is shared yet.
	doJSON(t, recipient, http.MethodGet, fresh.URL+"/v1/maps/"+id, nil, http.StatusNotFound).Body.Close()
	acceptURL := fresh.URL + "/v1/invites/" + received["token"].(string) + "/accept"
	doJSON(t, unrelated, http.MethodPost, acceptURL, nil, http.StatusNotFound).Body.Close()
	doJSON(t, recipient, http.MethodGet, acceptURL, nil, http.StatusMethodNotAllowed).Body.Close()
	doJSON(t, recipient, http.MethodPost, acceptURL, nil, http.StatusOK).Body.Close()
	doJSON(t, recipient, http.MethodGet, fresh.URL+"/v1/maps/"+id, nil, http.StatusOK).Body.Close()
	readInbox(t, recipient, fresh.URL, 0)
}

func TestInvitationReplacementExpiryAndDeletion(t *testing.T) {
	ctx := context.Background()
	store := newMemCASStore()
	service := sharing.NewPersistentService(store)
	entry := service.Create("owner", []byte(`{}`), "Project")
	if err := service.PersistMap(entry); err != nil {
		t.Fatal(err)
	}
	old, err := service.Invite("owner", entry.ID, "guest", "editor")
	if err != nil {
		t.Fatal(err)
	}
	first, err := service.PendingInvitations(ctx, "guest")
	if err != nil || len(first) != 1 {
		t.Fatalf("initial inbox: %v %v", first, err)
	}
	code, err := service.Invite("owner", entry.ID, "guest", "viewer")
	if err != nil {
		t.Fatal(err)
	}
	fresh := sharing.NewPersistentService(store)
	inbox, err := fresh.PendingInvitations(ctx, "guest")
	if err != nil || len(inbox) != 1 || inbox[0].Role != "viewer" || inbox[0].ID == first[0].ID {
		t.Fatalf("replacement inbox: %v %v", inbox, err)
	}
	members, err := fresh.Members("owner", entry.ID)
	if err != nil || len(members) != 2 || !members[1].Pending || members[1].Role != "viewer" {
		t.Fatalf("roster after restart: %v %v", members, err)
	}
	for _, stale := range []string{first[0].Token, old} {
		if _, err := fresh.Accept("guest", stale); !errors.Is(err, sharing.ErrNotFound) {
			t.Fatalf("superseded offer accepted: %v", err)
		}
	}
	if _, err := fresh.Invite("owner", entry.ID, "owner", "viewer"); !errors.Is(err, sharing.ErrAlreadyMember) {
		t.Fatalf("inviting an existing member: %v", err)
	}
	for _, deleted := range []bool{true, false} {
		head, _ := store.LoadHead(ctx, entry.ID)
		head.Deleted = deleted
		if !deleted {
			head.PendingInvitations = maps.Clone(head.PendingInvitations)
			expired := head.PendingInvitations["guest"]
			expired.ExpiresAt = time.Now().Add(-time.Hour).Unix()
			head.PendingInvitations["guest"] = expired
		}
		if _, err := store.CompareAndSwapHead(ctx, entry.ID, head.Rev, head); err != nil {
			t.Fatal(err)
		}
		if pending, err := fresh.PendingInvitations(ctx, "guest"); err != nil || len(pending) != 0 {
			t.Fatalf("stale invitation delivered: %v %v", pending, err)
		}
		for _, token := range []string{code, inbox[0].Token} {
			if _, err := fresh.Accept("guest", token); !errors.Is(err, sharing.ErrNotFound) {
				t.Fatalf("stale invitation granted membership: %v", err)
			}
		}
	}
}

// Simulate a competing map revision between the read and the write.
type invitationConflictStore struct {
	*memCASStore
	beforeWrite func() error
	fail        bool
}

func (s *invitationConflictStore) CompareAndSwapHead(ctx context.Context, id protocol.MapID, rev string, next protocol.Head) (protocol.Head, error) {
	if s.fail {
		return protocol.Head{}, errors.New("write unavailable")
	}
	if f := s.beforeWrite; f != nil {
		s.beforeWrite = nil
		if err := f(); err != nil {
			return protocol.Head{}, err
		}
	}
	return s.memCASStore.CompareAndSwapHead(ctx, id, rev, next)
}

func TestInvitationGrantIsAtomicAndKeepsConcurrentMembers(t *testing.T) {
	ctx := context.Background()
	store := &invitationConflictStore{memCASStore: newMemCASStore()}
	service := sharing.NewPersistentService(store)
	entry := service.Create("owner", []byte(`{}`), "Project")
	if err := service.PersistMap(entry); err != nil {
		t.Fatal(err)
	}
	code, err := service.Invite("owner", entry.ID, "guest", "editor")
	if err != nil {
		t.Fatal(err)
	}
	store.fail = true
	if _, err := service.Accept("guest", code); err == nil {
		t.Fatal("write error should fail acceptance")
	}
	if _, err := service.Role("guest", entry.ID); !errors.Is(err, sharing.ErrNotFound) {
		t.Fatal("failed grant leaked access")
	}
	inbox, err := service.PendingInvitations(ctx, "guest")
	if err != nil || len(inbox) != 1 {
		t.Fatalf("failed grant consumed the invitation: %v %v", inbox, err)
	}
	store.fail = false
	store.beforeWrite = func() error {
		head, _ := store.LoadHead(ctx, entry.ID)
		head.ACL = maps.Clone(head.ACL)
		head.ACL["concurrent"] = "viewer"
		_, err := store.memCASStore.CompareAndSwapHead(ctx, entry.ID, head.Rev, head)
		return err
	}
	joined, err := service.Accept("guest", inbox[0].Token)
	if err != nil || joined.ACL["guest"] != "editor" || joined.ACL["concurrent"] != "viewer" {
		t.Fatalf("lost concurrent grant: %v %v", joined.ACL, err)
	}
	head, _ := store.LoadHead(ctx, entry.ID)
	head.ACL = maps.Clone(head.ACL)
	delete(head.ACL, "guest")
	if _, err := store.CompareAndSwapHead(ctx, entry.ID, head.Rev, head); err != nil {
		t.Fatal(err)
	}
	for _, consumed := range []string{code, inbox[0].Token} {
		if _, err := service.Accept("guest", consumed); !errors.Is(err, sharing.ErrNotFound) {
			t.Fatal("old invitation re-granted revoked membership")
		}
	}
}

func TestOfflineInvitationDuringLiveOpenAndAcceptDuringSave(t *testing.T) {
	ctx := context.Background()
	store := &invitationConflictStore{memCASStore: newMemCASStore()}
	service := sharing.NewPersistentService(store.memCASStore)
	entry := service.Create("owner", liveSnapshot(), "New project")
	if err := service.PersistMap(entry); err != nil {
		t.Fatal(err)
	}
	manager := rooms.NewManager(store)
	defer manager.CloseLive(ctx)
	store.beforeWrite = func() error {
		_, err := service.Invite("owner", entry.ID, "guest", "viewer")
		return err
	}
	room, err := manager.OpenLive(ctx, entry.ID)
	if err != nil {
		t.Fatalf("opening a newly shared map raced the first invitation: %v", err)
	}
	leave := room.Subscribe("owner", func(rooms.LiveEvent) {})
	defer leave()
	pending, err := service.PendingInvitations(ctx, "guest")
	if err != nil || len(pending) != 1 {
		t.Fatalf("lost invitation at map open: %v %v", pending, err)
	}
	store.beforeWrite = func() error {
		_, err := service.Accept("guest", pending[0].Token)
		return err
	}
	body, hash := editPayload(1, "notes", "Reviewed")
	if err := room.Submit(ctx, "owner", body, hash); err != nil {
		t.Fatal(err)
	}
	if err := room.Flush(ctx); err != nil {
		t.Fatalf("accepting an invitation interrupted saving: %v", err)
	}
	head, err := store.LoadHead(ctx, entry.ID)
	if err != nil || head.Seq != 1 || head.ACL["guest"] != "viewer" || len(head.PendingInvitations) != 0 {
		t.Fatalf("inconsistent revision after concurrent acceptance: %+v %v", head, err)
	}
}
