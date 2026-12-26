package httpapi

import (
	"context"
	"encoding/base64"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"sort"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/coder/websocket"
	"github.com/coder/websocket/wsjson"
	"mindarchy/backend/internal/auth"
	"mindarchy/backend/internal/protocol"
	"mindarchy/backend/internal/rooms"
	"mindarchy/backend/internal/sharing"
	"mindarchy/backend/internal/storage"
)

const presenceDefaultTTL = 10 * time.Second

type ProductionServer struct {
	ready             func(context.Context) error
	verify            *auth.Verifier
	sharing           *sharing.Service
	session           auth.Sessions
	secureCookies     bool
	rooms             *rooms.Manager
	presenceTTLConfig time.Duration
	liveMu            sync.Mutex
	live              map[protocol.MapID]map[*livePeer]struct{}
	accountEvents     map[protocol.AccountID]map[*livePeer]struct{}
	presence          map[protocol.MapID]map[protocol.AccountID]presenceEntry
	janitorStop       chan struct{}
	janitorDone       chan struct{}
	closeOnce         sync.Once
}

type presenceEntry struct {
	lastSeen    time.Time
	displayName string
}

type presenceParticipant struct {
	AccountID string `json:"accountId"`
	Name      string `json:"name,omitempty"`
}

type ServerOption func(*ProductionServer)

func WithPresenceTTL(ttl time.Duration) ServerOption {
	return func(server *ProductionServer) { server.presenceTTLConfig = ttl }
}

// WithSecureCookies supports TLS terminating at a reverse proxy without
// trusting client-supplied forwarding headers.
func WithSecureCookies(enabled bool) ServerOption {
	return func(server *ProductionServer) { server.secureCookies = enabled }
}

type livePeer struct {
	conn     *websocket.Conn
	deviceID string
	mu       sync.Mutex
}

func (p *livePeer) write(ctx context.Context, value any) error {
	p.mu.Lock()
	defer p.mu.Unlock()
	return wsjson.Write(ctx, p.conn, value)
}

func NewProductionServer(ready func(context.Context) error, verify *auth.Verifier, service *sharing.Service, session auth.Sessions, manager *rooms.Manager, options ...ServerOption) *ProductionServer {
	server := &ProductionServer{ready: ready, verify: verify, sharing: service, session: session, rooms: manager, live: map[protocol.MapID]map[*livePeer]struct{}{}, accountEvents: map[protocol.AccountID]map[*livePeer]struct{}{}, presence: map[protocol.MapID]map[protocol.AccountID]presenceEntry{}, janitorStop: make(chan struct{}), janitorDone: make(chan struct{})}
	for _, option := range options {
		option(server)
	}
	if server.rooms != nil && service != nil {
		server.rooms.CheckTarget = func(_ context.Context, mapID protocol.MapID, account protocol.AccountID) error {
			role, err := service.Role(account, mapID)
			if err != nil || role == "viewer" {
				return rooms.ErrAccessDenied
			}
			return nil
		}
	}
	go server.presenceJanitor()
	return server
}

func (s *ProductionServer) presenceInterval() time.Duration {
	interval := s.presenceTTL() / 10
	if interval < 50*time.Millisecond {
		interval = 50 * time.Millisecond
	}
	return interval
}

func (s *ProductionServer) presenceTTL() time.Duration {
	if s.presenceTTLConfig > 0 {
		return s.presenceTTLConfig
	}
	return presenceDefaultTTL
}

func (s *ProductionServer) Close() {
	s.closeOnce.Do(func() {
		close(s.janitorStop)
		<-s.janitorDone
		if s.rooms != nil {
			ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
			defer cancel()
			_ = s.rooms.CloseLive(ctx)
		}
	})
}

