package integration

import (
	"bytes"
	"context"
	"crypto/rand"
	"encoding/json"
	"errors"
	"fmt"
	"net/http"
	"net/http/cookiejar"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/coder/websocket"
	"mindarchy/backend/internal/app"
	"mindarchy/backend/internal/auth"
	"mindarchy/backend/internal/config"
	"mindarchy/backend/internal/couch"
	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/rooms"
	"mindarchy/backend/internal/storage"
)

// Exercise the same production wiring, including actual password verification,
// against local SQLite and an opt-in disposable CouchDB. No fake sessions.
func TestShareBackends(t *testing.T) {
	t.Run("Lite", func(t *testing.T) {
		exerciseBackend(t, config.Config{Storage: config.SQLite, SQLitePath: filepath.Join(t.TempDir(), "share.sqlite3")})
	})
	t.Run("Full", func(t *testing.T) {
		c := config.Config{Storage: config.CouchDB, CouchURL: strings.TrimRight(os.Getenv("MINDARCHY_TEST_COUCHDB_URL"), "/"),
			CouchUser: os.Getenv("MINDARCHY_TEST_COUCHDB_USER"), CouchPassword: os.Getenv("MINDARCHY_TEST_COUCHDB_PASSWORD"),
			CouchDatabase: "mindarchy_share_test_" + strings.ToLower(rand.Text())}
		if c.CouchURL == "" || c.CouchUser == "" || c.CouchPassword == "" {
			t.Skip("requires disposable CouchDB credentials")
		}
		t.Cleanup(func() { deleteCouchDatabase(t, c.CouchURL, c.CouchDatabase, c.CouchUser, c.CouchPassword) })
		exerciseBackend(t, c)
	})
}

func openBackend(t *testing.T, c config.Config, setup bool) (*app.App, string, func()) {
	t.Helper()
	ctx := t.Context()
	a, err := app.Open(ctx, c)
	if err != nil {
		t.Fatal(err)
	}
	if setup {
		for range 2 {
			if err := a.Init(ctx); err != nil {
				a.DB.Close()
				t.Fatal(err)
			}
		}
	}
	api, err := a.API(ctx)
	if err != nil {
		a.DB.Close()
		t.Fatal(err)
	}
	server := httptest.NewServer(api.Handler())
	stop := sync.OnceFunc(func() {
		server.Close()
		api.Close()
		if err := a.DB.Close(); err != nil {
			t.Error(err)
		}
	})
	t.Cleanup(stop)
	doJSON(t, http.DefaultClient, "GET", server.URL+"/readyz", nil, http.StatusOK).Body.Close()
	return a, server.URL, stop
}

