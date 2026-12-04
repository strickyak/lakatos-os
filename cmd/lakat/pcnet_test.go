package main

import (
	"bytes"
	"encoding/base64"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"testing"
)

type memPort struct {
	mu  sync.Mutex
	buf bytes.Buffer
}

func (m *memPort) Read(p []byte) (int, error) { return 0, nil }
func (m *memPort) Write(p []byte) (int, error) {
	m.mu.Lock()
	defer m.mu.Unlock()
	return m.buf.Write(p)
}
func (m *memPort) Close() error { return nil }
func (m *memPort) take() string {
	m.mu.Lock()
	defer m.mu.Unlock()
	s := m.buf.String()
	m.buf.Reset()
	return s
}

func TestPcNetBridgeOps(t *testing.T) {
	root := t.TempDir()
	bridge := NewTetherBridge()
	port := &memPort{}
	bridge.SetPort(port)

	// 1. Disabled (-pc not set) -> ENODEV
	bridge.handlePcNetLine("@@PCNET 1 STAT /")
	if got := strings.TrimSpace(port.take()); got != "@PCNET 1 ERR ENODEV" {
		t.Fatalf("expected ENODEV when disabled, got %q", got)
	}

	bridge.SetPcNetDir(root)

	// 2. MKDIR + WRITE + STAT + READ + LS + DU + RM + RMDIR
	bridge.handlePcNetLine("@@PCNET 2 MKDIR /apps/sub 1")
	if got := strings.TrimSpace(port.take()); got != "@PCNET 2 OK" {
		t.Fatalf("MKDIR failed: %q", got)
	}

	payload := "hello /net to PC!"
	b64 := base64.StdEncoding.EncodeToString([]byte(payload))
	bridge.handlePcNetLine("@@PCNET 3 WRITE /apps/sub/hi.txt W 0 " + b64)
	if got := strings.TrimSpace(port.take()); got != "@PCNET 3 OK" {
		t.Fatalf("WRITE failed: %q", got)
	}

	bridge.handlePcNetLine("@@PCNET 4 STAT /apps/sub/hi.txt")
	gotStat := strings.TrimSpace(port.take())
	if !strings.HasPrefix(gotStat, "@PCNET 4 OK 0 17 ") {
		t.Fatalf("STAT unexpected: %q", gotStat)
	}

	bridge.handlePcNetLine("@@PCNET 5 READ /apps/sub/hi.txt 6 11")
	gotRead := strings.TrimSpace(port.take())
	wantB64 := base64.StdEncoding.EncodeToString([]byte("/net to PC!"))
	if gotRead != "@PCNET 5 OK 11 "+wantB64 {
		t.Fatalf("READ unexpected: %q (want %q)", gotRead, "@PCNET 5 OK 11 "+wantB64)
	}

	bridge.handlePcNetLine("@@PCNET 6 LS /apps/sub")
	gotLs := port.take()
	if !strings.Contains(gotLs, "@PCNET_ENT 6 0 17 ") || !strings.Contains(gotLs, " hi.txt\n") || !strings.Contains(gotLs, "@PCNET 6 OK 1\n") {
		t.Fatalf("LS unexpected: %q", gotLs)
	}

	bridge.handlePcNetLine("@@PCNET 7 DU /apps")
	if got := strings.TrimSpace(port.take()); got != "@PCNET 7 OK 17" {
		t.Fatalf("DU unexpected: %q", got)
	}

	// Path traversal must be rejected
	bridge.handlePcNetLine("@@PCNET 8 READ /../../etc/passwd 0 16")
	if got := strings.TrimSpace(port.take()); !strings.HasPrefix(got, "@PCNET 8 ERR ") {
		t.Fatalf("expected ERR on path traversal, got %q", got)
	}

	// RM + RMDIR
	bridge.handlePcNetLine("@@PCNET 9 RM /apps/sub/hi.txt")
	if got := strings.TrimSpace(port.take()); got != "@PCNET 9 OK" {
		t.Fatalf("RM failed: %q", got)
	}
	if _, err := os.Stat(filepath.Join(root, "apps", "sub", "hi.txt")); !os.IsNotExist(err) {
		t.Fatalf("file still exists after RM")
	}

	bridge.handlePcNetLine("@@PCNET 10 RMDIR /apps/sub")
	if got := strings.TrimSpace(port.take()); got != "@PCNET 10 OK" {
		t.Fatalf("RMDIR failed: %q", got)
	}
}