func (s *ProductionServer) presenceJanitor() {
	defer close(s.janitorDone)
	ticker := time.NewTicker(s.presenceInterval())
	defer ticker.Stop()
	for {
		select {
		case <-s.janitorStop:
			return
		case <-ticker.C:
		}
		type sweep struct {
			mapID  protocol.MapID
			peers  []*livePeer
			roster []presenceParticipant
		}
		var sweeps []sweep
		s.liveMu.Lock()
		for mapID, entries := range s.presence {
			changed := false
			for account, entry := range entries {
				if time.Since(entry.lastSeen) > s.presenceTTL() {
					delete(entries, account)
					changed = true
				}
			}
			if len(entries) == 0 {
				delete(s.presence, mapID)
			}
			if changed && len(s.live[mapID]) > 0 {
				sweeps = append(sweeps, sweep{mapID: mapID, peers: s.peersLocked(mapID), roster: s.rosterLocked(mapID)})
			}
		}
		s.liveMu.Unlock()
		for _, item := range sweeps {
			ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
			for _, peer := range item.peers {
				_ = peer.write(ctx, presenceMessage(item.roster))
			}
			cancel()
		}
	}
}

func (s *ProductionServer) peersLocked(mapID protocol.MapID) []*livePeer {
	peers := make([]*livePeer, 0, len(s.live[mapID]))
	for peer := range s.live[mapID] {
		peers = append(peers, peer)
	}
	return peers
}

func (s *ProductionServer) rosterLocked(mapID protocol.MapID) []presenceParticipant {
	participants := make([]presenceParticipant, 0, len(s.presence[mapID]))
	for account, entry := range s.presence[mapID] {
		participants = append(participants, presenceParticipant{AccountID: string(account), Name: entry.displayName})
	}
	sort.Slice(participants, func(i, j int) bool { return participants[i].AccountID < participants[j].AccountID })
	return participants
}

func presenceMessage(participants []presenceParticipant) map[string]any {
	accounts := make([]string, 0, len(participants))
	for _, participant := range participants {
		accounts = append(accounts, participant.AccountID)
	}
	return map[string]any{"type": "presence", "accounts": accounts, "participants": participants}
}

func (s *ProductionServer) touchPresence(mapID protocol.MapID, identity auth.Identity) {
	s.liveMu.Lock()
	if s.presence[mapID] == nil {
		s.presence[mapID] = map[protocol.AccountID]presenceEntry{}
	}
	entry, existed := s.presence[mapID][identity.Account]
	nameChanged := identity.DisplayName != "" && identity.DisplayName != entry.displayName
	entry.lastSeen = time.Now()
	if nameChanged {
		entry.displayName = identity.DisplayName
	}
	s.presence[mapID][identity.Account] = entry
	if existed && !nameChanged {
		s.liveMu.Unlock()
		return
	}
	roster := s.rosterLocked(mapID)
	peers := s.peersLocked(mapID)
	s.liveMu.Unlock()
	s.broadcastPeers(context.Background(), peers, presenceMessage(roster))
}

func (s *ProductionServer) Handler() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("/healthz", func(w http.ResponseWriter, _ *http.Request) {
		writeJSON(w, http.StatusOK, map[string]string{"status": "alive"})
	})
	mux.HandleFunc("/readyz", s.readyHandler)
	mux.HandleFunc("/v1/me", s.meHandler)
	mux.HandleFunc("/v1/auth/session", s.sessionLogin)
	mux.HandleFunc("/v1/events", s.accountEventsHandler)
	mux.HandleFunc("/v1/maps", s.mapsHandler)
	mux.HandleFunc("/v1/maps/", s.mapHandler)
	mux.HandleFunc("/v1/invites/", s.acceptInvite)
	return mux
}

