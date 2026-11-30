package main

import (
	"errors"
	"flag"
	"fmt"
	"net"
	"net/url"
	"regexp"
	"strconv"
	"strings"

	"switchboard/internal/api"
)

// listFlag is a flag that may be given more than once.
type listFlag []string

func (l *listFlag) String() string     { return strings.Join(*l, ",") }
func (l *listFlag) Set(v string) error { *l = append(*l, v); return nil }

// netFlags: how the server is reached. They're only ever set from the server's shell (the
// setup script, the unit's flags), never through the API.
type netFlags struct {
	addr   string
	public listFlag
	kind   string
}

var kindRe = regexp.MustCompile(`^[a-z][a-z0-9-]{0,23}$`)

func (f *netFlags) register(fs *flag.FlagSet) {
	fs.StringVar(&f.addr, "addr", "127.0.0.1:7777", "listen address (loopback only; other devices come through tailscale serve, a mesh listener (-listen-iface) or an SSH tunnel)")
	fs.Var(&f.public, "public-url", "an address other devices and browsers use, e.g. https://box.tailnet.ts.net; repeatable, the first is the primary one (default http://<addr>)")
	fs.StringVar(&f.kind, "network", "", "the kind of network, as setup chose it (local, tailscale, headscale, wireguard, netbird, zerotier, nebula, …); only shown in Settings")
}

// network checks the flags and describes how the server is reached.
func (f *netFlags) network() (*api.Network, error) {
	host, port, err := net.SplitHostPort(f.addr)
	if err != nil || !(host == "127.0.0.1" || host == "localhost" || host == "::1") {
		return nil, errors.New("switchboardd listens on loopback only (e.g. 127.0.0.1:7777); for other devices use tailscale serve, a mesh listener (-listen-iface) or an SSH tunnel")
	}
	if p, err := strconv.Atoi(port); err != nil || p < 1 || p > 65535 {
		return nil, errors.New("-addr needs a port, e.g. 127.0.0.1:7777")
	}
	if f.kind != "" && !kindRe.MatchString(f.kind) {
		return nil, fmt.Errorf("-network %q: a word like tailscale or wireguard", f.kind)
	}
	n := &api.Network{Kind: f.kind, Loopback: f.addr, Strict: f.kind != "" || len(f.public) > 1}
	for _, p := range f.public {
		u, err := url.Parse(p)
		if err != nil || (u.Scheme != "http" && u.Scheme != "https") || u.Host == "" || u.Path != "" && u.Path != "/" ||
			u.User != nil || u.RawQuery != "" || u.Fragment != "" {
			return nil, fmt.Errorf("-public-url %q must be a base URL like https://box.tailnet.ts.net", p)
		}
		n.PublicURLs = append(n.PublicURLs, strings.TrimRight(p, "/"))
	}
	return n, nil
}
