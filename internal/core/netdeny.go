package core

import (
	"context"
	"fmt"
	"net"
	"net/netip"
	"strings"
	"sync/atomic"
)

var (
	deniedNets atomic.Pointer[func() []netip.Prefix]
	ownAddrs   atomic.Pointer[func() []netip.Addr]
)

// DenyNets adds networks agents may never reach through their proxy, a public repository
// address or connected tools: the server's mesh listeners' networks (the server answers there,
// and every device on the mesh can manage it). A repository on a host listed in "Private git
// hosts" is the user's own choice and may be on the mesh: only the server's own listener
// addresses are refused for it (DenyOwn). Set once at startup.
func DenyNets(f func() []netip.Prefix) { deniedNets.Store(&f) }

// DenyOwn: the server's own mesh listener addresses, refused even for a private git host.
func DenyOwn(f func() []netip.Addr) { ownAddrs.Store(&f) }

func ownAddr(a netip.Addr) bool {
	a = a.Unmap()
	if f := ownAddrs.Load(); f != nil {
		for _, o := range (*f)() {
			if o == a {
				return true
			}
		}
	}
	return false
}

// notTheServer: a private git host must not be this server's own mesh address (literal, or
// what the name resolves to; not resolved for the static check).
func notTheServer(ctx context.Context, host string, resolve bool) string {
	h := strings.Trim(host, "[]")
	if a, err := netip.ParseAddr(h); err == nil {
		if ownAddr(a) {
			return host + " is this server's own address"
		}
		return ""
	}
	if !resolve || ownAddrs.Load() == nil {
		return ""
	}
	addrs, _ := net.DefaultResolver.LookupNetIP(ctx, "ip", h)
	for _, a := range addrs {
		if ownAddr(a) {
			return fmt.Sprintf("%s resolves to %s, this server's own address", host, a)
		}
	}
	return ""
}

func extraDenied(a netip.Addr) bool {
	if f := deniedNets.Load(); f != nil {
		for _, p := range (*f)() {
			if p.Contains(a) {
				return true
			}
		}
	}
	return false
}