func (s *ProductionServer) identity(request *http.Request) (auth.Identity, bool) {
	if s.verify != nil {
		if identity, err := s.verify.VerifyRequest(request.Context(), request); err == nil {
			s.sharing.RememberAccountName(identity.Account, identity.DisplayName)
			return identity, true
		}
	}
	if s.session != nil {
		if identity, err := s.session.Verify(request.Context(), request); err == nil {
			s.sharing.RememberAccountName(identity.Account, identity.DisplayName)
			return identity, true
		}
	}
	return auth.Identity{}, false
}
func (s *ProductionServer) mapsHandler(w http.ResponseWriter, request *http.Request) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	if request.Method == http.MethodGet {
		limit := 100
		paginated := request.URL.Query().Has("limit")
		if paginated {
			var err error
			limit, err = strconv.Atoi(request.URL.Query().Get("limit"))
			if err != nil || limit < 1 || limit > 200 {
				http.Error(w, "invalid limit", http.StatusBadRequest)
				return
			}
		}
		after := request.URL.Query().Get("after")
		result := []storage.MapSummary{}
		for {
			page, next, err := s.sharing.ListPage(request.Context(), identity.Account, after, limit)
			if err != nil {
				http.Error(w, "map listing unavailable", http.StatusServiceUnavailable)
				return
			}
			result = append(result, page...)
			if paginated || next == "" {
				if next != "" {
					w.Header().Set("X-Next-Cursor", next)
				}
				break
			}
			if next <= after {
				http.Error(w, "invalid listing cursor", http.StatusServiceUnavailable)
				return
			}
			after = next
		}
		for index := range result {
			result[index].OwnerName, _ = s.sharing.AccountName(result[index].Owner)
		}
		writeJSON(w, http.StatusOK, result)
		return
	}
	if request.Method != http.MethodPost {
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	body, err := io.ReadAll(http.MaxBytesReader(w, request.Body, 1<<20))
	if err != nil || !json.Valid(body) {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": protocol.ErrorInvalidMessage})
		return
	}
	snapshot, name := createEnvelope(body)
	entry := s.sharing.Create(identity.Account, snapshot, name)
	if err := s.sharing.PersistMap(entry); err != nil {
		http.Error(w, "map persistence failed", http.StatusServiceUnavailable)
		return
	}
	writeJSON(w, http.StatusCreated, map[string]any{"id": entry.ID, "role": "owner"})
}

func (s *ProductionServer) mapHandler(w http.ResponseWriter, request *http.Request) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	parts := strings.Split(strings.Trim(request.URL.Path, "/"), "/")
	if len(parts) < 3 {
		http.NotFound(w, request)
		return
	}
	if len(parts) == 4 && parts[3] == "live" {
		s.liveHandler(w, request, protocol.MapID(parts[2]))
		return
	}
	entry, err := s.sharing.Get(identity.Account, protocol.MapID(parts[2]))
	if err != nil {
		http.NotFound(w, request)
		return
	}
	if len(parts) == 4 && parts[3] == "members" && request.Method == http.MethodGet {
		members, err := s.sharing.Members(identity.Account, entry.ID)
		if err != nil {
			http.NotFound(w, request)
			return
		}
		writeJSON(w, http.StatusOK, members)
		return
	}
	if request.Method == http.MethodGet {
		writeJSON(w, http.StatusOK, entry)
		return
	}
	if len(parts) == 4 && parts[3] == "invites" && request.Method == http.MethodPost {
		var body struct {
			Account string `json:"account"`
			Role    string `json:"role"`
		}
		if json.NewDecoder(request.Body).Decode(&body) != nil {
			http.Error(w, "invalid body", 400)
			return
		}
		issued, err := s.sharing.IssueInvitation(request.Context(), identity.Account, entry.ID, protocol.AccountID(body.Account), body.Role)
		if errors.Is(err, sharing.ErrUnknownAccount) {
			writeJSON(w, http.StatusNotFound, map[string]string{"error": "unknown_account"})
			return
		}
		if errors.Is(err, sharing.ErrAlreadyMember) {
			writeJSON(w, http.StatusConflict, map[string]string{"error": "already_member"})
			return
		}
		if errors.Is(err, sharing.ErrForbidden) || errors.Is(err, sharing.ErrNotFound) {
			http.Error(w, "forbidden", 403)
			return
		}
		if err != nil {
			http.Error(w, "invitation unavailable", http.StatusServiceUnavailable)
			return
		}
		s.broadcastAccount(issued.Account, "", s.invitationEvent(issued))
		writeJSON(w, http.StatusCreated, map[string]any{"token": issued.Token, "automaticDelivery": true})
		return
	}
	http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
}

