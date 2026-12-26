// Package sqlite is the single-file backend for Mindarchy Share.
package sqlite

import (
	"bytes"
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"fmt"
	"net/url"
	"os"
	"path/filepath"

	_ "modernc.org/sqlite"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

type Store struct {
	db     *sql.DB
	logins chan struct{}
}

var _ storage.Backend = (*Store)(nil)

const schema = `
CREATE TABLE heads (id TEXT PRIMARY KEY, rev INTEGER NOT NULL, payload BLOB NOT NULL);
CREATE TABLE records (id TEXT PRIMARY KEY, payload BLOB NOT NULL);
CREATE TABLE members (
    map_id TEXT NOT NULL, account TEXT NOT NULL, PRIMARY KEY(map_id, account)
) WITHOUT ROWID;
CREATE INDEX by_account ON members(account, map_id);
CREATE TABLE pending (
    map_id TEXT NOT NULL, account TEXT NOT NULL, expires INTEGER NOT NULL, PRIMARY KEY(map_id, account)
) WITHOUT ROWID;
CREATE INDEX inbox ON pending(account, expires, map_id);
CREATE TABLE users (name TEXT PRIMARY KEY, salt BLOB NOT NULL, password_hash BLOB NOT NULL);
CREATE TABLE sessions (digest BLOB PRIMARY KEY, name TEXT NOT NULL REFERENCES users(name), expires INTEGER NOT NULL);
CREATE INDEX session_expiry ON sessions(expires);
CREATE INDEX session_user ON sessions(name);
PRAGMA application_id = 0x4d534852;
PRAGMA user_version = 1;
`

func Open(ctx context.Context, path string) (*Store, error) {
	if path == "" || path == ":memory:" {
		return nil, errors.New("SQLite requires a persistent file path")
	}
	path, err := filepath.Abs(path)
	if err != nil {
		return nil, err
	}
	if err := os.MkdirAll(filepath.Dir(path), 0700); err != nil {
		return nil, err
	}
	// SQLite normally creates files with 0644. The database contains both
	// private documents and password hashes, even before the first backup.
	f, err := os.OpenFile(path, os.O_CREATE|os.O_EXCL|os.O_RDWR, 0600)
	if err == nil {
		if err := f.Close(); err != nil {
			return nil, err
		}
	} else if !errors.Is(err, os.ErrExist) {
		return nil, err
	}
	u := url.URL{Scheme: "file", Path: filepath.ToSlash(path)}
	// Apply connection-local settings on every reopen. Serialize writes before
	// reading any rows in a transaction, including during account maintenance.
	db, err := sql.Open("sqlite", u.String()+"?mode=rw&_pragma=busy_timeout(5000)&_pragma=foreign_keys(1)&_pragma=synchronous(FULL)&_txlock=immediate")
	if err != nil {
		return nil, err
	}
	db.SetMaxOpenConns(1)
	s := &Store{db: db, logins: make(chan struct{}, 2)}
	if err := s.initialize(ctx); err != nil {
		db.Close()
		return nil, fmt.Errorf("open SQLite file %s: %w", path, err)
	}
	return s, nil
}

func (s *Store) initialize(ctx context.Context) error {
	var app, version int
	if err := s.db.QueryRowContext(ctx, "PRAGMA application_id").Scan(&app); err != nil {
		return err
	}
	if err := s.db.QueryRowContext(ctx, "PRAGMA user_version").Scan(&version); err != nil {
		return err
	}
	switch {
	case app == 0 && version == 0:
		var count int
		if err := s.db.QueryRowContext(ctx, "SELECT count(*) FROM sqlite_schema").Scan(&count); err != nil {
			return err
		}
		if count != 0 {
			return errors.New("file already contains a different SQLite database")
		}
		if err := s.transaction(ctx, func(tx *sql.Tx) error {
			_, err := tx.ExecContext(ctx, schema)
			return err
		}); err != nil {
			return err
		}
	case app != 0x4d534852 || version != 1:
		return fmt.Errorf("unsupported SQLite application or schema version (%d, %d)", app, version)
	}
	var mode string
	if err := s.db.QueryRowContext(ctx, "PRAGMA journal_mode=WAL").Scan(&mode); err != nil {
		return err
	}
	if mode != "wal" {
		return fmt.Errorf("SQLite WAL mode unavailable (got %s)", mode)
	}
	return s.Ping(ctx)
}

func (s *Store) transaction(ctx context.Context, fn func(*sql.Tx) error) error {
	tx, err := s.db.BeginTx(ctx, nil)
	if err != nil {
		return err
	}
	defer tx.Rollback()
	if err := fn(tx); err != nil {
		return err
	}
	return tx.Commit()
}

func (s *Store) Close() error { return s.db.Close() }

func (s *Store) Ping(ctx context.Context) error {
	var ok int
	return s.db.QueryRowContext(ctx, "SELECT EXISTS(SELECT 1 FROM heads)").Scan(&ok)
}

func (s *Store) LoadHead(ctx context.Context, id protocol.MapID) (protocol.Head, error) {
	var payload []byte
	var rev string
	err := s.db.QueryRowContext(ctx, "SELECT rev, payload FROM heads WHERE id = ?", id).Scan(&rev, &payload)
	if errors.Is(err, sql.ErrNoRows) {
		return protocol.Head{}, storage.ErrNotFound
	}
	if err != nil {
		return protocol.Head{}, err
	}
	var head protocol.Head
	if err := json.Unmarshal(payload, &head); err != nil {
		return protocol.Head{}, err
	}
	head.Rev = rev
	return head, nil
}

// CompareAndSwapHead publishes the authoritative head and its visibility in
// both account indexes in a single transaction. Rev changes on ACL edits too,
// independently of the live edit sequence.
func (s *Store) CompareAndSwapHead(ctx context.Context, id protocol.MapID, expected string, next protocol.Head) (protocol.Head, error) {
	next.Rev = ""
	payload, err := json.Marshal(next)
	if err != nil {
		return protocol.Head{}, err
	}
	err = s.transaction(ctx, func(tx *sql.Tx) error {
		var row *sql.Row
		if expected == "" {
			row = tx.QueryRowContext(ctx, "INSERT INTO heads VALUES (?, 1, ?) ON CONFLICT(id) DO NOTHING RETURNING rev", id, payload)
		} else {
			row = tx.QueryRowContext(ctx, "UPDATE heads SET rev=rev+1, payload=? WHERE id=? AND CAST(rev AS TEXT)=? RETURNING rev", payload, id, expected)
		}
		if err := row.Scan(&next.Rev); errors.Is(err, sql.ErrNoRows) {
			return storage.ErrConflict
		} else if err != nil {
			return err
		}
		if _, err := tx.ExecContext(ctx, "DELETE FROM members WHERE map_id=?", id); err != nil {
			return err
		}
		if _, err := tx.ExecContext(ctx, "DELETE FROM pending WHERE map_id=?", id); err != nil {
			return err
		}
		if next.Deleted {
			return nil
		}
		for account, role := range next.ACL {
			if role != "" {
				if _, err := tx.ExecContext(ctx, "INSERT INTO members VALUES (?, ?)", id, account); err != nil {
					return err
				}
			}
		}
		for account, offer := range next.PendingInvitations {
			if _, err := tx.ExecContext(ctx, "INSERT INTO pending VALUES (?, ?, ?)", id, account, offer.ExpiresAt); err != nil {
				return err
			}
		}
		return nil
	})
	if err != nil {
		return protocol.Head{}, err
	}
	return next, nil
}

func (s *Store) GetImmutable(ctx context.Context, id string) ([]byte, error) {
	var payload []byte
	err := s.db.QueryRowContext(ctx, "SELECT payload FROM records WHERE id=?", id).Scan(&payload)
	if errors.Is(err, sql.ErrNoRows) {
		return nil, storage.ErrNotFound
	}
	return payload, err
}

func (s *Store) PutImmutable(ctx context.Context, id string, value []byte) error {
	return s.PutImmutables(ctx, map[string][]byte{id: value})
}

func (s *Store) PutImmutables(ctx context.Context, values map[string][]byte) error {
	return s.transaction(ctx, func(tx *sql.Tx) error {
		for id, value := range values {
			result, err := tx.ExecContext(ctx, "INSERT INTO records VALUES (?, COALESCE(?, x'')) ON CONFLICT(id) DO NOTHING", id, value)
			if err != nil {
				return err
			}
			if n, err := result.RowsAffected(); err != nil {
				return err
			} else if n == 0 {
				var old []byte
				if err := tx.QueryRowContext(ctx, "SELECT payload FROM records WHERE id=?", id).Scan(&old); err != nil {
					return err
				}
				if !bytes.Equal(old, value) {
					return storage.ErrConflict
				}
			}
		}
		return nil
	})
}

func (s *Store) DeleteImmutable(ctx context.Context, id string) error {
	_, err := s.db.ExecContext(ctx, "DELETE FROM records WHERE id=?", id)
	return err
}
