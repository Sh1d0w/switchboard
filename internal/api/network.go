package api

import (
	"net"
	"net/http"
	"net/netip"
	"net/url"
	"strings"

	"switchboard/internal/listen"
)

// Network is how the server is reached, from its flags: the loopback address, its public URLs
// (the first is the primary one: machines' install command, GitHub, whoami) and, while they're
// up, the mesh listeners' addresses.
type Network struct {
	Kind       string   // -network, or "" to infer it
	Loopback   string   // -addr, e.g. 127.0.0.1:7777
	PublicURLs []string // -public-url, in order; none: http://<Loopback>
	// Strict: a network flag of the new kind was given (-listen-iface, -allow-cidr, -network,
	// a second -public-url). Then only the hosts listed are answered; without it, as before,
	// also any IP address and any *.ts.net name.
	Strict bool
	Mesh   MeshListeners // nil without -listen-iface
}

// MeshListeners: the mesh interface listeners (listen.Mesh) as they are now.
type MeshListeners interface {
	Addrs() []netip.AddrPort
	Status() []listen.Status
}

// Primary is the base URL other devices and machines use.
func (n *Network) Primary() string {
	if len(n.PublicURLs) > 0 {
		return n.PublicURLs[0]
	}
	return "http://" + n.Loopback
}

func (n *Network) urls() []string {
	if len(n.PublicURLs) > 0 {
		return n.PublicURLs
	}
	return []string{n.Primary()}
}

func (n *Network) meshAddrs() []netip.AddrPort {
	if n.Mesh == nil {
		return nil
	}
	return n.Mesh.Addrs()
}

// hostAllowed: the Host header names this server. (An IP address can't be rebound to it;
// names are what DNS rebinding uses.)
func (n *Network) hostAllowed(hostport string) bool {
	host := strings.ToLower(hostport)
	if h, _, err := net.SplitHostPort(host); err == nil {
		host = h
	}
	host = strings.Trim(host, "[]")
	if host == "" {
		return false
	}
	if host == "localhost" {
		return true
	}
	for _, u := range n.urls() {
		if p, err := url.Parse(u); err == nil && strings.ToLower(p.Hostname()) == host {
			return true
		}
	}
	if !n.Strict { // as before the network modes
		return net.ParseIP(host) != nil || strings.HasSuffix(host, ".ts.net")
	}
	a, err := netip.ParseAddr(host)
	if err != nil {
		return false
	}
	if a = a.Unmap(); a.IsLoopback() {
		return true
	}
	for _, ap := range n.meshAddrs() {
		if ap.Addr() == a {
			return true
		}
	}
	return false
}

// ownOrigin: a page of this server's (by one of its URLs, or a mesh listener's address).
func (n *Network) ownOrigin(o string) bool {
	o = strings.TrimRight(o, "/")
	for _, u := range n.urls() {
		if strings.EqualFold(o, u) {
			return true
		}
	}
	if n.Strict {
		for _, ap := range n.meshAddrs() {
			if strings.EqualFold(o, "http://"+ap.String()) {
				return true
			}
		}
	}
	return false
}

// HostGuard answers only requests addressed to this server: by a loopback name, a public URL's
// host, or a listener's address (and, with today's flags, any IP or Tailscale name: tailscale
// serve). A web page that points its own domain at the server (DNS rebinding) gets nothing,
// not even the routes that need no token. X-Forwarded-* headers never count.
func (n *Network) HostGuard(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if !n.hostAllowed(r.Host) {
			http.Error(w, "unknown host", http.StatusMisdirectedRequest)
			return
		}
		next.ServeHTTP(w, r)
	})
}

// HostGuard with today's flags: one base URL.
func HostGuard(next http.Handler, publicURL string) http.Handler {
	return (&Network{PublicURLs: []string{publicURL}}).HostGuard(next)
}

