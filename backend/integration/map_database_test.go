package integration

import (
	"context"
	"encoding/json"
	"fmt"
	"net/http"
	"os"
	"strings"
	"testing"
	"time"

	"mindarchy/backend/internal/couch"
	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/rooms"
	"mindarchy/backend/internal/sharing"
)

func TestRealCouchDBSeparateMapDatabases(t *testing.T) {
	base, user, password := os.Getenv("MINDARCHY_TEST_COUCHDB_URL"), os.Getenv("MINDARCHY_TEST_COUCHDB_USER"), os.Getenv("MINDARCHY_TEST_COUCHDB_PASSWORD")
	if base == "" || user == "" || password == "" {
		t.Skip("requires local CouchDB test credentials")
	}
	catalog := fmt.Sprintf("mindarchy_mapdb_test_%d_%d", os.Getpid(), time.Now().UnixNano())
	createCouchDatabase(t, base, catalog, user, password)
	t.Cleanup(func() { deleteCouchDatabase(t, base, catalog, user, password) })
	ctx := context.Background()
	store := couch.NewMapStore(base, catalog, user, password)
	if err := store.EnsureIndexes(ctx); err != nil {
		t.Fatal(err)
	}
	service := sharing.NewPersistentService(store)
	a := service.Create("acct_owner", liveSnapshot(), "First")
	b := service.Create("acct_owner", liveSnapshot(), "Second")
	for _, entry := range []sharing.Map{a, b} {
		db, _ := couch.MapDatabaseName(entry.Owner, entry.ID)
		t.Cleanup(func() { deleteCouchDatabase(t, base, db, user, password) })
		if err := service.PersistMap(entry); err != nil {
			t.Fatal(err)
		}
		// Neither anonymous clients nor raw application users should bypass Go ACLs.
		req, _ := http.NewRequest("GET", base+"/"+db+"/_all_docs", nil)
		res, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		res.Body.Close()
		if res.StatusCode != 401 && res.StatusCode != 403 {
			t.Fatalf("anonymous database access: %d", res.StatusCode)
		}
	}
	manager := rooms.NewManager(store)
	defer manager.CloseLive(ctx)
	room, err := manager.OpenLive(ctx, a.ID)
	if err != nil {
		t.Fatal(err)
	}
	leave := room.Subscribe("acct_owner", func(rooms.LiveEvent) {})
	defer leave()
	payload, hash := editPayload(1, "text", "Map A only")
	if err := room.Submit(ctx, "acct_owner", payload, hash); err != nil {
		t.Fatal(err)
	}
	if err := room.Flush(ctx); err != nil {
		t.Fatal(err)
	}
	// Fresh store simulates routing after restart; history and receipts remain in A.
	fresh := couch.NewMapStore(base, catalog, user, password)
	restarted := rooms.NewManager(fresh)
	defer restarted.CloseLive(ctx)
	again, err := restarted.OpenLive(ctx, a.ID)
	if err != nil {
		t.Fatal(err)
	}
	if err := again.Submit(ctx, "acct_owner", payload, hash); err != nil {
		t.Fatal(err)
	}
	if err := again.Flush(ctx); err != nil {
		t.Fatal(err)
	}
	head, err := fresh.LoadHead(ctx, a.ID)
	if err != nil || head.Seq != 1 {
		t.Fatalf("restart: %+v %v", head, err)
	}
	other, err := fresh.LoadHead(ctx, b.ID)
	if err != nil || other.Seq != 0 {
		t.Fatalf("map B changed: %+v %v", other, err)
	}
	// Invitations survive restart without storing their authorization payload centrally.
	restartedService := sharing.NewPersistentService(fresh)
	if _, err := restartedService.Get("acct_owner", a.ID); err != nil {
		t.Fatal(err)
	}
	token, err := restartedService.Invite("acct_owner", a.ID, "acct_guest", "editor")
	if err != nil {
		t.Fatal(err)
	}
	acceptService := sharing.NewPersistentService(couch.NewMapStore(base, catalog, user, password))
	pending, err := acceptService.PendingInvitations(ctx, "acct_guest")
	if err != nil || len(pending) != 1 || pending[0].MapID != a.ID || pending[0].Role != "editor" || pending[0].Token == token {
		t.Fatalf("restarted inbox: %+v %v", pending, err)
	}
	if page, _, err := fresh.ListAccountMaps(ctx, "acct_guest", "", 10); err != nil || len(page) != 0 {
		t.Fatalf("pending invitation leaked map access: %+v %v", page, err)
	}
	if _, err := acceptService.Accept("acct_guest", token); err != nil {
		t.Fatal(err)
	}
	if pending, err := acceptService.PendingInvitations(ctx, "acct_guest"); err != nil || len(pending) != 0 {
		t.Fatalf("consumed invitation was replayed: %+v %v", pending, err)
	}
	page, _, err := fresh.ListAccountMaps(ctx, "acct_guest", "", 10)
	if err != nil || len(page) != 1 || page[0].ID != a.ID {
		t.Fatalf("guest listing: %+v %v", page, err)
	}
	// Revoked candidates remain in catalog, but cannot leak through the API listing.
	head, _ = fresh.LoadHead(ctx, a.ID)
	delete(head.ACL, "acct_guest")
	if _, err := fresh.CompareAndSwapHead(ctx, a.ID, head.Rev, head); err != nil {
		t.Fatal(err)
	}
	page, _, err = fresh.ListAccountMaps(ctx, "acct_guest", "", 10)
	if err != nil || len(page) != 0 {
		t.Fatalf("revoked map listed: %+v %v", page, err)
	}
	if _, err := acceptService.Accept("acct_guest", pending[0].Token); err == nil {
		t.Fatal("consumed invitation restored revoked access")
	}
	// A legacy map still loads from the catalog, alongside newly isolated maps.
	legacy := sharing.NewPersistentService(couch.NewStore(base, catalog, user, password))
	old := legacy.Create("acct_owner", liveSnapshot(), "Legacy")
	if err := legacy.PersistMap(old); err != nil {
		t.Fatal(err)
	}
	if _, err := fresh.LoadHead(ctx, old.ID); err != nil {
		t.Fatal(err)
	}
	if _, err := legacy.Invite("acct_owner", old.ID, "acct_guest", "viewer"); err != nil {
		t.Fatal(err)
	}
	pending, err = acceptService.PendingInvitations(ctx, "acct_guest")
	if err != nil || len(pending) != 1 || pending[0].MapID != old.ID {
		t.Fatalf("legacy catalog inbox: %+v %v", pending, err)
	}
	if _, err := acceptService.Accept("acct_guest", pending[0].Token); err != nil {
		t.Fatal(err)
	}
	// Page through the mixed catalog, validating no map disappears at boundaries.
	seen := map[protocol.MapID]bool{}
	cursor := ""
	for {
		page, next, err := fresh.ListAccountMaps(ctx, "acct_owner", cursor, 1)
		if err != nil {
			t.Fatal(err)
		}
		for _, v := range page {
			if seen[v.ID] {
				t.Fatal("duplicate page")
			}
			seen[v.ID] = true
		}
		if next == "" {
			break
		}
		cursor = next
	}
	if len(seen) != 3 {
		t.Fatalf("missing maps: %+v", seen)
	}
	// Inspect physical records: all A state/history and invitation bodies are local.
	for _, db := range []string{catalog, string(a.Owner) + "_" + string(a.ID), string(b.Owner) + "_" + string(b.ID)} {
		req, _ := http.NewRequest("GET", base+"/"+db+"/_all_docs?include_docs=true", nil)
		req.SetBasicAuth(user, password)
		res, err := http.DefaultClient.Do(req)
		if err != nil {
			t.Fatal(err)
		}
		var rows struct {
			Rows []struct {
				ID  string         `json:"id"`
				Doc map[string]any `json:"doc"`
			}
		}
		err = json.NewDecoder(res.Body).Decode(&rows)
		res.Body.Close()
		if err != nil {
			t.Fatal(err)
		}
		for _, row := range rows.Rows {
			if db == catalog && strings.HasPrefix(row.ID, "map:"+string(a.ID)+":") {
				if row.ID != "map:"+string(a.ID)+":head" || row.Doc["database"] == nil || row.Doc["payload"] != nil {
					t.Fatalf("map state in catalog: %s", row.ID)
				}
			}
			if db == string(b.Owner)+"_"+string(b.ID) && strings.Contains(row.ID, string(a.ID)) {
				t.Fatalf("cross-map record: %s", row.ID)
			}
		}
	}
}

