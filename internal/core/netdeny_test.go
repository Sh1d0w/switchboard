package core

import (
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
