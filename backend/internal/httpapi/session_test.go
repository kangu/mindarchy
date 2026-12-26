package httpapi

import (
	"context"
	"errors"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"

	"mindarchy/backend/internal/auth"
	"mindarchy/backend/internal/sharing"
)

type loginStub struct{ err error }

func (s loginStub) Login(_ context.Context, name, _ string) (auth.Identity, string, error) {
	return auth.NamedIdentity("test", name), "test-session", s.err
}

func (loginStub) Verify(context.Context, *http.Request) (auth.Identity, error) {
	return auth.Identity{}, auth.ErrInvalidCredentials
}

func TestSessionLogin(t *testing.T) {
	// A 401 tells the desktop to discard the saved password. An unavailable
	// storage service must produce a retryable response without setting a cookie.
	for _, test := range []struct {
		name   string
		secure bool
		err    error
		status int
	}{
		{"loopback", false, nil, http.StatusOK},
		{"https proxy", true, nil, http.StatusOK},
		{"invalid credentials", false, auth.ErrInvalidCredentials, http.StatusUnauthorized},
		{"unavailable", false, errors.New("storage unavailable"), http.StatusServiceUnavailable},
	} {
		t.Run(test.name, func(t *testing.T) {
			server := NewProductionServer(nil, nil, sharing.NewService(), loginStub{test.err}, nil, WithSecureCookies(test.secure))
			defer server.Close()
			req := httptest.NewRequest(http.MethodPost, "/v1/auth/session", strings.NewReader(`{"username":"ada","password":"test-only"}`))
			recorder := httptest.NewRecorder()
			server.Handler().ServeHTTP(recorder, req)
			res := recorder.Result()
			defer res.Body.Close()
			if res.StatusCode != test.status {
				t.Fatalf("got HTTP %d, want %d", res.StatusCode, test.status)
			}
			cookies := res.Cookies()
			if test.err != nil {
				if len(cookies) != 0 {
					t.Fatal("login failure set a session cookie")
				}
				return
			}
			if len(cookies) != 1 || res.Header.Get("Cache-Control") != "no-store" {
				t.Fatal("missing session cookie or cache directive")
			}
			cookie := cookies[0]
			if cookie.Name != "AuthSession" || !cookie.HttpOnly || cookie.Path != "/" ||
				cookie.SameSite != http.SameSiteLaxMode || cookie.Secure != test.secure {
				t.Fatal("incorrect session cookie attributes")
			}
		})
	}
}
