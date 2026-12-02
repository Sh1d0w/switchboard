package core

import (
	"os"
	"path/filepath"
	"slices"
	"strings"
	"testing"

	"switchboard/internal/store"
)

// A chat mounts its project's cache read-write and Gradle's read-only cache read-only, and the
// package managers point into them, before the project's own variables (which win); a lean
// chat (a coordinator) has neither.
func TestProjectCachesMountedAndPointedAt(t *testing.T) {
	e := newTestEngine(t)
	c := chatOn(t, e, KindCompatible, "http://127.0.0.1:1/v1", "")
	th := &store.Thread{ProjectID: c.ProjectID, Kind: "chat", ModelID: c.ModelID}
	if err := e.st.CreateThread(th); err != nil {
		t.Fatal(err)
	}
	p, err := e.st.Project(th.ProjectID)
	if err != nil {
		t.Fatal(err)
	}
	p.Env = map[string]string{"GOMODCACHE": "/custom/mod"}
	spec, err := e.chatSpec(th, p)
	if err != nil {
		t.Fatal(err)
	}
	at := func(prefix string) []int {
		var is []int
		for i, l := range spec.Env {
			if strings.HasPrefix(l, prefix) {
				is = append(is, i)
			}
		}
		return is
	}
	if mods := at("GOMODCACHE="); len(mods) != 2 || spec.Env[mods[0]] != "GOMODCACHE=/sb/cache/go/mod" || spec.Env[mods[1]] != "GOMODCACHE=/custom/mod" {
		t.Fatalf("the project's own variable doesn't come last: %v", spec.Env)
	}
	for _, v := range []string{"GOCACHE=/sb/cache/go/build", "npm_config_cache=/sb/cache/npm", "npm_config_store_dir=/sb/cache/pnpm-store",
		"PIP_CACHE_DIR=/sb/cache/pip", "UV_CACHE_DIR=/sb/cache/uv", "COMPOSER_CACHE_DIR=/sb/cache/composer",
		"BUNDLE_USER_CACHE=/sb/cache/bundler", "GRADLE_RO_DEP_CACHE=/sb/gradle-ro"} {
		if !slices.Contains(spec.Env, v) {
			t.Errorf("missing %s", v)
		}
	}
	dir := t.TempDir()
	paths := ChatPaths{Work: dir + "/w", Home: dir + "/h", Cfg: dir + "/c", Sock: dir + "/s", Runner: dir + "/r", Memory: dir + "/m", Repos: dir + "/R",
		Upstream: dir + "/U", Secrets: dir + "/S", EnvFile: dir + "/e", Identity: dir + "/i", Cache: dir + "/p/cache", GradleRO: dir + "/p/gradle-ro"}
	args := strings.Join(containerArgs(spec, paths, "host", "img", 1, 1), " ")
	if !strings.Contains(args, "-v "+dir+"/p/cache:/sb/cache ") || !strings.Contains(args, "-v "+dir+"/p/gradle-ro:/sb/gradle-ro:ro ") {
		t.Fatalf("mounts: %s", args)
	}
	if err := writeChatFiles(spec, paths); err != nil {
		t.Fatal(err)
	}
	for _, d := range []string{paths.Cache, filepath.Join(paths.GradleRO, "modules-2")} {
		if fi, err := os.Stat(d); err != nil || !fi.IsDir() {
			t.Fatalf("%s not made: %v", d, err)
		}
	}
	for _, r := range spec.Repos { // (the mirrors the start would have made)
		_ = os.MkdirAll(filepath.Join(paths.Repos, r+".git"), 0o700)
	}
	if want, err := ChatMountWants(spec, paths); err != nil || !slices.ContainsFunc(want, func(w MountWant) bool { return w.Path == "/sb/cache" }) ||
		!slices.ContainsFunc(want, func(w MountWant) bool { return w.Path == "/sb/gradle-ro" }) {
		t.Fatalf("mount check: %v %v", want, err)
	}
	// a coordinator: none of it
	lead := &store.Thread{ProjectID: p.ID, Kind: "orchestrator", ModelID: th.ModelID}
	_ = e.st.CreateThread(lead)
	lspec, err := e.chatSpec(lead, p)
	if err != nil {
		t.Fatal(err)
	}
	if slices.Contains(lspec.Env, "GOCACHE=/sb/cache/go/build") || strings.Contains(strings.Join(containerArgs(lspec, paths, "host", "img", 1, 1), " "), "/sb/cache") {
		t.Fatal("a lean chat got the caches")
	}
}

