package core

import (
	"context"
	"crypto/sha256"
	"encoding/hex"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strings"
	"sync"
	"time"
)

// ImageBuilder builds chat images on one machine: the base image from images/base, and a
// project's image (base + its bootstrap script) tagged by a hash of what went into it, so
// an unchanged project reuses its image. The control plane and every machine have one.
type ImageBuilder struct {
	ImagesDir string // the base image's build context (images/)
	WorkDir   string // scratch space for project builds
	SecretDir string // where build secrets are written for a build (tmpfs)
	// Owner is the host label project images are built with (switchboard.host), and the
	// only owner whose old project images are pruned: another server on this Docker has
	// the same project ids. nil: no label.
	Owner func() string
	locks sync.Map
}

func (b *ImageBuilder) owner() string {
	if b.Owner == nil {
		return ""
	}
	return b.Owner()
}

func (b *ImageBuilder) lock(key string) *sync.Mutex {
	m, _ := b.locks.LoadOrStore(key, &sync.Mutex{})
	return m.(*sync.Mutex)
}

// Base builds the base image if needed. Its tag is a hash of the Dockerfile, so editing it
// makes a new base (and new project images).
// BaseTag is the base image's tag ("" when images/ can't be read); it may not be built yet.
func (b *ImageBuilder) BaseTag() string {
	df, err := os.ReadFile(filepath.Join(b.ImagesDir, "base", "Dockerfile"))
	if err != nil {
		return ""
	}
	sum := sha256.Sum256(df)
	return "switchboard/base:" + hex.EncodeToString(sum[:])[:12]
}

func (b *ImageBuilder) Base(ctx context.Context, logf func(string)) (tag, id string, err error) {
	if tag = b.BaseTag(); tag == "" {
		return "", "", fmt.Errorf("images/base/Dockerfile is missing")
	}
	if id := imageID(ctx, tag); id != "" {
		return tag, id, nil
	}
	l := b.lock("base")
	l.Lock()
	defer l.Unlock()
	if id := imageID(ctx, tag); id != "" {
		return tag, id, nil
	}
	logf("building base image " + tag + " (first run, or images/base changed)…")
	cmd := exec.CommandContext(ctx, "docker", "build", "--label", "switchboard=1", "-t", tag, filepath.Join(b.ImagesDir, "base"))
	cmd.Env = append(os.Environ(), "DOCKER_BUILDKIT=1")
	out, err := cmd.CombinedOutput()
	logf(tail(string(out), 4000))
	if err != nil {
		return "", "", fmt.Errorf("base image build failed: %v", err)
	}
	go pruneImages("switchboard/base", tag, "") // (the same for every server of this version)
	return tag, imageID(ctx, tag), nil
}

// ImageRequest is a project image to have: its bootstrap script and build-time secrets.
type ImageRequest struct {
	ProjectID    string            `json:"project_id"`
	Bootstrap    string            `json:"bootstrap"`
	BuildSecrets map[string]string `json:"build_secrets,omitempty"`
	Force        bool              `json:"force,omitempty"`
}

type ImageResult struct {
	Tag  string
	Hash string
	Took time.Duration // building (0 when reused)
}

// projectImageHash is the cache key: base image id + bootstrap text + build secret names.
func projectImageHash(baseID, bootstrap string, buildSecrets []string) string {
	sort.Strings(buildSecrets)
	h := sha256.Sum256([]byte(baseID + "\x00" + bootstrap + "\x00" + strings.Join(buildSecrets, ",")))
	return hex.EncodeToString(h[:])[:12]
}

// Project returns the project's image, building it if needed. logf gets the build output
// (nothing when the image is reused).
func (b *ImageBuilder) Project(ctx context.Context, req ImageRequest, logf func(string)) (ImageResult, error) {
	baseTag, baseID, err := b.Base(ctx, logf)
	if err != nil {
		return ImageResult{}, err
	}
	if strings.TrimSpace(req.Bootstrap) == "" {
		return ImageResult{Tag: baseTag}, nil
	}
	var names []string
	for n := range req.BuildSecrets {
		names = append(names, n)
	}
	hash := projectImageHash(baseID, req.Bootstrap, names)
	tag := fmt.Sprintf("switchboard/p-%s:%s", req.ProjectID, hash)
	if !req.Force && imageID(ctx, tag) != "" {
		return ImageResult{Tag: tag, Hash: hash}, nil
	}
	l := b.lock("p:" + req.ProjectID)
	l.Lock()
	defer l.Unlock()
	if !req.Force && imageID(ctx, tag) != "" { // built while we waited
		return ImageResult{Tag: tag, Hash: hash}, nil
	}
	logf("building image " + tag)
	dir := filepath.Join(b.WorkDir, req.ProjectID)
	_ = os.RemoveAll(dir)
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return ImageResult{}, err
	}
	script := "#!/usr/bin/env bash\nset -euo pipefail\n" + req.Bootstrap + "\n"
	if err := os.WriteFile(filepath.Join(dir, "bootstrap.sh"), []byte(script), 0o600); err != nil {
		return ImageResult{}, err
	}
	var mounts []string
	args := []string{"build", "--progress=plain", "--label", "switchboard=1", "--label", "switchboard.project=" + req.ProjectID, "-t", tag}
	if b.owner() != "" {
		args = append(args, "--label", "switchboard.host="+b.owner())
	}
	secDir := filepath.Join(b.SecretDir, req.ProjectID)
	_ = os.RemoveAll(secDir)
	if err := os.MkdirAll(secDir, 0o700); err != nil {
		return ImageResult{}, err
	}
	defer os.RemoveAll(secDir)
	sort.Strings(names)
	for _, n := range names {
		f := filepath.Join(secDir, n)
		if err := os.WriteFile(f, []byte(req.BuildSecrets[n]), 0o600); err != nil {
			return ImageResult{}, err
		}
		args = append(args, "--secret", "id="+n+",src="+f)
		mounts = append(mounts, "--mount=type=secret,id="+n)
	}
	dockerfile := fmt.Sprintf("# generated by Switchboard from the project's Bootstrap field\nFROM %s\nUSER root\nCOPY bootstrap.sh /sb/bootstrap.sh\nRUN %s bash /sb/bootstrap.sh\n", baseTag, strings.Join(mounts, " "))
	if err := os.WriteFile(filepath.Join(dir, "Dockerfile"), []byte(dockerfile), 0o600); err != nil {
		return ImageResult{}, err
	}
	args = append(args, dir)
	cmd := exec.CommandContext(ctx, "docker", args...)
	cmd.Env = append(os.Environ(), "DOCKER_BUILDKIT=1")
	lw := &lineWriter{fn: logf}
	cmd.Stdout, cmd.Stderr = lw, lw
	start := time.Now()
	err = cmd.Run()
	lw.Flush()
	if err != nil {
		return ImageResult{}, fmt.Errorf("bootstrap build failed (see build log): %v", err)
	}
	if b.owner() != "" { // (a builder without an owner can't tell its images from another server's)
		go pruneImages("switchboard/p-"+req.ProjectID, tag, b.owner())
	}
	return ImageResult{Tag: tag, Hash: hash, Took: time.Since(start)}, nil
}
