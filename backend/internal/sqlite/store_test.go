package sqlite

import (
	"context"
	"database/sql"
	"errors"
	"os"
	"path/filepath"
	"sync"
	"testing"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

func openStore(t *testing.T, path string) *Store {
	t.Helper()
	s, err := Open(t.Context(), path)
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { s.Close() })
	return s
}

func TestImmutableRecordsAndReopen(t *testing.T) {
	ctx := t.Context()
	path := filepath.Join(t.TempDir(), "local ?# files", "share.sqlite3")
	s := openStore(t, path)
	if info, err := os.Stat(path); err != nil || info.Mode().Perm()&0077 != 0 {
		t.Fatalf("private file: %v %v", info, err)
	}
	if err := s.PutImmutable(ctx, "one", []byte("first")); err != nil {
		t.Fatal(err)
	}
	if err := s.PutImmutables(ctx, map[string][]byte{"one": []byte("changed"), "two": []byte("second")}); !errors.Is(err, storage.ErrConflict) {
		t.Fatalf("conflicting write = %v", err)
	}
	if _, err := s.GetImmutable(ctx, "two"); !errors.Is(err, storage.ErrNotFound) {
		t.Fatalf("bulk write was not rolled back: %v", err)
	}
	batch := map[string][]byte{"one": []byte("first"), "two": []byte("second"), "empty": nil}
	for range 2 {
		if err := s.PutImmutables(ctx, batch); err != nil {
			t.Fatal(err)
		}
	}
	if err := s.Close(); err != nil {
		t.Fatal(err)
	}
	reopened := openStore(t, path)
	for id, expected := range batch {
		data, err := reopened.GetImmutable(ctx, id)
		if err != nil || string(data) != string(expected) {
			t.Fatalf("%s = %q, %v", id, data, err)
		}
	}
	for range 2 {
		if err := reopened.DeleteImmutable(ctx, "one"); err != nil {
			t.Fatal(err)
		}
	}
	if _, err := reopened.GetImmutable(ctx, "one"); !errors.Is(err, storage.ErrNotFound) {
		t.Fatal(err)
	}
}

func TestHeadCASAndAccountIndexes(t *testing.T) {
	ctx := t.Context()
	s := openStore(t, filepath.Join(t.TempDir(), "data.sqlite3"))
	if _, err := s.LoadHead(ctx, "absent"); !errors.Is(err, storage.ErrNotFound) {
		t.Fatal(err)
	}
	head := protocol.Head{
		Name: "München 🌲", ACL: map[protocol.AccountID]string{"owner": "owner", "reader": "viewer"},
		PendingInvitations: map[protocol.AccountID]protocol.PendingInvitation{"guest": {ID: "invitation", ExpiresAt: 100}},
	}
	for _, id := range []protocol.MapID{"b", "c", "a"} {
		if _, err := s.CompareAndSwapHead(ctx, id, "", head); err != nil {
			t.Fatal(err)
		}
	}
	loaded, err := s.LoadHead(ctx, "a")
	if err != nil || loaded.Rev == "" {
		t.Fatalf("head=%+v err=%v", loaded, err)
	}
	for _, rev := range []string{"", "stale", "0" + loaded.Rev} {
		if _, err := s.CompareAndSwapHead(ctx, "a", rev, protocol.Head{Deleted: true}); !errors.Is(err, storage.ErrConflict) {
			t.Fatalf("CAS with %q returned %v", rev, err)
		}
	}
	page, cursor, err := s.ListAccountMaps(ctx, "reader", "", 2)
	if err != nil || len(page) != 2 || cursor != "b" || page[0].ID != "a" || page[0].Name != head.Name || page[0].Owner != "owner" || len(page[0].ACL) != 1 || page[0].ACL["reader"] != "viewer" {
		t.Fatalf("first page %v %q %v", page, cursor, err)
	}
	if page, next, err := s.ListAccountMaps(ctx, "reader", cursor, 2); err != nil || len(page) != 1 || page[0].ID != "c" || next != "" {
		t.Fatalf("last page %v %q %v", page, next, err)
	}
	if page, _, err := s.ListAccountMaps(ctx, "guest", "", 1); err != nil || len(page) != 0 {
		t.Fatal("pending invite granted map visibility")
	}
	if ids, err := s.InvitationCandidates(ctx, "guest", 99); err != nil || len(ids) != 3 || ids[0] != "a" {
		t.Fatalf("candidates %v %v", ids, err)
	}
	if ids, err := s.InvitationCandidates(ctx, "guest", 100); err != nil || len(ids) != 0 {
		t.Fatal("expired hint returned")
	}
	delete(loaded.ACL, "reader")
	loaded.PendingInvitations = nil
	updated, err := s.CompareAndSwapHead(ctx, "a", loaded.Rev, loaded)
	if err != nil || updated.Rev == loaded.Rev {
		t.Fatalf("ACL change %v %v", updated, err)
	}
	b, _ := s.LoadHead(ctx, "b")
	b.Deleted = true
	if _, err := s.CompareAndSwapHead(ctx, "b", b.Rev, b); err != nil {
		t.Fatal(err)
	}
	if page, _, err := s.ListAccountMaps(ctx, "reader", "", 5); err != nil || len(page) != 1 || page[0].ID != "c" {
		t.Fatalf("revoked/deleted maps %v %v", page, err)
	}
	if ids, err := s.InvitationCandidates(ctx, "guest", 99); err != nil || len(ids) != 1 || ids[0] != "c" {
		t.Fatalf("stale inbox %v %v", ids, err)
	}
}

func TestOnlyOneConcurrentRevisionWins(t *testing.T) {
	path := filepath.Join(t.TempDir(), "share.sqlite3")
	stores := []*Store{openStore(t, path), openStore(t, path)}
	ctx := context.Background()
	head, err := stores[0].CompareAndSwapHead(ctx, "map", "", protocol.Head{})
	if err != nil {
		t.Fatal(err)
	}
	var wg sync.WaitGroup
	results := make(chan error, 12)
	for i := range cap(results) {
		wg.Go(func() {
			_, err := stores[i%len(stores)].CompareAndSwapHead(ctx, "map", head.Rev, head)
			results <- err
		})
	}
	wg.Wait()
	close(results)
	winners := 0
	for err := range results {
		if err == nil {
			winners++
		} else if !errors.Is(err, storage.ErrConflict) {
			t.Fatal(err)
		}
	}
	if winners != 1 {
		t.Fatalf("%d concurrent writes won", winners)
	}
}

func TestRejectsUnrelatedFilesAndUnknownSchema(t *testing.T) {
	ctx := t.Context()
	for _, stmt := range []string{"CREATE TABLE unrelated(a)", "PRAGMA application_id=0x4d534852; PRAGMA user_version=999"} {
		path := filepath.Join(t.TempDir(), "other.sqlite3")
		db, err := sql.Open("sqlite", path)
		if err != nil {
			t.Fatal(err)
		}
		if _, err := db.ExecContext(ctx, stmt); err != nil {
			t.Fatal(err)
		}
		db.Close()
		if s, err := Open(ctx, path); err == nil {
			s.Close()
			t.Fatal("unexpectedly opened unrelated schema")
		}
	}
}