// What a chat's Gradle downloaded goes into the project's read-only cache: files only, not
// Gradle's locks, nothing already there replaced, and never what a link the agent left points
// at (the copy runs in a container that sees the home read-only).
func TestPromoteGradleCopiesFilesNotLinks(t *testing.T) {
	e := newTestEngine(t)
	image := baseImage(t, e)
	dir := t.TempDir()
	home := filepath.Join(dir, "threads", "t1", "home")
	m2 := filepath.Join(home, ".gradle", "caches", "modules-2")
	jar := filepath.Join(m2, "files-2.1", "com.example", "lib", "1.0", "abc", "lib-1.0.jar")
	_ = os.MkdirAll(filepath.Dir(jar), 0o755)
	_ = os.WriteFile(jar, []byte("JAR"), 0o644)
	_ = os.WriteFile(filepath.Join(m2, "modules-2.lock"), []byte("lock"), 0o644)
	_ = os.WriteFile(filepath.Join(m2, "gc.properties"), nil, 0o644)
	secret := filepath.Join(dir, "host-secret")
	_ = os.WriteFile(secret, []byte("HOST-SECRET"), 0o600)
	_ = os.Symlink(secret, filepath.Join(m2, "files-2.1", "evil.jar"))
	_ = os.MkdirAll(filepath.Join(m2, "metadata-2.106"), 0o755)
	_ = os.Symlink(filepath.Dir(secret), filepath.Join(m2, "metadata-2.106", "dirlink"))
	ro := filepath.Join(dir, "projects", "p1", "gradle-ro")
	_ = os.MkdirAll(filepath.Join(ro, "modules-2", "files-2.1", "com.example", "lib", "0.9"), 0o755)
	kept := filepath.Join(ro, "modules-2", "files-2.1", "com.example", "lib", "1.0", "abc", "lib-1.0.jar")
	_ = os.MkdirAll(filepath.Dir(kept), 0o755)
	_ = os.WriteFile(kept, []byte("FIRST"), 0o644)
	_ = os.WriteFile(filepath.Join(m2, "files-2.1", "com.example", "lib", "new.pom"), []byte("POM"), 0o644)

	promoteGradle(ChatPaths{Home: home, GradleRO: ro}, "p1", image, os.Getuid(), os.Getgid())
	if b, _ := os.ReadFile(filepath.Join(ro, "modules-2", "files-2.1", "com.example", "lib", "new.pom")); string(b) != "POM" {
		t.Fatalf("new file not copied: %q", b)
	}
	if b, _ := os.ReadFile(kept); string(b) != "FIRST" {
		t.Fatalf("a file already there was replaced: %q", b)
	}
	for _, p := range []string{"modules-2/modules-2.lock", "modules-2/gc.properties", "modules-2/files-2.1/evil.jar", "modules-2/metadata-2.106/dirlink"} {
		if _, err := os.Lstat(filepath.Join(ro, p)); err == nil {
			t.Errorf("%s copied", p)
		}
	}
	_ = filepath.Walk(ro, func(p string, info os.FileInfo, err error) error {
		if b, _ := os.ReadFile(p); strings.Contains(string(b), "HOST-SECRET") {
			t.Errorf("the host's file reached the cache: %s", p)
		}
		return nil
	})
	// no Gradle in the chat: nothing to do, nothing made
	promoteGradle(ChatPaths{Home: filepath.Join(dir, "threads", "t2", "home"), GradleRO: ro}, "p1", image, os.Getuid(), os.Getgid())
}
