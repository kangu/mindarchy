package config

import (
	"fmt"
	"net/url"
	"os"
	"strconv"
	"time"
)

const (
	CouchDB = "couchdb"
	SQLite  = "sqlite"
)

type Config struct {
	ListenAddr    string
	Storage       string
	SQLitePath    string
	SecureCookies bool
	CouchURL      string
	CouchDatabase string
	CouchUser     string
	CouchPassword string
	OIDCIssuer    string
	OIDCAudience  string
	ReadTimeout   time.Duration
	WriteTimeout  time.Duration
	IdleTimeout   time.Duration
}

func FromEnv() (Config, error) {
	c := Config{
		ListenAddr:    env("MINDARCHY_LISTEN_ADDR", "127.0.0.1:8080"),
		Storage:       env("MINDARCHY_STORAGE", CouchDB),
		SQLitePath:    env("MINDARCHY_SQLITE_PATH", "data/mindarchy.sqlite3"),
		CouchURL:      env("MINDARCHY_COUCHDB_URL", "http://127.0.0.1:5984"),
		CouchDatabase: env("MINDARCHY_COUCHDB_DATABASE", "mindarchy-content"),
		CouchUser:     os.Getenv("MINDARCHY_COUCHDB_USER"),
		CouchPassword: os.Getenv("MINDARCHY_COUCHDB_PASSWORD"),
		OIDCIssuer:    os.Getenv("MINDARCHY_OIDC_ISSUER"),
		OIDCAudience:  os.Getenv("MINDARCHY_OIDC_AUDIENCE"),
		ReadTimeout:   duration("MINDARCHY_READ_TIMEOUT", 15*time.Second),
		WriteTimeout:  duration("MINDARCHY_WRITE_TIMEOUT", 15*time.Second),
		IdleTimeout:   duration("MINDARCHY_IDLE_TIMEOUT", 60*time.Second),
	}
	var err error
	c.SecureCookies, err = strconv.ParseBool(env("MINDARCHY_SECURE_COOKIES", "false"))
	if err != nil {
		return Config{}, fmt.Errorf("MINDARCHY_SECURE_COOKIES must be true or false")
	}
	switch c.Storage {
	case CouchDB:
		parsed, err := url.Parse(c.CouchURL)
		if err != nil || parsed.Scheme != "http" && parsed.Scheme != "https" || parsed.Host == "" || parsed.User != nil || parsed.RawQuery != "" || parsed.Fragment != "" {
			return Config{}, fmt.Errorf("MINDARCHY_COUCHDB_URL must be an absolute http(s) URL without credentials, query or fragment")
		}
		if c.CouchUser == "" || c.CouchPassword == "" {
			return Config{}, fmt.Errorf("CouchDB credentials are required (or set MINDARCHY_STORAGE=sqlite)")
		}
		if c.CouchDatabase[0] == '_' {
			return Config{}, fmt.Errorf("MINDARCHY_COUCHDB_DATABASE cannot be a system database")
		}
	case SQLite:
		if c.SQLitePath == ":memory:" {
			return Config{}, fmt.Errorf("MINDARCHY_SQLITE_PATH must name a persistent file")
		}
	default:
		return Config{}, fmt.Errorf("MINDARCHY_STORAGE must be couchdb or sqlite")
	}
	if (c.OIDCIssuer == "") != (c.OIDCAudience == "") {
		return Config{}, fmt.Errorf("MINDARCHY_OIDC_ISSUER and MINDARCHY_OIDC_AUDIENCE must be set together")
	}
	return c, nil
}

func env(name, fallback string) string {
	if value := os.Getenv(name); value != "" {
		return value
	}
	return fallback
}
func duration(name string, fallback time.Duration) time.Duration {
	if value := os.Getenv(name); value != "" {
		if parsed, err := time.ParseDuration(value); err == nil && parsed > 0 {
			return parsed
		}
	}
	return fallback
}
