package couch

import (
	"context"
	"encoding/json"
	"fmt"
	"mindarchy/backend/internal/protocol"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
)

func TestMapDatabaseName(t *testing.T) {
	name, err := MapDatabaseName("acct_abc", "12345678-1234-1234-1234-123456789abc")
	if err != nil || name != "acct_abc_12345678-1234-1234-1234-123456789abc" {
		t.Fatalf("%q %v", name, err)
	}
	for _, owner := range []string{"", "_users", "Alice", "a/b", "../admin"} {
		if _, err := MapDatabaseName(protocol.AccountID(owner), "1234"); err == nil {
			t.Fatalf("accepted %q", owner)
		}
	}
}

func TestInitializeMapDoesNotPublishUnsafeDatabase(t *testing.T) {
	for _, creationStatus := range []int{201, 412} {
		t.Run(fmt.Sprint(creationStatus), func(t *testing.T) {
			published, securityCalls := false, 0
			server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				switch {
				case r.Method == "GET" && strings.HasPrefix(r.URL.Path, "/catalog/"):
					w.WriteHeader(404)
				case r.Method == "PUT" && (strings.HasPrefix(r.URL.Path, "/catalog/provision:") || r.URL.Path == "/acct_owner_map1/map:map1:provision"):
					w.WriteHeader(201)
					fmt.Fprint(w, `{"rev":"1-test"}`)
				case r.Method == "GET" && r.URL.Path == "/acct_owner_map1/map:map1:provision":
					w.WriteHeader(404)
				case r.Method == "PUT" && r.URL.Path == "/acct_owner_map1":
					w.WriteHeader(creationStatus)
				case r.Method == "PUT" && r.URL.Path == "/acct_owner_map1/_security":
					securityCalls++
					w.WriteHeader(403)
				default:
					published = true
					w.WriteHeader(500)
				}
			}))
			defer server.Close()
			store := NewMapStore(server.URL, "catalog", "admin", "synthetic")
			if err := store.InitializeMap(context.Background(), "map1", "acct_owner", "Map"); err == nil {
				t.Fatal("unsafe creation succeeded")
			}
			if published {
				t.Fatal("catalog or payload written before security succeeded")
			}
			if creationStatus == 412 && securityCalls != 0 {
				t.Fatal("modified pre-existing database security")
			}
		})
	}
}

func TestInitializeMapResumesAfterSecurityFailure(t *testing.T) {
	docs := map[string]document{}
	created := false
	denySecurity := true
	server := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		path := r.URL.Path
		if path == "/acct_owner_map1" && r.Method == "PUT" {
			if created {
				w.WriteHeader(412)
			} else {
				created = true
				w.WriteHeader(201)
			}
			return
		}
		if path == "/acct_owner_map1/_security" {
			if denySecurity {
				w.WriteHeader(403)
			} else {
				w.WriteHeader(200)
			}
			return
		}
		if r.Method == "GET" {
			d, ok := docs[path]
			if !ok {
				w.WriteHeader(404)
				return
			}
			json.NewEncoder(w).Encode(d)
			return
		}
		if r.Method == "PUT" {
			if _, ok := docs[path]; ok {
				w.WriteHeader(409)
				return
			}
			var d document
			if json.NewDecoder(r.Body).Decode(&d) != nil {
				w.WriteHeader(400)
				return
			}
			d.Rev = "1-test"
			docs[path] = d
			w.WriteHeader(201)
			fmt.Fprint(w, `{"rev":"1-test"}`)
			return
		}
		w.WriteHeader(500)
	}))
	defer server.Close()
	store := NewMapStore(server.URL, "catalog", "admin", "synthetic")
	if err := store.InitializeMap(context.Background(), "map1", "acct_owner", "Map"); err == nil {
		t.Fatal("security failure ignored")
	}
	if _, ok := docs["/catalog/map:map1:head"]; ok {
		t.Fatal("published unsafe database")
	}
	denySecurity = false
	restarted := NewMapStore(server.URL, "catalog", "admin", "synthetic")
	if err := restarted.InitializeMap(context.Background(), "map1", "acct_owner", "Map"); err != nil {
		t.Fatal(err)
	}
	if docs["/catalog/map:map1:head"].Database != "acct_owner_map1" {
		t.Fatal("route not published after recovery")
	}
}
