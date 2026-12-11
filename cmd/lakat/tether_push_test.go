package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestCollectPushItemsAndFuseMountDirTree(t *testing.T) {
	srcRoot := t.TempDir()
	if err := os.MkdirAll(filepath.Join(srcRoot, "langs", "apl"), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.MkdirAll(filepath.Join(srcRoot, ".hidden"), 0o755); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(srcRoot, "README.md"), []byte("# Root\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(srcRoot, "langs", "apl", "functions.md"), []byte("# Fns\n"), 0o644); err != nil {
		t.Fatal(err)
	}
	// Hidden and backup files should be ignored
	if err := os.WriteFile(filepath.Join(srcRoot, ".README.md.un~"), []byte("swap"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(srcRoot, "README.md~"), []byte("bak"), 0o644); err != nil {
		t.Fatal(err)
	}
	if err := os.WriteFile(filepath.Join(srcRoot, ".hidden", "secret.md"), []byte("skip"), 0o644); err != nil {
		t.Fatal(err)
	}

	items, hasDir, err := collectPushItems([]string{srcRoot + "/"})
	if err != nil {
		t.Fatalf("collectPushItems failed: %v", err)
	}
	if !hasDir {
		t.Fatalf("expected hasDir=true")
	}
	if len(items) != 2 {
		t.Fatalf("expected 2 items, got %d: %+v", len(items), items)
	}
	if items[0].srcBase != "README.md" {
		t.Fatalf("expected first srcBase README.md, got %q", items[0].srcBase)
	}
	if items[1].srcBase != "langs/apl/functions.md" {
		t.Fatalf("expected second srcBase langs/apl/functions.md, got %q", items[1].srcBase)
	}

	mountDir := t.TempDir()
	for _, it := range items {
		gotPath, err := pushViaFuseMount(mountDir, it.srcBase, it.data, "/sd/doc/")
		if err != nil {
			t.Fatalf("pushViaFuseMount(%q) failed: %v", it.srcBase, err)
		}
		wantPath := "/sd/doc/" + it.srcBase
		if gotPath != wantPath {
			t.Fatalf("got target %q, want %q", gotPath, wantPath)
		}
	}
	if b, err := os.ReadFile(filepath.Join(mountDir, "sd", "doc", "langs", "apl", "functions.md")); err != nil || string(b) != "# Fns\n" {
		t.Fatalf("unexpected written file content: err=%v data=%q", err, string(b))
	}
}
