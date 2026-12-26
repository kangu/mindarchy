package sqlite

import (
	"context"
	"crypto/rand"
	"crypto/sha256"
	"crypto/subtle"
	"database/sql"
	"encoding/base64"
	"errors"
	"net/http"
	"time"

	"golang.org/x/crypto/argon2"

	"mindarchy/backend/internal/auth"
)

var _ auth.Accounts = (*Store)(nil)
var _ auth.Sessions = (*Store)(nil)

// These parameters are part of SQLite schema v1. The desktop renews its
// short-lived session every five minutes, as it does with CouchDB.
const sessionLifetime = 10 * time.Minute

func passwordHash(password string, salt []byte) []byte {
	return argon2.IDKey([]byte(password), salt, 2, 32*1024, 1, 32)
}

func (s *Store) AddUser(ctx context.Context, name, password string) error {
	if err := auth.ValidateAccount(name, password); err != nil {
		return err
	}
	salt := make([]byte, 16)
	rand.Read(salt)
	result, err := s.db.ExecContext(ctx, `INSERT INTO users(name, salt, password_hash) VALUES (?, ?, ?)
		ON CONFLICT(name) DO NOTHING`, name, salt, passwordHash(password, salt))
	if err != nil {
		return err
	}
	if n, err := result.RowsAffected(); err != nil {
		return err
	} else if n == 0 {
		return auth.ErrUserExists
	}
	return nil
}

func (s *Store) SetPassword(ctx context.Context, name, password string) error {
	if err := auth.ValidateAccount(name, password); err != nil {
		return err
	}
	salt := make([]byte, 16)
	rand.Read(salt)
	hash := passwordHash(password, salt)
	return s.transaction(ctx, func(tx *sql.Tx) error {
		result, err := tx.ExecContext(ctx, "UPDATE users SET salt=?, password_hash=? WHERE name=?", salt, hash, name)
		if err != nil {
			return err
		}
		if n, err := result.RowsAffected(); err != nil {
			return err
		} else if n == 0 {
			return auth.ErrUnknownUser
		}
		_, err = tx.ExecContext(ctx, "DELETE FROM sessions WHERE name=?", name)
		return err
	})
}

func (s *Store) Login(ctx context.Context, name, password string) (auth.Identity, string, error) {
	// Bound simultaneous Argon2id work without holding a database connection
	// while hashing. Account lookups and map traffic can still make progress.
	select {
	case s.logins <- struct{}{}:
		defer func() { <-s.logins }()
	case <-ctx.Done():
		return auth.Identity{}, "", ctx.Err()
	case <-time.After(5 * time.Second):
		return auth.Identity{}, "", errors.New("login capacity exceeded")
	}
	var salt, hash []byte
	err := s.db.QueryRowContext(ctx, "SELECT salt, password_hash FROM users WHERE name=?", name).Scan(&salt, &hash)
	if errors.Is(err, sql.ErrNoRows) {
		// Do the same expensive work for unknown accounts.
		salt = make([]byte, 16)
	} else if err != nil {
		return auth.Identity{}, "", err
	}
	if subtle.ConstantTimeCompare(passwordHash(password, salt), hash) != 1 {
		return auth.Identity{}, "", auth.ErrInvalidCredentials
	}
	secret := make([]byte, 32)
	rand.Read(secret)
	token := base64.RawURLEncoding.EncodeToString(secret)
	digest := sha256.Sum256([]byte(token))
	now := time.Now()
	err = s.transaction(ctx, func(tx *sql.Tx) error {
		if _, err := tx.ExecContext(ctx, "DELETE FROM sessions WHERE expires<=?", now.Unix()); err != nil {
			return err
		}
		// A password reset while hashing must not create a new valid session.
		result, err := tx.ExecContext(ctx, `INSERT INTO sessions(digest, name, expires)
			SELECT ?, name, ? FROM users WHERE name=? AND password_hash=?`,
			digest[:], now.Add(sessionLifetime).Unix(), name, hash)
		if err != nil {
			return err
		}
		if n, err := result.RowsAffected(); err != nil {
			return err
		} else if n != 1 {
			return auth.ErrInvalidCredentials
		}
		return nil
	})
	if err != nil {
		return auth.Identity{}, "", err
	}
	return auth.NamedIdentity("sqlite", name), token, nil
}

func (s *Store) Verify(ctx context.Context, request *http.Request) (auth.Identity, error) {
	cookie, err := request.Cookie("AuthSession")
	if err != nil || cookie.Value == "" {
		return auth.Identity{}, auth.ErrInvalidCredentials
	}
	digest := sha256.Sum256([]byte(cookie.Value))
	var name string
	err = s.db.QueryRowContext(ctx, "SELECT name FROM sessions WHERE digest=? AND expires>?", digest[:], time.Now().Unix()).Scan(&name)
	if errors.Is(err, sql.ErrNoRows) {
		return auth.Identity{}, auth.ErrInvalidCredentials
	}
	if err != nil {
		return auth.Identity{}, err
	}
	return auth.NamedIdentity("sqlite", name), nil
}