func exerciseBackend(t *testing.T, c config.Config) {
	t.Helper()
	ctx := t.Context()
	a, base, stop := openBackend(t, c, true)
	password := "încercare # " + rand.Text()
	prefix := "QA." + strings.ToLower(rand.Text()) + "+"
	ownerName, editorName, viewerName := prefix+"owner@example.org", prefix+"editor@example.org", prefix+"viewer@example.org"
	login := func(name string) *http.Client {
		t.Helper()
		jar, err := cookiejar.New(nil)
		if err != nil {
			t.Fatal(err)
		}
		client := &http.Client{Jar: jar, Timeout: 10 * time.Second}
		body, _ := json.Marshal(map[string]string{"username": name, "password": password})
		res := doJSON(t, client, "POST", base+"/v1/auth/session", bytes.NewReader(body), http.StatusOK)
		var user struct {
			AccountID protocol.AccountID
			Name      string
		}
		decode(t, res, &user)
		if user.Name != name || user.AccountID != auth.AccountIDForName(user.Name) || accountID(t, client, base) != string(user.AccountID) {
			t.Fatalf("wrong signed-in identity: %+v", user)
		}
		return client
	}
	for _, name := range []string{ownerName, editorName, viewerName} {
		if err := a.DB.AddUser(ctx, name, password); err != nil {
			t.Fatal(err)
		}
		if c.Storage == config.CouchDB {
			t.Cleanup(func() { deleteTestUser(t, c, name) })
		}
	}
	if err := a.DB.AddUser(ctx, ownerName, rand.Text()); !errors.Is(err, auth.ErrUserExists) {
		t.Fatalf("duplicate user: %v", err)
	}
	owner := login(ownerName)
	editor := login(editorName)
	viewer := login(viewerName)
	body, _ := json.Marshal(map[string]any{"name": "Release map", "snapshot": liveSnapshot()})
	var created struct{ ID string }
	decode(t, doJSON(t, owner, "POST", base+"/v1/maps", bytes.NewReader(body), http.StatusCreated), &created)
	id := protocol.MapID(created.ID)
	if c.Storage == config.CouchDB {
		db, err := couch.MapDatabaseName(auth.AccountIDForName(ownerName), id)
		if err != nil {
			t.Fatal(err)
		}
		t.Cleanup(func() { deleteCouchDatabase(t, c.CouchURL, db, c.CouchUser, c.CouchPassword) })
	}
	var invite struct{ Token string }
	inviteJSON := fmt.Sprintf(`{"account":%q,"role":"editor"}`, editorName)
	decode(t, doJSON(t, owner, "POST", base+"/v1/maps/"+created.ID+"/invites", strings.NewReader(inviteJSON), http.StatusCreated), &invite)
	doJSON(t, editor, "GET", base+"/v1/maps/"+created.ID, nil, http.StatusNotFound).Body.Close()
	doJSON(t, viewer, "POST", base+"/v1/invites/"+invite.Token+"/accept", nil, http.StatusNotFound).Body.Close()
	stop()

	// Reopen on disk with empty service and room caches. The invitation must
	// appear in the right inbox and the owner's active socket must stay usable.
	_, base, stop = openBackend(t, c, false)
	owner, editor, viewer = login(ownerName), login(editorName), login(viewerName)
	sender, _ := dialV2(t, owner, base, created.ID)
	readInbox(t, viewer, base, 0)
	received := readInbox(t, editor, base, 1)[0]
	if received["ownerName"] != ownerName || received["mapId"] != created.ID || received["role"] != "editor" {
		t.Fatalf("unexpected invitation: %+v", received)
	}
	token, _ := received["token"].(string)
	if invite.Token == "" || token == "" || token == invite.Token {
		t.Fatal("offline delivery must use an account-bound reference distinct from the original code")
	}
	doJSON(t, viewer, "POST", base+"/v1/invites/"+token+"/accept", nil, http.StatusNotFound).Body.Close()
	doJSON(t, editor, "POST", base+"/v1/invites/"+token+"/accept", nil, http.StatusOK).Body.Close()
	readInbox(t, editor, base, 0)
	inviteV2Role(t, owner, viewer, base, created.ID, viewerName, "viewer")
	var maps []storage.MapSummary
	decode(t, doJSON(t, viewer, "GET", base+"/v1/maps?limit=1", nil, http.StatusOK), &maps)
	if len(maps) != 1 || maps[0].Name != "Release map" || maps[0].OwnerName != ownerName || maps[0].ACL[string(auth.AccountIDForName(viewerName))] != "viewer" || len(maps[0].ACL) != 1 {
		t.Fatalf("viewer listing: %+v", maps)
	}
	peer, hello := dialV2(t, editor, base, created.ID)
	reader, readHello := dialV2(t, viewer, base, created.ID)
	if hello["role"] != "editor" || readHello["role"] != "viewer" {
		t.Fatalf("roles on joining a live map: %v, %v", hello["role"], readHello["role"])
	}
	readPresenceV2(t, sender, 3)
	change, hash := editPayload(1, "text", "Saved on both")
	sendV2(t, reader, change, hash)
	if got := readV2(t, reader); got["type"] != "rejected" || got["code"] != "access_revoked" {
		t.Fatalf("viewer write: %v", got)
	}
	for n := 1; n <= 2; n++ {
		data, digest := editPayload(n, "text", "Saved on both")
		if n == 2 {
			data, digest = editPayload(n, "notes", "Second commit")
		}
		sendV2(t, peer, data, digest)
		for _, conn := range []*websocket.Conn{sender, peer, reader} {
			if got := readV2(t, conn); got["type"] != "applied" {
				t.Fatalf("edit: %v", got)
			}
			assertV2Durable(t, readV2(t, conn), float64(n), map[string]string{fmt.Sprintf("00000001-0000-4000-8000-%012d", n): digest})
		}
	}
	sender.CloseNow()
	peer.CloseNow()
	reader.CloseNow()
	stop()

	offline, err := app.Open(ctx, c)
	if err != nil {
		t.Fatal(err)
	}
	manager := rooms.NewManager(offline.DB)
	now := time.Now()
	if count, err := manager.Checkpoint(ctx, id, 1, time.Hour, now); err != nil || count != 2 {
		t.Fatalf("checkpoint: %d %v", count, err)
	}
	if count, err := manager.Collect(ctx, id, now.Add(2*time.Hour)); err != nil || count != 2 {
		t.Fatalf("collection: %d %v", count, err)
	}
	if err := offline.DB.Close(); err != nil {
		t.Fatal(err)
	}

	a, base, stop = openBackend(t, c, false)
	editor = login(editorName)
	peer, hello = dialV2(t, editor, base, created.ID)
	assertV2Node(t, hello, "Saved on both", "Second commit")
	sendV2(t, peer, change, hash)
	retry := readV2(t, peer)
	receipts, _ := retry["receipts"].([]any)
	if retry["type"] != "durable" || retry["seq"] != float64(2) || len(receipts) != 1 {
		t.Fatalf("durable retry after GC: %v", retry)
	}
	receipt, _ := receipts[0].(map[string]any)
	if receipt["seq"] != float64(1) || receipt["hash"] != hash {
		t.Fatalf("original receipt after GC: %v", receipt)
	}
	peer.CloseNow()
	newPassword := rand.Text()
	if err := a.DB.SetPassword(ctx, editorName, newPassword); err != nil {
		t.Fatal(err)
	}
	doJSON(t, editor, "GET", base+"/v1/me", nil, http.StatusUnauthorized).Body.Close()
	oldLogin, _ := json.Marshal(map[string]string{"username": editorName, "password": password})
	doJSON(t, http.DefaultClient, "POST", base+"/v1/auth/session", bytes.NewReader(oldLogin), http.StatusUnauthorized).Body.Close()
	password = newPassword
	editor = login(editorName)
	doJSON(t, editor, "GET", base+"/v1/maps/"+created.ID, nil, http.StatusOK).Body.Close()
	stop()
}

