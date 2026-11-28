#!/bin/sh
# Installs the Switchboard control plane on a server as a systemd user service, reachable
# only over your tailnet (tailscale serve gives it an https address there).
#
#   ./install-server.sh            from the folder `make server-bundle` made (copied to the
#                                  server), as the user that will own Switchboard's data
#
# The server needs Linux, Docker (your user in the docker group), git and Tailscale.
# Everything (projects, chats, keys, memory) lives in ~/.local/share/switchboard there.
set -eu

HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
say() { printf '\033[1m%s\033[0m\n' "$*"; }
fail() { printf '\033[31m%s\033[0m\n' "$*" >&2; exit 1; }

[ "$(uname -s)" = Linux ] || fail "The control plane runs on Linux."
[ -x "$HERE/switchboardd" ] && [ -x "$HERE/sbctl" ] || fail "Run this from the folder with switchboardd and sbctl (make server-bundle)."
"$HERE/switchboardd" -h >/dev/null 2>&1 || [ $? -eq 2 ] || fail "This switchboardd doesn't run here: build the bundle for this server's architecture ($(uname -m))."
command -v docker >/dev/null 2>&1 || fail "Docker is required: https://docs.docker.com/engine/install/"
docker info >/dev/null 2>&1 || fail "$(id -un) can't use Docker: sudo usermod -aG docker $(id -un), then log in again."
command -v git >/dev/null 2>&1 || fail "git is required (sudo apt install git)."
command -v tailscale >/dev/null 2>&1 || fail "Tailscale is required: https://tailscale.com/download/linux"
command -v systemctl >/dev/null 2>&1 || fail "systemd is required to run Switchboard as a service."

# The address on the tailnet: this machine's MagicDNS name.
NAME="$(tailscale status --peers=false --json 2>/dev/null | sed -n 's/.*"DNSName": *"\([^"]*\)\.".*/\1/p' | head -1)"
[ -n "$NAME" ] || fail "Tailscale isn't up on this server (tailscale up)."
URL="https://$NAME"

say "Installing switchboardd and sbctl into ~/.local/bin"
mkdir -p "$HOME/.local/bin"
for b in switchboardd sbctl; do
  install -m 755 "$HERE/$b" "$HOME/.local/bin/$b.new" && mv "$HOME/.local/bin/$b.new" "$HOME/.local/bin/$b"
done

say "Setting up the service (switchboardd.service, for $(id -un))"
UNIT="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user/switchboardd.service"
mkdir -p "$(dirname "$UNIT")"
cat >"$UNIT" <<EOF
[Unit]
Description=Switchboard control plane ($URL)
After=network-online.target docker.service

[Service]
ExecStart=%h/.local/bin/switchboardd -addr 127.0.0.1:7777 -public-url $URL
Restart=on-failure
RestartSec=3

[Install]
WantedBy=default.target
EOF
systemctl --user daemon-reload
systemctl --user enable --now switchboardd
# keep it running while nobody is logged in
loginctl enable-linger "$(id -un)" 2>/dev/null || sudo loginctl enable-linger "$(id -un)" || \
  echo "Run 'sudo loginctl enable-linger $(id -un)' so it keeps running after you log out."

for _ in $(seq 50); do curl -s -o /dev/null http://127.0.0.1:7777/api/v1/health && break; sleep 0.2; done
curl -s -o /dev/null http://127.0.0.1:7777/api/v1/health || fail "switchboardd didn't start: journalctl --user -u switchboardd"

say "Publishing it on the tailnet only ($URL)"
if ! tailscale serve --bg 7777 >/dev/null 2>&1; then
  echo "tailscale serve needs permission once: sudo tailscale set --operator=$(id -un), then run this script again."
  exit 1
fi
if tailscale funnel status 2>/dev/null | grep -q "Funnel on"; then
  echo "Warning: Tailscale Funnel is on for this machine, which puts services on the public internet. Turn it off: tailscale funnel reset" >&2
fi

say "Done. Switchboard runs at $URL (tailnet only)."
cat <<EOF

Next, on this server:
  sbctl device add "My laptop"        # prints the token for your desktop app

Then in the desktop app: Connect to a server → $URL and that token.
Logs: journalctl --user -u switchboardd -f      Update: copy a new bundle and run this again.
EOF
