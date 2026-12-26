package integration

import (
	"context"
	"os"
	"os/exec"
	"sort"
	"testing"
	"time"

	"mindarchy/backend/internal/couch"
	"mindarchy/backend/internal/protocol"
)

// Provide the same account-scoped summaries as the CouchDB membership index
// for the in-memory integration fixture.
func (s *memCASStore) ListAccountMaps(_ context.Context, account protocol.AccountID, after string, limit int) ([]couch.MapSummary, string, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	var result []couch.MapSummary
	for id, head := range s.heads {
		if head.Deleted || head.ACL[account] == "" || string(id) <= after {
			continue
		}
		summary := couch.MapSummary{ID: id, Name: head.Name, ACL: map[string]string{string(account): head.ACL[account]}}
		for member, role := range head.ACL {
			if role == "owner" {
				summary.Owner = member
				break
			}
		}
		result = append(result, summary)
	}
	sort.Slice(result, func(i, j int) bool { return result[i].ID < result[j].ID })
	if len(result) > limit {
		return result[:limit], string(result[limit-1].ID), nil
	}
	return result, "", nil
}

// Run the real Qt sheet, client and WebSockets against production handlers.
// All accounts, maps and preferences belong to this one loopback test.
func TestDesktopSharing(t *testing.T) {
	binary := os.Getenv("MINDARCHY_UI_TEST")
	if binary == "" {
		t.Skip("set MINDARCHY_UI_TEST to the absolute path of the built ui_test")
	}
	server, _, _, _ := newLiveHarness(t)
	ctx, cancel := context.WithTimeout(context.Background(), 60*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, binary, "shareWithLoopbackServer")
	cmd.Env = append(os.Environ(), "MINDARCHY_TEST_SHARE_URL="+server.URL,
		"QT_QPA_PLATFORM=offscreen", "QT_QUICK_BACKEND=software",
		"XDG_DATA_HOME="+t.TempDir(), "XDG_CONFIG_HOME="+t.TempDir())
	output, err := cmd.CombinedOutput()
	if err != nil {
		t.Fatalf("Qt sharing workflow failed: %v\n%s", err, output)
	}
	t.Log(string(output))
}
