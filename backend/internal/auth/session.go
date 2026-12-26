package auth

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"net/http"
	"regexp"
	"strings"
	"unicode/utf8"

	"mindarchy/backend/internal/protocol"
)

type Sessions interface {
	Login(context.Context, string, string) (Identity, string, error)
	Verify(context.Context, *http.Request) (Identity, error)
}

// Account changes are only available from the local administration command.
type Accounts interface {
	AddUser(context.Context, string, string) error
	SetPassword(context.Context, string, string) error
}

var (
	ErrInvalidCredentials = errors.New("invalid username or password")
	ErrUserExists         = errors.New("user already exists")
	ErrUnknownUser        = errors.New("no such user")
	usernamePattern       = regexp.MustCompile(`^[a-zA-Z0-9][a-zA-Z0-9.@_+-]{0,127}$`)
)

func ValidateAccount(name, password string) error {
	if !usernamePattern.MatchString(name) || strings.HasPrefix(name, "acct_") {
		return errors.New("use 1–128 letters, digits or . @ _ + - starting with a letter or digit (acct_ is reserved)")
	}
	if !utf8.ValidString(password) || len(password) < 8 || len(password) > 1024 || strings.TrimSpace(password) == "" || strings.ContainsAny(password, "\r\n\x00") {
		return errors.New("use a nonblank password of 8–1024 bytes on one line")
	}
	return nil
}

// The original username namespace is part of the on-disk and desktop identity
// contract. Both backends must resolve a username to the same account ID.
func AccountIDForName(name string) protocol.AccountID {
	digest := sha256.Sum256([]byte("couchdb\x00" + name))
	return protocol.AccountID("acct_" + hex.EncodeToString(digest[:]))
}

func NamedIdentity(issuer, name string) Identity {
	return Identity{Account: AccountIDForName(name), Issuer: issuer, Subject: name, DisplayName: name}
}
