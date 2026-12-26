package app

import (
	"context"
	"flag"
	"fmt"
	"time"

	"mindarchy/backend/internal/config"
	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/rooms"
)

// Maintenance is shared by the standalone package and the original CLI.
func Maintenance(args []string) error {
	flags := flag.NewFlagSet("maintenance", flag.ContinueOnError)
	mapID := flags.String("map", "", "shared map ID (required)")
	action := flags.String("action", "checkpoint", "checkpoint or collect")
	keep := flags.Int("keep", 100, "number of recent full-state batches to retain")
	grace := flags.Duration("grace", 24*time.Hour, "delay before collection (minimum 1h)")
	apply := flags.Bool("apply", false, "perform the operation; default only inspects the head")
	timeout := flags.Duration("timeout", 10*time.Minute, "maintenance deadline")
	if err := flags.Parse(args); err != nil {
		if err == flag.ErrHelp {
			return nil
		}
		return err
	}
	if flags.NArg() != 0 || *mapID == "" || (*action != "checkpoint" && *action != "collect") {
		return fmt.Errorf("provide -map and -action checkpoint|collect")
	}
	settings, err := config.FromEnv()
	if err != nil {
		return err
	}
	ctx, cancel := context.WithTimeout(context.Background(), *timeout)
	defer cancel()
	a, err := Open(ctx, settings)
	if err != nil {
		return err
	}
	defer a.DB.Close()
	store := a.DB
	id := protocol.MapID(*mapID)
	head, err := store.LoadHead(ctx, id)
	if err != nil {
		return err
	}
	if !*apply {
		fmt.Printf("Inspection only: seq=%d snapshotSeq=%d pendingCollection=%t. Use -apply to %s.\n", head.Seq, head.SnapshotSeq, head.GarbageID != "", *action)
		return nil
	}
	manager := rooms.NewManager(store)
	var count int
	if *action == "checkpoint" {
		count, err = manager.Checkpoint(ctx, id, *keep, *grace, time.Now().UTC())
	} else {
		count, err = manager.Collect(ctx, id, time.Now().UTC())
	}
	if err != nil {
		return err
	}
	fmt.Printf("%s: %d historical records scheduled or collected\n", *action, count)
	return nil
}