func (s *ProductionServer) liveHandler(w http.ResponseWriter, request *http.Request, mapID protocol.MapID) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	role, err := s.sharing.Role(identity.Account, mapID)
	if err != nil {
		http.NotFound(w, request)
		return
	}
	if request.URL.Query().Get("protocol") == "2" {
		s.liveV2Handler(w, request, mapID, identity)
		return
	}
	if s.rooms != nil {
		if version, err := s.rooms.LiveVersion(request.Context(), mapID); err != nil || version == 2 {
			http.Error(w, "upgrade_required", http.StatusConflict)
			return
		}
	}
	conn, err := websocket.Accept(w, request, &websocket.AcceptOptions{OriginPatterns: []string{}})
	if err != nil {
		return
	}
	defer conn.Close(websocket.StatusNormalClosure, "")
	controller := http.NewResponseController(w)
	_ = controller.SetReadDeadline(time.Time{})
	_ = controller.SetWriteDeadline(time.Time{})
	peer := &livePeer{conn: conn}
	s.liveMu.Lock()
	if s.live[mapID] == nil {
		s.live[mapID] = map[*livePeer]struct{}{}
	}
	s.live[mapID][peer] = struct{}{}
	if s.presence[mapID] == nil {
		s.presence[mapID] = map[protocol.AccountID]presenceEntry{}
	}
	s.presence[mapID][identity.Account] = presenceEntry{lastSeen: time.Now(), displayName: identity.DisplayName}
	roster := s.rosterLocked(mapID)
	peers := s.peersLocked(mapID)
	s.liveMu.Unlock()
	defer func() {
		s.liveMu.Lock()
		delete(s.live[mapID], peer)
		if len(s.live[mapID]) == 0 {
			delete(s.live, mapID)
		}
		s.liveMu.Unlock()
	}()
	_ = peer.write(request.Context(), map[string]any{"type": "hello", "mapId": mapID, "role": role})
	ctx, cancel := context.WithTimeout(request.Context(), 5*time.Second)
	for _, target := range peers {
		_ = target.write(ctx, presenceMessage(roster))
	}
	cancel()
	for {
		var message struct {
			Type    string          `json:"type"`
			Changes json.RawMessage `json:"changes"`
		}
		if err := wsjson.Read(request.Context(), conn, &message); err != nil {
			return
		}
		identity, ok := s.identity(request)
		if !ok {
			_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": protocol.ErrorAccessRevoked})
			return
		}
		s.touchPresence(mapID, identity)
		switch message.Type {
		case "presence":
		case "submit":
			role, err := s.sharing.Role(identity.Account, mapID)
			if err != nil || role == "viewer" {
				_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": protocol.ErrorAccessRevoked})
				return
			}
			if s.rooms == nil {
				_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": protocol.ErrorResync})
				continue
			}
			update, err := protocol.DecodeSubmit(message.Changes)
			if err != nil {
				code := protocol.ErrorInvalidMessage
				var protocolErr *protocol.ProtocolError
				if errors.As(err, &protocolErr) {
					code = protocolErr.Code
				}
				_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": code})
				continue
			}
			if update.MapID != mapID {
				_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": protocol.ErrorAccessRevoked})
				continue
			}
			receipt, duplicate, err := s.rooms.SubmitWithStatus(request.Context(), identity.Account, update)
			if err != nil {
				_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": submitRejectionCode(err)})
				if errors.Is(err, rooms.ErrAccessDenied) {
					return
				}
				continue
			}
			state := base64.StdEncoding.EncodeToString(update.Changes)
			event := map[string]any{"type": "committed", "receipt": receipt, "state": state, "sender": string(identity.Account)}
			if duplicate {
				_ = peer.write(request.Context(), event)
			} else {
				s.broadcast(request.Context(), mapID, event)
			}
		default:
			_ = peer.write(request.Context(), map[string]string{"type": "rejected", "code": protocol.ErrorInvalidMessage})
		}
	}
}

func submitRejectionCode(err error) string {
	var pe *protocol.ProtocolError
	if errors.As(err, &pe) {
		return pe.Code
	}
	switch {
	case errors.Is(err, rooms.ErrAccessDenied):
		return protocol.ErrorAccessRevoked
	case errors.Is(err, rooms.ErrInvalidMessage), errors.Is(err, rooms.ErrInvalidSnapshot):
		return protocol.ErrorInvalidMessage
	case errors.Is(err, rooms.ErrCounterReuse):
		return protocol.ErrorCounterReuse
	}
	return protocol.ErrorResync
}

func (s *ProductionServer) broadcast(ctx context.Context, mapID protocol.MapID, value any) {
	s.liveMu.Lock()
	peers := make([]*livePeer, 0, len(s.live[mapID]))
	for peer := range s.live[mapID] {
		peers = append(peers, peer)
	}
	s.liveMu.Unlock()
	s.broadcastPeers(ctx, peers, value)
}

