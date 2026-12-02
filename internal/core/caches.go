package core

// Package caches shared by a project's chats. Every agent started with empty caches and
// downloaded its project's dependencies again: "go: downloading" in 36 calls across 31 chats
// of the live server, 11 of them past the shell tool's timeout; an Android agent hunted for
// its Gradle jars again after a restart. A project now has one cache directory, mounted in
// each of its chats at /sb/cache, and the package managers are pointed into it by their own
// environment variables: only those whose caches are safe for several processes at once (Go's
// module and build caches lock their files; npm's cache checks every entry's integrity on
// read; pip and uv write atomically, uv locks; Composer and Bundler keep downloaded archives).
// The project's own environment variables override these (they come later in the env file).
// pnpm's store isn't pointed there: its variable (npm_config_store_dir) makes npm warn on
// every run.
//
// Gradle can't share a live cache between containers: its cross-process lock hand-over pings
// the lock's owner over localhost, which another container's network can't reach, so a
// second build waits out the lock. It reads a read-only cache instead (GRADLE_RO_DEP_CACHE):
// each chat keeps its own Gradle home, and after a turn the server copies what that turn
// downloaded into the project's read-only cache (promoteGradle), which every chat mounts
// read-only at /sb/gradle-ro. Yarn classic, Maven and Cargo aren't shared: their caches aren't
// known to be safe across containers at once (Cargo's home also holds its config and
// binaries).
//
// What one chat puts there, the project's other chats use: within a project, agents already
// share the repositories and memory (access-decisions.md, "Package caches shared by a
// project's chats"). Each project has its own; a project's deletion removes it, and
// ClearProjectCache empties it.

import (
	"context"
	"fmt"
	"log"
	"os"
	"path/filepath"
	"sync"
	"time"
)

const (
	cacheMount    = "/sb/cache"
	gradleROMount = "/sb/gradle-ro"
)

// cacheEnv points the package managers at the project's cache.
func cacheEnv() []string {
	return []string{
		"GOMODCACHE=" + cacheMount + "/go/mod",
		"GOCACHE=" + cacheMount + "/go/build",
		"npm_config_cache=" + cacheMount + "/npm",
		"PIP_CACHE_DIR=" + cacheMount + "/pip",
		"UV_CACHE_DIR=" + cacheMount + "/uv",
		"COMPOSER_CACHE_DIR=" + cacheMount + "/composer",
		"BUNDLE_USER_CACHE=" + cacheMount + "/bundler",
		"GRADLE_RO_DEP_CACHE=" + gradleROMount,
	}
}

// cacheDirs makes a project's cache directories (as this user: Docker would make missing
// ones as root).
func cacheDirs(paths ChatPaths) error {
	if paths.Cache == "" {
		return nil
	}
	for _, d := range []string{paths.Cache, filepath.Join(paths.GradleRO, "modules-2")} {
		if err := os.MkdirAll(d, 0o700); err != nil {
			return fmt.Errorf("the project's cache: %v", err)
		}
	}
	return nil
}

// cacheArgs mounts them: the cache read-write, Gradle's read-only.
func cacheArgs(paths ChatPaths) []string {
	if paths.Cache == "" {
		return nil
	}
	return []string{"-v", paths.Cache + ":" + cacheMount, "-v", paths.GradleRO + ":" + gradleROMount + ":ro"}
}

// promoteScript copies what a chat's Gradle downloaded into the read-only cache: files only
// (never a link), not Gradle's locks and bookkeeping, nothing already there. It runs in a
// container that sees the chat's home read-only: a link the agent left resolves inside that
// container, never on the host.
const promoteScript = `src=/h/.gradle/caches/modules-2
[ -d "$src" ] || exit 0
cd "$src" || exit 0
find . -type f ! -name '*.lock' ! -name 'gc.properties' -print0 | xargs -0 -r cp --parents -n -t /dst`

var (
	promoteMu  sync.Map // project id → *sync.Mutex (one copy at a time per project)
	promotedAt sync.Map // chat directory → when its downloads were last copied
)

const promoteEvery = 2 * time.Minute

// promoteGradle copies a chat's Gradle downloads into its project's read-only cache, after a
// turn (at most every promoteEvery per chat; files already there are skipped).
func promoteGradle(paths ChatPaths, projectID, image string, uid, gid int) {
	if paths.GradleRO == "" || image == "" {
		return
	}
	src := filepath.Join(paths.Home, ".gradle", "caches", "modules-2")
	fi, err := os.Lstat(src) // (only to skip chats without Gradle: the copy itself never reads it from here)
	if err != nil || !fi.IsDir() {
		return
	}
	chat := filepath.Dir(paths.Home) // (a directory's time doesn't tell a download deep inside it: by time instead)
	if at, ok := promotedAt.Load(chat); ok && time.Since(at.(time.Time)) < promoteEvery {
		return
	}
	promotedAt.Store(chat, time.Now())
	mu, _ := promoteMu.LoadOrStore(projectID, &sync.Mutex{})
	mu.(*sync.Mutex).Lock()
	defer mu.(*sync.Mutex).Unlock()
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Minute)
	defer cancel()
	if _, err := docker(ctx, "run", "--rm", "--pull=never", "--network", "none", "--user", fmt.Sprintf("%d:%d", uid, gid),
		"--cap-drop", "ALL", "--security-opt", "no-new-privileges", "--label", "switchboard=1",
		"-v", paths.Home+":/h:ro", "-v", filepath.Join(paths.GradleRO, "modules-2")+":/dst",
		image, "sh", "-c", promoteScript); err != nil {
		log.Printf("gradle cache for %s: %v", projectID, err)
	}
}

// PromoteGradle is promoteGradle for a machine, where its chats' homes are.
func PromoteGradle(paths ChatPaths, projectID, image string, uid, gid int) {
	promoteGradle(paths, projectID, image, uid, gid)
}

// ClearProjectCache empties a project's package caches (here; a machine's go with the project).
func (e *Engine) ClearProjectCache(projectID string) error {
	if _, err := e.st.Project(projectID); err != nil {
		return err
	}
	var first error
	for _, d := range []string{filepath.Join(e.projectDir(projectID), "cache"), filepath.Join(e.projectDir(projectID), "gradle-ro")} {
		if err := RemoveTree(d, e.images.BaseTag()); err != nil && first == nil {
			first = err
		}
	}
	return first
}