// Summary is the read-only network part of whoami (Settings → Server shows it).
func (n *Network) Summary() map[string]any {
	kind := n.Kind
	primary := n.Primary()
	host := ""
	if u, err := url.Parse(primary); err == nil {
		host = strings.ToLower(u.Hostname())
	}
	if kind == "" {
		switch {
		case n.Mesh != nil:
			kind = "mesh"
		case len(n.PublicURLs) == 0:
			kind = "local"
		case strings.HasSuffix(host, ".ts.net"):
			kind = "tailscale"
		case loopbackHost(host):
			kind = "local"
		default:
			kind = "proxy"
		}
	}
	listeners := []any{map[string]any{"kind": "loopback", "addresses": []string{n.Loopback}, "up": true}}
	if n.Mesh != nil {
		for _, s := range n.Mesh.Status() {
			listeners = append(listeners, map[string]any{"kind": "interface", "interface": s.Interface, "port": s.Port,
				"addresses": s.Addresses, "sources": s.Sources, "up": s.Up, "error": s.Error})
		}
	}
	return map[string]any{"kind": kind, "primary": primary, "urls": n.urls(), "listeners": listeners,
		"machines": !loopbackHost(host)} // machines can join on another computer's address only
}

func loopbackHost(h string) bool {
	if h == "localhost" {
		return true
	}
	a, err := netip.ParseAddr(h)
	return err == nil && a.Unmap().IsLoopback()
}

// plainOK: machines may join over plain http, because the primary URL is a mesh listener's
// address (the mesh encrypts it). Only an IP address counts: a name could resolve elsewhere.
func (n *Network) plainOK() bool {
	u, err := url.Parse(n.Primary())
	if err != nil || u.Scheme != "http" {
		return false
	}
	a, err := netip.ParseAddr(u.Hostname())
	if err != nil {
		return false
	}
	for _, ap := range n.meshAddrs() {
		if ap.Addr() == a.Unmap() {
			return true
		}
	}
	return false
}

// ownOrigin: guard's test for a page of the server's own (with no Network, as in older tests:
// the base URL only).
func (a *API) ownOrigin(o string) bool {
	if a.net == nil {
		return strings.EqualFold(strings.TrimRight(o, "/"), a.base)
	}
	return a.net.ownOrigin(o)
}

// machineCreated: what POST /machines answers. The install command allows plain http
// (SB_PLAIN_OK=1) only when the primary URL is a mesh listener's address; plain_ok tells
// clients that set the machine up themselves (the desktop over SSH) to pass it on. Over plain
// http to a mesh address the command first checks that the route to it goes out of a mesh
// interface (WireGuard or tun/tap) and binds curl to it, so a LAN that uses the same range
// can't serve the installer.
func machineCreated(a *API, m any, token string) map[string]any {
	plain := a.net != nil && a.net.plainOK()
	fetch := "curl -fsSL " + a.base + "/machine/install.sh"
	if ip, ok := plainMeshIP(a.base); ok {
		fetch = "d=$(ip route get " + ip.String() + " | sed -n 's/.* dev \\([^ ]*\\).*/\\1/p;q'); " +
			"{ [ -e /sys/class/net/$d/tun_flags ] || grep -qx DEVTYPE=wireguard /sys/class/net/$d/uevent 2>/dev/null || " +
			"{ echo \"The route to " + ip.String() + " isn't through a mesh interface: is the mesh up on this computer?\" >&2; false; }; } && " +
			"curl -fsSL --interface \"if!$d\" " + a.base + "/machine/install.sh"
	}
	run := "sh -s -- "
	if plain {
		run = "SB_PLAIN_OK=1 sh -s -- "
	}
	return map[string]any{"machine": m, "token": token, "install": fetch + " | " + run + a.base, "server": a.base, "plain_ok": plain}
}

// plainMeshIP: the base URL is plain http to an IP address that isn't loopback.
func plainMeshIP(base string) (netip.Addr, bool) {
	u, err := url.Parse(base)
	if err != nil || u.Scheme != "http" {
		return netip.Addr{}, false
	}
	ip, err := netip.ParseAddr(u.Hostname())
	if err != nil || ip.Unmap().IsLoopback() {
		return netip.Addr{}, false
	}
	return ip, true
}
