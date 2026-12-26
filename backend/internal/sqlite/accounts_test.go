package sqlite

import (
	"bytes"
	"errors"
	"net/http"
	"net/http/httptest"
	"path/filepath"
	"testing"
	"time"

	"mindarchy/backend/internal/auth"
)

func TestAccountsAndSessions(t *testing.T) {
	path := filepath.Join(t.TempDir(), "share.db")
	s := openStore(t, path)
	ctx := t.Context()
	name, password := "Ada@example.com", "test-only-password"
	if err := s.AddUser(ctx, name, password); err != nil {
		t.Fatal(err)
	}
	if err := s.AddUser(ctx, name, "another-password"); !errors.Is(err, auth.ErrUserExists) {
		t.Fatalf("duplicate account: %v", err)
	}
	if err := s.SetPassword(ctx, "not-a-user", password); !errors.Is(err, auth.ErrUnknownUser) {
		t.Fatalf("unknown user: %v", err)
	}
	for _, bad := range []string{"acct_abc", "", "trailing ", "_admin", "a/b"} {
		if s.AddUser(ctx, bad, password) == nil {
			t.Fatalf("accepted %q", bad)
		}
	}
	if _, _, err := s.Login(ctx, name, "another-password"); !errors.Is(err, auth.ErrInvalidCredentials) {
		t.Fatalf("incorrect password: %v", err)
	}
	if _, _, err := s.Login(ctx, "missing", password); !errors.Is(err, auth.ErrInvalidCredentials) {
		t.Fatalf("unknown user: %v", err)
	}
	id, token, err := s.Login(ctx, name, password)
	if err != nil || id.Account != auth.AccountIDForName(name) || id.DisplayName != name || token == "" {
		t.Fatalf("login %v %v", id, err)
	}
	var salt, hash, digest []byte
	var expires int64
	if err := s.db.QueryRow("SELECT salt,password_hash,digest,expires FROM users JOIN sessions USING (name)").Scan(&salt, &hash, &digest, &expires); err != nil {
		t.Fatal(err)
	}
	if len(salt) != 16 || len(hash) != 32 || len(digest) != 32 || bytes.Equal(hash, []byte(password)) || bytes.Equal(digest, []byte(token)) || expires <= time.Now().Unix() || expires > time.Now().Add(sessionLifetime).Unix() {
		t.Fatal("invalid credentials or session record")
	}
	request := httptest.NewRequest(http.MethodGet, "/v1/me", nil)
	if _, err := s.Verify(ctx, request); err == nil {
		t.Fatal("missing cookie accepted")
	}
	request.AddCookie(&http.Cookie{Name: "AuthSession", Value: token})
	s.Close()
	s = openStore(t, path)
	if got, err := s.Verify(ctx, request); err != nil || got != id {
		t.Fatalf("session after restart: %v %v", got, err)
	}
	if err := s.SetPassword(ctx, name, "replacement-password"); err != nil {
		t.Fatal(err)
	}
	if _, err := s.Verify(ctx, request); err == nil {
		t.Fatal("old session survived password reset")
	}
	if _, _, err := s.Login(ctx, name, password); err == nil {
		t.Fatal("old password still worked")
	}
	same, newToken, err := s.Login(ctx, name, "replacement-password")
	if err != nil || same != id || newToken == token {
		t.Fatalf("reset login %v %v", same, err)
	}
	request.Header.Del("Cookie")
	request.AddCookie(&http.Cookie{Name: "AuthSession", Value: newToken})
	if _, err := s.db.Exec("UPDATE sessions SET expires=?", time.Now().Unix()); err != nil {
		t.Fatal(err)
	}
	if _, err := s.Verify(ctx, request); err == nil {
		t.Fatal("expired session accepted")
	}
	if _, _, err := s.Login(ctx, name, "replacement-password"); err != nil {
		t.Fatal(err)
	}
	var count int
	if err := s.db.QueryRow("SELECT count(*) FROM sessions").Scan(&count); err != nil || count != 1 {
		t.Fatalf("expired session cleanup: %d %v", count, err)
	}
}
