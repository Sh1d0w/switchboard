package main

import (
	"crypto/tls"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"os"
	"sync"
	"time"
)

// ---------- TLS on the mesh listeners ----------

// Meshes that don't put their own certificates in front of the server (tailscale serve does)
// can have the mesh listeners speak TLS with -tls-cert and -tls-key. Loopback stays plain.
// The files are read again when they change (a renewed certificate needs no restart).

type certFiles struct {
	cert, key string

	mu      sync.Mutex
	current *tls.Certificate
	stamp   time.Time // the newer of the two files' modification times
	checked time.Time
}

func (c *certFiles) load() error {
	ci, err1 := os.Stat(c.cert)
	ki, err2 := os.Stat(c.key)
	if err := errors.Join(err1, err2); err != nil {
		return err
	}
	stamp := ci.ModTime()
	if ki.ModTime().After(stamp) {
		stamp = ki.ModTime()
	}
	if c.current != nil && !stamp.After(c.stamp) {
		return nil
	}
	if ki.Mode().Perm()&0o077 != 0 {
		return fmt.Errorf("the TLS key %s can be read by others: chmod 600 it", c.key)
	}
	pair, err := tls.LoadX509KeyPair(c.cert, c.key)
	if err != nil {
		return err
	}
	c.current, c.stamp = &pair, stamp
	return nil
}

// checkEvery: how often the files are looked at for a renewal (tests shorten it).
var checkEvery = time.Minute

func (c *certFiles) get(*tls.ClientHelloInfo) (*tls.Certificate, error) {
	c.mu.Lock()
	defer c.mu.Unlock()
	if time.Since(c.checked) >= checkEvery {
		c.checked = time.Now()
		if err := c.load(); err != nil && c.current == nil {
			return nil, err
		} // (a renewal that fails to load keeps the certificate in use)
	}
	return c.current, nil
}

// meshTLS wraps mesh listeners in TLS (nil when -tls-cert isn't given).
func meshTLS(cert, key string) (func(net.Listener) net.Listener, error) {
	if cert == "" && key == "" {
		return nil, nil
	}
	if cert == "" || key == "" {
		return nil, errors.New("-tls-cert and -tls-key go together")
	}
	c := &certFiles{cert: cert, key: key}
	if err := c.load(); err != nil {
		return nil, fmt.Errorf("TLS certificate: %w", err)
	}
	c.checked = time.Now()
	cfg := &tls.Config{MinVersion: tls.VersionTLS12, GetCertificate: c.get, NextProtos: []string{"h2", "http/1.1"}}
	return func(l net.Listener) net.Listener { return tls.NewListener(l, cfg) }, nil
}

func loopbackName(host string) bool {
	if host == "localhost" {
		return true
	}
	a, err := netip.ParseAddr(host)
	return err == nil && a.IsLoopback()
}