func TestRealCouchDBPerMapWebSocket(t *testing.T) {
	base, user, password := os.Getenv("MINDARCHY_TEST_COUCHDB_URL"), os.Getenv("MINDARCHY_TEST_COUCHDB_USER"), os.Getenv("MINDARCHY_TEST_COUCHDB_PASSWORD")
	if base == "" || user == "" || password == "" {
		t.Skip("requires local CouchDB test credentials")
	}
	catalog := fmt.Sprintf("mindarchy_mapws_test_%d_%d", os.Getpid(), time.Now().UnixNano())
	createCouchDatabase(t, base, catalog, user, password)
	t.Cleanup(func() {
		// Only inspect routes created inside this uniquely named disposable catalog.
		req, _ := http.NewRequest("GET", base+"/"+catalog+"/_all_docs?include_docs=true", nil)
		req.SetBasicAuth(user, password)
		res, err := http.DefaultClient.Do(req)
		if err == nil {
			var rows struct {
				Rows []struct {
					Doc struct {
						Database string `json:"database"`
					}
				}
			}
			err = json.NewDecoder(res.Body).Decode(&rows)
			res.Body.Close()
			if err == nil {
				for _, row := range rows.Rows {
					if row.Doc.Database != "" {
						deleteCouchDatabase(t, base, row.Doc.Database, user, password)
					}
				}
			}
		}
		if err != nil {
			t.Errorf("test database cleanup: %v", err)
		}
		deleteCouchDatabase(t, base, catalog, user, password)
	})
	store := couch.NewMapStore(base, catalog, user, password)
	if err := store.EnsureIndexes(context.Background()); err != nil {
		t.Fatal(err)
	}
	server, production := v2ServerWithStore(t, store)
	exerciseV2WebSockets(t, server, store, production)
}
