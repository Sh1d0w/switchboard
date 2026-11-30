package core

import (
	"context"
	"net/netip"
	"testing"
)

// The mesh listeners' networks are refused like the private ones, even a mesh that uses
// public-looking addresses.
func TestDenyNets(t *testing.T) {
	a := netip.MustParseAddr("44.31.7.9")
	if !publicAddr(a) {
		t.Skip("44.31.7.9 is a local network here")
	}
	DenyNets(func() []netip.Prefix { return []netip.Prefix{netip.MustParsePrefix("44.31.7.0/24")} })
	defer DenyNets(func() []netip.Prefix { return nil })
	if publicAddr(a) {
		t.Error("a mesh network's address passed")
	}
	if !publicAddr(netip.MustParseAddr("44.31.8.9")) {
		t.Error("an address outside it was refused")
	}
}

// A private git host may be on the mesh, but never this server's own listener address.
func TestNotTheServer(t *testing.T) {
	DenyOwn(func() []netip.Addr {
		return []netip.Addr{netip.MustParseAddr("10.8.0.1"), netip.MustParseAddr("fd00:8::1")}
	})
	defer DenyOwn(func() []netip.Addr { return nil })
	ctx := context.Background()
	for host, bad := range map[string]bool{"10.8.0.1": true, "[fd00:8::1]": true, "10.8.0.2": false, "localhost.": false} {
		if got := notTheServer(ctx, host, true) != ""; got != bad {
			t.Errorf("%s: refused %v", host, got)
		}
	}
}