func (s *ProductionServer) broadcastPeers(ctx context.Context, peers []*livePeer, value any) {
	for _, peer := range peers {
		writeCtx, cancel := context.WithTimeout(ctx, 2*time.Second)
		_ = peer.write(writeCtx, value)
		cancel()
	}
}

func (s *ProductionServer) acceptInvite(w http.ResponseWriter, request *http.Request) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	if request.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	token, valid := strings.CutSuffix(strings.TrimPrefix(request.URL.Path, "/v1/invites/"), "/accept")
	if !valid || token == "" || strings.Contains(token, "/") {
		http.NotFound(w, request)
		return
	}
	entry, err := s.sharing.AcceptInvitation(request.Context(), identity.Account, token)
	if errors.Is(err, sharing.ErrNotFound) {
		http.NotFound(w, request)
		return
	}
	if err != nil {
		http.Error(w, "invitation unavailable", http.StatusServiceUnavailable)
		return
	}
	role := entry.ACL[identity.Account]
	ownerName, _ := s.sharing.AccountName(entry.Owner)
	s.broadcastAccount(identity.Account, request.Header.Get("X-Mindarchy-Device-ID"), map[string]any{
		"type": "shared_map", "mapId": entry.ID, "name": entry.Name, "owner": entry.Owner, "ownerName": ownerName, "role": role,
	})
	writeJSON(w, http.StatusOK, map[string]any{"id": entry.ID, "role": role})
}

func (s *ProductionServer) invitationEvent(invite sharing.Invitation) map[string]any {
	ownerName, _ := s.sharing.AccountName(invite.Owner)
	return map[string]any{
		"type": "map_invitation", "mapId": invite.MapID, "name": invite.Name,
		"owner": invite.Owner, "ownerName": ownerName, "role": invite.Role,
		"token": invite.Token, "invitationId": invite.ID, "expiresAt": invite.ExpiresAt,
	}
}

func (s *ProductionServer) accountEventsHandler(w http.ResponseWriter, request *http.Request) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	conn, err := websocket.Accept(w, request, &websocket.AcceptOptions{OriginPatterns: []string{}})
	if err != nil {
		return
	}
	defer conn.Close(websocket.StatusNormalClosure, "")
	conn.SetReadLimit(4096)
	ctx := request.Context()
	var subscribe struct {
		Type     string `json:"type"`
		DeviceID string `json:"deviceId"`
	}
	if err := wsjson.Read(ctx, conn, &subscribe); err != nil || subscribe.Type != "subscribe" || subscribe.DeviceID == "" {
		_ = conn.Close(websocket.StatusPolicyViolation, "invalid subscription")
		return
	}
	current, ok := s.identity(request)
	if !ok || current.Account != identity.Account {
		_ = conn.Close(websocket.StatusPolicyViolation, "authentication expired")
		return
	}
	peer := &livePeer{conn: conn, deviceID: subscribe.DeviceID}
	// Register before reading the inbox so a concurrent invite cannot fall
	// between catch-up and live delivery. Keep ready first on this socket.
	peer.mu.Lock()
	s.liveMu.Lock()
	if s.accountEvents[identity.Account] == nil {
		s.accountEvents[identity.Account] = map[*livePeer]struct{}{}
	}
	s.accountEvents[identity.Account][peer] = struct{}{}
	s.liveMu.Unlock()
	defer func() {
		s.liveMu.Lock()
		delete(s.accountEvents[identity.Account], peer)
		if len(s.accountEvents[identity.Account]) == 0 {
			delete(s.accountEvents, identity.Account)
		}
		s.liveMu.Unlock()
	}()
	err = s.sendInbox(ctx, conn, identity.Account)
	peer.mu.Unlock()
	if err != nil {
		_ = conn.Close(websocket.StatusTryAgainLater, "invitation inbox unavailable")
		return
	}
	for {
		var message struct {
			Type string `json:"type"`
		}
		if err := wsjson.Read(ctx, conn, &message); err != nil {
			return
		}
		current, ok := s.identity(request)
		if !ok || current.Account != identity.Account {
			_ = peer.write(ctx, map[string]string{"type": "rejected", "code": "authentication_expired"})
			return
		}
		if message.Type != "keepalive" {
			_ = peer.write(ctx, map[string]string{"type": "rejected", "code": "invalid_message"})
			return
		}
	}
}

