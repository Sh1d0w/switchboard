package store

import (
	"crypto/rand"
	"crypto/sha256"
	"database/sql"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
)

// Machines run chat containers for the control plane. "local" (this machine) is built in;
// others enrol with their own token (only its hash is stored) and can be drained (no new
// chats) before they are removed.

const LocalMachine = "local"

type Machine struct {
	ID       string      `json:"id"`
	Name     string      `json:"name"`
	Labels   []string    `json:"labels"`
	Capacity int         `json:"capacity"` // chats it runs at once before others are preferred
	State    string      `json:"state"`    // active | draining
	Price    float64     `json:"price"`    // what it costs per hour, in the user's currency (0: nothing extra)
	Info     MachineInfo `json:"info"`     // what it reported when it connected
	Created  int64       `json:"created"`
	LastSeen int64       `json:"last_seen"`
}

type MachineInfo struct {
	Hostname string `json:"hostname,omitempty"`
	OS       string `json:"os,omitempty"`
	Arch     string `json:"arch,omitempty"`
	CPUs     int    `json:"cpus,omitempty"`
	MemoryMB int64  `json:"memory_mb,omitempty"`
	Version  string `json:"version,omitempty"` // the runner and protocol (core.Version)
	Build    string `json:"build,omitempty"`   // the binary's version (core.Build)
}

const machineCols = `id,name,labels,capacity,state,info,created,last_seen,price`

func scanMachine(sc interface{ Scan(...any) error }) (*Machine, error) {
	var m Machine
	var labels, info string
	if err := sc.Scan(&m.ID, &m.Name, &labels, &m.Capacity, &m.State, &info, &m.Created, &m.LastSeen, &m.Price); err != nil {
		return nil, err
	}
	_ = json.Unmarshal([]byte(labels), &m.Labels)
	_ = json.Unmarshal([]byte(info), &m.Info)
	if m.Labels == nil {
		m.Labels = []string{}
	}
	return &m, nil
}

// CreateMachine enrols a machine and returns its token (shown once).
func (s *Store) CreateMachine(name string, labels []string, capacity int) (*Machine, string, error) {
	b := make([]byte, 32)
	if _, err := rand.Read(b); err != nil {
		return nil, "", err
	}
	token := "sbm_" + hex.EncodeToString(b)
	if labels == nil {
		labels = []string{}
	}
	m := &Machine{ID: NewID("mc_"), Name: name, Labels: labels, Capacity: capacity, State: "active", Created: now()}
	lj, _ := json.Marshal(labels)
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`INSERT INTO machines(id,name,token_hash,labels,capacity,state,created) VALUES(?,?,?,?,?,?,?)`,
		m.ID, m.Name, tokenHash(token), string(lj), m.Capacity, m.State, m.Created)
	return m, token, err
}

// NewMachineToken gives a machine a new token: the old one stops working at once (its next
// request is refused). The machine takes the new one by running the install command again.
func (s *Store) NewMachineToken(id string) (string, error) {
	if id == LocalMachine {
		return "", fmt.Errorf("this machine has no token")
	}
	b := make([]byte, 32)
	if _, err := rand.Read(b); err != nil {
		return "", err
	}
	token := "sbm_" + hex.EncodeToString(b)
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`UPDATE machines SET token_hash=? WHERE id=?`, tokenHash(token), id)
	if err != nil {
		return "", err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return "", ErrNotFound
	}
	return token, nil
}

func (s *Store) MachineByToken(token string) (*Machine, error) {
	m, err := scanMachine(s.db.QueryRow(`SELECT `+machineCols+` FROM machines WHERE token_hash=?`, tokenHash(token)))
	if errors.Is(err, sql.ErrNoRows) {
		return nil, ErrNotFound
	}
	return m, err
}

func (s *Store) Machine(id string) (*Machine, error) {
	m, err := scanMachine(s.db.QueryRow(`SELECT `+machineCols+` FROM machines WHERE id=?`, id))
	if errors.Is(err, sql.ErrNoRows) {
		return nil, ErrNotFound
	}
	return m, err
}

func (s *Store) Machines() ([]Machine, error) {
	rows, err := s.db.Query(`SELECT ` + machineCols + ` FROM machines ORDER BY created`)
	if err != nil {
		return nil, err
	}
	defer rows.Close()
	out := []Machine{}
	for rows.Next() {
		m, err := scanMachine(rows)
		if err != nil {
			return nil, err
		}
		out = append(out, *m)
	}
	return out, rows.Err()
}

// UpdateMachine sets a machine's name, labels, capacity, state and price.
func (s *Store) UpdateMachine(m *Machine) error {
	lj, _ := json.Marshal(m.Labels)
	s.mu.Lock()
	defer s.mu.Unlock()
	res, err := s.db.Exec(`UPDATE machines SET name=?, labels=?, capacity=?, state=?, price=? WHERE id=?`, m.Name, string(lj), m.Capacity, m.State, m.Price, m.ID)
	if err != nil {
		return err
	}
	if n, _ := res.RowsAffected(); n == 0 {
		return ErrNotFound
	}
	return nil
}

// MachineSeen records a connection (and what the machine reported about itself).
func (s *Store) MachineSeen(id string, info MachineInfo) error {
	ij, _ := json.Marshal(info)
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`UPDATE machines SET info=?, last_seen=? WHERE id=?`, string(ij), now(), id)
	return err
}

func (s *Store) DeleteMachine(id string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	// chats placed there keep its id: their home is gone, so they move (and start fresh)
	_, err := s.db.Exec(`DELETE FROM machines WHERE id=?`, id)
	return err
}

// SetThreadMachine records where a chat runs.
func (s *Store) SetThreadMachine(threadID, machineID string) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`UPDATE threads SET machine_id=? WHERE id=?`, machineID, threadID)
	return err
}

// CreateLocalMachine adds "this machine" to the pool (it needs no token).
func (s *Store) CreateLocalMachine(capacity int) error {
	b := make([]byte, 32)
	if _, err := rand.Read(b); err != nil {
		return err
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	_, err := s.db.Exec(`INSERT OR IGNORE INTO machines(id,name,token_hash,labels,capacity,state,created) VALUES(?,?,?,?,?,?,?)`,
		LocalMachine, "This machine", "unusable:"+hex.EncodeToString(b), "[]", capacity, "active", now())
	return err
}

// tokenHash is how a machine's token is kept: only its hash.
func tokenHash(token string) string {
	h := sha256.Sum256([]byte(token))
	return hex.EncodeToString(h[:])
}
