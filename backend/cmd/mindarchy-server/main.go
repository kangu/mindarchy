package main

import (
	"bytes"
	"context"
	"errors"
	"fmt"
	"io"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"

	"golang.org/x/term"

	"mindarchy/backend/internal/app"
	"mindarchy/backend/internal/config"
)

const usage = `Usage: mindarchy-server [serve | init | add-user NAME | passwd NAME | maintenance FLAGS]
Configure with MINDARCHY_STORAGE=sqlite or MINDARCHY_STORAGE=couchdb.
Passwords are read from a terminal or a single line on standard input.`

func main() {
	if err := run(os.Args[1:]); err != nil {
		log.Fatal(err)
	}
}

func run(args []string) error {
	if len(args) == 0 {
		args = []string{"serve"}
	}
	cmd := args[0]
	switch cmd {
	case "-h", "--help", "help":
		fmt.Println(usage)
		return nil
	case "maintenance":
		return app.Maintenance(args[1:])
	case "add-user", "passwd":
		if len(args) != 2 {
			return errors.New(usage)
		}
	case "serve", "init":
		if len(args) != 1 {
			return errors.New(usage)
		}
	default:
		return errors.New(usage)
	}
	settings, err := config.FromEnv()
	if err != nil {
		return err
	}
	var password string
	if cmd == "add-user" || cmd == "passwd" {
		password, err = readPassword(os.Stdin)
		if err != nil {
			return err
		}
	}
	ctx, cancel := context.WithTimeout(context.Background(), settings.WriteTimeout)
	defer cancel()
	a, err := app.Open(ctx, settings)
	if err != nil {
		return err
	}
	defer a.DB.Close()
	switch cmd {
	case "init":
		if err := a.Init(ctx); err != nil {
			return err
		}
		fmt.Printf("Mindarchy storage ready (%s).\n", settings.Storage)
		return nil
	case "add-user":
		if err := a.DB.AddUser(ctx, args[1], password); err != nil {
			return err
		}
		fmt.Printf("Created account %s. Sign in once before receiving invitations.\n", args[1])
		return nil
	case "passwd":
		if err := a.DB.SetPassword(ctx, args[1], password); err != nil {
			return err
		}
		fmt.Printf("Updated password for %s.\n", args[1])
		return nil
	}
	api, err := a.API(ctx)
	if err != nil {
		return err
	}
	cancel()
	defer api.Close() // Flush pending rooms before closing storage.
	server := &http.Server{
		Addr: settings.ListenAddr, Handler: api.Handler(),
		ReadTimeout: settings.ReadTimeout, WriteTimeout: settings.WriteTimeout, IdleTimeout: settings.IdleTimeout,
	}
	stop, stopSignal := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer stopSignal()
	shutdownDone := make(chan error, 1)
	go func() {
		<-stop.Done()
		shutdown, cancel := context.WithTimeout(context.Background(), settings.WriteTimeout)
		defer cancel()
		shutdownDone <- server.Shutdown(shutdown)
	}()
	log.Printf("Mindarchy Share listening on %s (%s)", settings.ListenAddr, settings.Storage)
	if err := server.ListenAndServe(); !errors.Is(err, http.ErrServerClosed) {
		return err
	}
	return <-shutdownDone
}

func readPassword(in *os.File) (string, error) {
	if !term.IsTerminal(int(in.Fd())) {
		data, err := io.ReadAll(io.LimitReader(in, 1027))
		if err != nil {
			return "", err
		}
		return string(bytes.TrimSuffix(bytes.TrimSuffix(data, []byte("\n")), []byte("\r"))), nil
	}
	prompt := func(label string) ([]byte, error) {
		fmt.Fprint(os.Stderr, label)
		password, err := term.ReadPassword(int(in.Fd()))
		fmt.Fprintln(os.Stderr)
		return password, err
	}
	first, err := prompt("New password: ")
	if err != nil {
		return "", err
	}
	second, err := prompt("Repeat password: ")
	if err != nil {
		return "", err
	}
	if !bytes.Equal(first, second) {
		return "", errors.New("passwords did not match")
	}
	return string(first), nil
}
