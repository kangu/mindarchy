// Package app wires the server and its administrative commands to the same
// configured storage. Both variants use the exact same HTTP and room handlers.
package app

import (
	"context"
	"fmt"
	"io"

	"mindarchy/backend/internal/auth"
	"mindarchy/backend/internal/config"
	"mindarchy/backend/internal/couch"
	"mindarchy/backend/internal/httpapi"
	"mindarchy/backend/internal/rooms"
	"mindarchy/backend/internal/sharing"
	"mindarchy/backend/internal/sqlite"
	"mindarchy/backend/internal/storage"
)

type Database interface {
	storage.Backend
	auth.Accounts
	io.Closer
}

type App struct {
	DB       Database
	sessions auth.Sessions
	settings config.Config
}

func Open(ctx context.Context, c config.Config) (*App, error) {
	switch c.Storage {
	case config.SQLite:
		db, err := sqlite.Open(ctx, c.SQLitePath)
		if err != nil {
			return nil, err
		}
		return &App{DB: db, sessions: db, settings: c}, nil
	case config.CouchDB:
		db := couch.NewMapStore(c.CouchURL, c.CouchDatabase, c.CouchUser, c.CouchPassword)
		return &App{DB: db, sessions: auth.NewCouchSession(c.CouchURL), settings: c}, nil
	default:
		return nil, fmt.Errorf("unsupported storage %q", c.Storage)
	}
}

func (a *App) Init(ctx context.Context) error {
	if db, ok := a.DB.(*couch.MapStore); ok {
		return db.Bootstrap(ctx)
	}
	return a.DB.Ping(ctx)
}

func (a *App) API(ctx context.Context) (*httpapi.ProductionServer, error) {
	if db, ok := a.DB.(*couch.MapStore); ok {
		if err := db.EnsureIndexes(ctx); err != nil {
			return nil, fmt.Errorf("prepare CouchDB indexes (run init on a fresh install): %w", err)
		}
	}
	var verifier *auth.Verifier
	if a.settings.OIDCIssuer != "" {
		var err error
		verifier, err = auth.NewVerifier(ctx, a.settings.OIDCIssuer, a.settings.OIDCAudience)
		if err != nil {
			return nil, err
		}
	}
	service := sharing.NewPersistentService(a.DB)
	service.SetAccountIDResolver(auth.AccountIDForName)
	return httpapi.NewProductionServer(a.DB.Ping, verifier, service, a.sessions, rooms.NewManager(a.DB),
		httpapi.WithSecureCookies(a.settings.SecureCookies)), nil
}
