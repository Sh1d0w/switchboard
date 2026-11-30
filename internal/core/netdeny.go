package core

import (
	"net/netip"
	"sync/atomic"
)

var deniedNets atomic.Pointer[func() []netip.Prefix]

// DenyNets adds networks agents may never reach, through their proxy, repositories or
// connected tools: the server's mesh listeners' networks (every device on the mesh can manage
// the server, so an agent there could too). Set once at startup.
func DenyNets(f func() []netip.Prefix) { deniedNets.Store(&f) }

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