func (s *ProductionServer) sendInbox(ctx context.Context, conn *websocket.Conn, account protocol.AccountID) error {
	ctx, cancel := context.WithTimeout(ctx, 10*time.Second)
	defer cancel()
	pending, err := s.sharing.PendingInvitations(ctx, account)
	if err != nil {
		return err
	}
	ids := make([]string, len(pending))
	for i, invite := range pending {
		ids[i] = invite.ID
	}
	if err := wsjson.Write(ctx, conn, map[string]any{"type": "ready", "invitationIds": ids}); err != nil {
		return err
	}
	for _, invite := range pending {
		if err := wsjson.Write(ctx, conn, s.invitationEvent(invite)); err != nil {
			return err
		}
	}
	return nil
}

func (s *ProductionServer) broadcastAccount(account protocol.AccountID, excludeDeviceID string, event any) {
	s.liveMu.Lock()
	peers := make([]*livePeer, 0, len(s.accountEvents[account]))
	for peer := range s.accountEvents[account] {
		if peer.deviceID != excludeDeviceID {
			peers = append(peers, peer)
		}
	}
	s.liveMu.Unlock()
	s.broadcastPeers(context.Background(), peers, event)
}

func (s *ProductionServer) meHandler(w http.ResponseWriter, request *http.Request) {
	identity, ok := s.identity(request)
	if !ok {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	writeJSON(w, http.StatusOK, map[string]string{"accountId": string(identity.Account), "name": identity.DisplayName, "issuer": identity.Issuer, "subject": identity.Subject})
}

func (s *ProductionServer) sessionLogin(w http.ResponseWriter, request *http.Request) {
	if request.Method != http.MethodPost {
		w.Header().Set("Allow", http.MethodPost)
		http.Error(w, "method not allowed", http.StatusMethodNotAllowed)
		return
	}
	if s.session == nil {
		http.Error(w, "session authentication unavailable", http.StatusServiceUnavailable)
		return
	}
	var credentials struct {
		Username string `json:"username"`
		Password string `json:"password"`
	}
	if json.NewDecoder(http.MaxBytesReader(w, request.Body, 8<<10)).Decode(&credentials) != nil || credentials.Username == "" || credentials.Password == "" {
		http.Error(w, "invalid credentials", http.StatusBadRequest)
		return
	}
	identity, value, err := s.session.Login(request.Context(), credentials.Username, credentials.Password)
	if errors.Is(err, auth.ErrInvalidCredentials) {
		http.Error(w, "unauthorized", http.StatusUnauthorized)
		return
	}
	if err != nil {
		// The desktop forgets saved credentials on 401, but retries outages.
		http.Error(w, "session authentication unavailable", http.StatusServiceUnavailable)
		return
	}
	w.Header().Set("Cache-Control", "no-store")
	http.SetCookie(w, &http.Cookie{Name: "AuthSession", Value: value, Path: "/", HttpOnly: true, Secure: s.secureCookies || request.TLS != nil, SameSite: http.SameSiteLaxMode})
	s.sharing.RememberAccountName(identity.Account, identity.DisplayName)
	writeJSON(w, http.StatusOK, map[string]string{"accountId": string(identity.Account), "name": identity.DisplayName})
}

func (s *ProductionServer) readyHandler(w http.ResponseWriter, request *http.Request) {
	if s.ready != nil {
		ctx, cancel := context.WithTimeout(request.Context(), 2*time.Second)
		defer cancel()
		if err := s.ready(ctx); err != nil {
			http.Error(w, "not ready", http.StatusServiceUnavailable)
			return
		}
	}
	writeJSON(w, http.StatusOK, map[string]string{"status": "ready"})
}

func createEnvelope(body []byte) ([]byte, string) {
	var encoded struct {
		Snapshot string `json:"snapshot"`
		Name     string `json:"name"`
	}
	if json.Unmarshal(body, &encoded) == nil && encoded.Snapshot != "" {
		snapshot, err := base64.StdEncoding.DecodeString(encoded.Snapshot)
		if err == nil && len(snapshot) > 0 {
			return snapshot, encoded.Name
		}
	}
	return body, ""
}
