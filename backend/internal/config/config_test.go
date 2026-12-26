package config

import "testing"

func TestStorageConfiguration(t *testing.T) {
	for _, key := range []string{"STORAGE", "SQLITE_PATH", "COUCHDB_URL", "COUCHDB_DATABASE", "COUCHDB_USER", "COUCHDB_PASSWORD", "OIDC_ISSUER", "OIDC_AUDIENCE", "SECURE_COOKIES", "LISTEN_ADDR"} {
		t.Setenv("MINDARCHY_"+key, "")
	}
	if _, err := FromEnv(); err == nil {
		t.Fatal("unconfigured legacy server switched to SQLite")
	}
	t.Setenv("MINDARCHY_COUCHDB_USER", "admin")
	t.Setenv("MINDARCHY_COUCHDB_PASSWORD", "test-only")
	c, err := FromEnv()
	if err != nil || c.Storage != CouchDB || c.CouchDatabase != "mindarchy-content" || c.ListenAddr != "127.0.0.1:8080" {
		t.Fatalf("legacy configuration: %v", err)
	}
	t.Setenv("MINDARCHY_COUCHDB_URL", "bogus")
	if _, err := FromEnv(); err == nil {
		t.Fatal("invalid URL accepted")
	}
	t.Setenv("MINDARCHY_STORAGE", "sqlite")
	t.Setenv("MINDARCHY_COUCHDB_USER", "")
	t.Setenv("MINDARCHY_COUCHDB_PASSWORD", "")
	t.Setenv("MINDARCHY_SECURE_COOKIES", "true")
	c, err = FromEnv()
	if err != nil || c.Storage != SQLite || c.SQLitePath != "data/mindarchy.sqlite3" || !c.SecureCookies {
		t.Fatalf("SQLite defaults: %v", err)
	}
	for key, value := range map[string]string{"STORAGE": "squlite", "SQLITE_PATH": ":memory:", "OIDC_AUDIENCE": "missing-issuer", "SECURE_COOKIES": "wrong"} {
		t.Run(key, func(t *testing.T) {
			t.Setenv("MINDARCHY_"+key, value)
			if _, err := FromEnv(); err == nil {
				t.Fatalf("accepted %s=%s", key, value)
			}
		})
	}
}