// Only remove the randomly named account created by this test, using the
// current revision so a concurrent change cannot be overwritten.
func deleteTestUser(t *testing.T, c config.Config, name string) {
	t.Helper()
	path := c.CouchURL + "/_users/" + url.QueryEscape("org.couchdb.user:"+name)
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	req, _ := http.NewRequestWithContext(ctx, "GET", path, nil)
	req.SetBasicAuth(c.CouchUser, c.CouchPassword)
	res, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Error(err)
		return
	}
	var doc struct {
		Rev  string `json:"_rev"`
		Name string
	}
	err = json.NewDecoder(res.Body).Decode(&doc)
	res.Body.Close()
	if err != nil || doc.Name != name || doc.Rev == "" {
		t.Errorf("could not read disposable user %s: %v", name, err)
		return
	}
	req, _ = http.NewRequestWithContext(ctx, "DELETE", path+"?rev="+url.QueryEscape(doc.Rev), nil)
	req.SetBasicAuth(c.CouchUser, c.CouchPassword)
	res, err = http.DefaultClient.Do(req)
	if err != nil {
		t.Error(err)
		return
	}
	res.Body.Close()
	if res.StatusCode != http.StatusOK && res.StatusCode != http.StatusAccepted {
		t.Errorf("delete disposable user: HTTP %d", res.StatusCode)
	}
}
