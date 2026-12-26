package sqlite

import (
	"context"
	"encoding/json"
	"errors"

	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/storage"
)

func (s *Store) ListAccountMaps(ctx context.Context, account protocol.AccountID, after string, limit int) ([]storage.MapSummary, string, error) {
	if limit < 1 || limit > 200 {
		return nil, "", errors.New("invalid page size")
	}
	rows, err := s.db.QueryContext(ctx, `
		SELECT m.map_id, h.payload FROM members m JOIN heads h ON h.id = m.map_id
		WHERE m.account = ? AND m.map_id > ? ORDER BY m.map_id LIMIT ?`, account, after, limit+1)
	if err != nil {
		return nil, "", err
	}
	defer rows.Close()
	page := make([]storage.MapSummary, 0, limit)
	for rows.Next() {
		var id protocol.MapID
		var payload []byte
		if err := rows.Scan(&id, &payload); err != nil {
			return nil, "", err
		}
		var head protocol.Head
		if err := json.Unmarshal(payload, &head); err != nil {
			return nil, "", err
		}
		entry, visible := storage.Summary(id, account, head)
		if !visible {
			return nil, "", errors.New("inconsistent SQLite membership index")
		}
		if len(page) == limit {
			return page, string(page[limit-1].ID), nil
		}
		page = append(page, entry)
	}
	return page, "", rows.Err()
}

func (s *Store) InvitationCandidates(ctx context.Context, account protocol.AccountID, now int64) ([]protocol.MapID, error) {
	rows, err := s.db.QueryContext(ctx, "SELECT map_id FROM pending WHERE account=? AND expires>? ORDER BY expires, map_id", account, now)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	var ids []protocol.MapID
	for rows.Next() {
		var id protocol.MapID
		if err := rows.Scan(&id); err != nil {
			return nil, err
		}
		ids = append(ids, id)
	}
	return ids, rows.Err()
}
