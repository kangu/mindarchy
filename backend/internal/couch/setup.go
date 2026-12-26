package couch

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"time"

	"mindarchy/backend/internal/auth"
)

// Bootstrap is an explicit install step. Normal startup never creates a new
// empty catalog in place of a missing production database.
func (s *MapStore) Bootstrap(ctx context.Context) error {
	for _, name := range []string{"_users", "_replicator", "_global_changes", s.catalog.db} {
		db := s.physical(name)
		res, err := db.adminRequest(ctx, http.MethodPut, "", nil)
		if err != nil {
			return err
		}
		res.Body.Close()
		switch res.StatusCode {
		case http.StatusCreated, http.StatusAccepted:
			if name == s.catalog.db {
				if err := db.restrictAccess(ctx); err != nil {
					return err
				}
			}
		case http.StatusPreconditionFailed:
			// Already present. Do not overwrite an existing operator's ACLs.
		default:
			return fmt.Errorf("create CouchDB database %s: HTTP %d", name, res.StatusCode)
		}
	}
	return s.EnsureIndexes(ctx)
}

func (s *StoreClient) adminRequest(ctx context.Context, method, suffix string, body any) (*http.Response, error) {
	var reader io.Reader
	if body != nil {
		payload, err := json.Marshal(body)
		if err != nil {
			return nil, err
		}
		reader = bytes.NewReader(payload)
	}
	req, err := http.NewRequestWithContext(ctx, method, s.base+"/"+url.PathEscape(s.db)+suffix, reader)
	if err != nil {
		return nil, err
	}
	req.SetBasicAuth(s.user, s.pass)
	req.Header.Set("Content-Type", "application/json")
	return s.client.Do(req)
}

func (s *StoreClient) restrictAccess(ctx context.Context) error {
	group := map[string][]string{"names": {s.user}, "roles": {"_admin"}}
	res, err := s.adminRequest(ctx, http.MethodPut, "/_security", map[string]any{"admins": group, "members": group})
	if err != nil {
		return err
	}
	defer res.Body.Close()
	if res.StatusCode < 200 || res.StatusCode >= 300 {
		return fmt.Errorf("secure CouchDB database %s: HTTP %d", s.db, res.StatusCode)
	}
	return nil
}

func (s *MapStore) AddUser(ctx context.Context, name, password string) error {
	return s.writeUser(ctx, name, password, false)
}

func (s *MapStore) SetPassword(ctx context.Context, name, password string) error {
	return s.writeUser(ctx, name, password, true)
}

func (s *MapStore) writeUser(ctx context.Context, name, password string, reset bool) error {
	if err := auth.ValidateAccount(name, password); err != nil {
		return err
	}
	if name == s.catalog.user {
		return errors.New("choose a username different from the CouchDB service account")
	}
	users := s.physical("_users")
	// CouchDB decodes a literal '+' as a space in a document path. Account
	// names cannot contain spaces, and QueryEscape always preserves '+' as %2B.
	path := "/" + url.QueryEscape("org.couchdb.user:"+name)
	doc := map[string]any{"type": "user", "name": name, "roles": []string{}}
	if reset {
		res, err := users.adminRequest(ctx, http.MethodGet, path, nil)
		if err != nil {
			return err
		}
		defer res.Body.Close()
		if res.StatusCode == http.StatusNotFound {
			return auth.ErrUnknownUser
		}
		if res.StatusCode != http.StatusOK {
			return fmt.Errorf("read CouchDB user: HTTP %d", res.StatusCode)
		}
		// Keep the revision, roles and custom fields. CouchDB owns password
		// hashing and generates fresh credentials when it sees "password".
		decoder := json.NewDecoder(io.LimitReader(res.Body, 1<<20))
		decoder.UseNumber()
		if decoder.Decode(&doc) != nil || doc["name"] != name || doc["type"] != "user" || doc["_rev"] == nil {
			return errors.New("invalid CouchDB user document")
		}
		for _, k := range []string{"password_scheme", "iterations", "derived_key", "salt", "password_sha", "pbkdf2_prf"} {
			delete(doc, k)
		}
	}
	doc["password"] = password
	res, err := users.adminRequest(ctx, http.MethodPut, path, doc)
	if err != nil {
		return err
	}
	defer res.Body.Close()
	switch res.StatusCode {
	case http.StatusCreated, http.StatusAccepted:
		return s.confirmLogin(ctx, name, password)
	case http.StatusConflict:
		if !reset {
			return auth.ErrUserExists
		}
		return errors.New("CouchDB user changed concurrently, retry the password reset")
	default:
		return fmt.Errorf("write CouchDB user: HTTP %d", res.StatusCode)
	}
}

// CouchDB can acknowledge a _users write before the session endpoint sees
// the new revision. Confirm the new credentials through the same endpoint
// used by the desktop before telling the administrator the change is ready.
func (s *MapStore) confirmLogin(ctx context.Context, name, password string) error {
	session := auth.NewCouchSession(s.catalog.base)
	for attempt := 0; ; attempt++ {
		id, _, err := session.Login(ctx, name, password)
		if err == nil && id.Subject == name {
			return nil
		}
		if !errors.Is(err, auth.ErrInvalidCredentials) || attempt == 3 {
			return errors.New("CouchDB saved the account but sign-in could not be confirmed, check its authentication settings")
		}
		select {
		case <-ctx.Done():
			return fmt.Errorf("CouchDB saved the account but sign-in confirmation timed out: %w", ctx.Err())
		case <-time.After(100 * time.Millisecond << attempt):
		}
	}
}
