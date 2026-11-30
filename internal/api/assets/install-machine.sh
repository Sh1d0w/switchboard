#!/bin/sh
# Adds this computer to a Switchboard control plane's pool of machines: installs the
# machine agent (a user service) that runs chats in Docker for it.
#   curl -fsSL <server>/machine/install.sh | sh -s -- <server>
set -eu
SERVER="${1:?usage: sh install.sh <server-url>}"
SERVER="${SERVER%/}"
# https, or http to this computer or a Tailscale/Headscale address (100.64.0.0/10, encrypted
# by WireGuard); with SB_PLAIN_OK=1 (the server's command adds it when its address is a mesh
# listener's) also http to a private or unique-local IP address on the mesh. Never to a name.
PLAIN=""
if [ "${SB_PLAIN_OK:-}" = 1 ] && printf '%s' "$SERVER" | grep -Eiq '^http://(10\.[0-9]{1,3}|172\.(1[6-9]|2[0-9]|3[01])|192\.168)\.[0-9]{1,3}\.[0-9]{1,3}(:[0-9]+)?$|^http://\[f[cd][0-9a-f]{0,2}:[0-9a-f:]*\](:[0-9]+)?$'; then
  PLAIN=1
elif ! printf '%s' "$SERVER" | grep -Eiq '^https://[^/]+$|^http://(127\.0\.0\.1|localhost|\[::1\]|\[fd7a:115c:a1e0:[0-9a-f:]*\]|100\.(6[4-9]|[7-9][0-9]|1[01][0-9]|12[0-7])\.[0-9]{1,3}\.[0-9]{1,3})(:[0-9]+)?$'; then
  echo "The server must be https, or http to its mesh address, not $SERVER: the token would travel in the clear." >&2; exit 1
fi
case "$(uname -s)/$(uname -m)" in
  Linux/x86_64) ;;
  *) echo "Switchboard machines are Linux x86-64 for now (this is $(uname -s)/$(uname -m))." >&2; exit 1 ;;
esac
command -v docker >/dev/null 2>&1 || { echo "Docker is required: https://docs.docker.com/engine/install/" >&2; exit 1; }
docker info >/dev/null 2>&1 || { echo "$(id -un) can't use Docker: add it to the docker group (then log in again)." >&2; exit 1; }
command -v systemctl >/dev/null 2>&1 || { echo "systemd is required to run the agent as a service." >&2; exit 1; }

TOKEN="${SB_TOKEN:-}"
if [ -z "$TOKEN" ]; then
  printf "Machine token (from Switchboard: Settings > Machines > Add machine): " >/dev/tty
  stty -echo </dev/tty; read -r TOKEN </dev/tty; stty echo </dev/tty; echo >/dev/tty
fi
case "$TOKEN" in sbm_*) ;; *) echo "That isn't a machine token (they start with sbm_)." >&2; exit 1 ;; esac

BIN="$HOME/.local/bin"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/switchboard-machine"
UNIT="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user/switchboard-machine.service"
mkdir -p "$BIN" "$CONF" "$(dirname "$UNIT")"
chmod 700 "$CONF"
echo "Downloading the agent from $SERVER …"
curl -fsSL -H "Authorization: Bearer $TOKEN" "$SERVER/machine/v1/binary" -o "$BIN/switchboardd.new"
chmod 755 "$BIN/switchboardd.new"
mv "$BIN/switchboardd.new" "$BIN/switchboardd"
( umask 077; printf 'SB_SERVER=%s\nSB_TOKEN=%s\n' "$SERVER" "$TOKEN" > "$CONF/env"; [ -z "$PLAIN" ] || echo SB_PLAIN_OK=1 >> "$CONF/env" )
# just added to the docker group (SB_SG is sg's path): run through sg until the next login
RUN="$BIN/switchboardd machine"
[ -z "${SB_SG:-}" ] || RUN="$SB_SG docker -c 'exec $BIN/switchboardd machine'"
cat > "$UNIT" <<UNITEOF
[Unit]
Description=Switchboard machine (runs chats for $SERVER)
After=network-online.target

[Service]
EnvironmentFile=$CONF/env
ExecStart=$RUN
Restart=always
RestartSec=5
# 3: removed from the pool
RestartPreventExitStatus=3

[Install]
WantedBy=default.target
UNITEOF
systemctl --user daemon-reload
systemctl --user enable --now switchboard-machine
loginctl enable-linger "$(id -un)" 2>/dev/null || echo "Tip: 'sudo loginctl enable-linger $(id -un)' keeps it running while you're logged out."
echo "Done: this machine shows up in Switchboard's Settings > Machines within a few seconds."
echo "Remove it there (it finishes its running work first), then: systemctl --user disable --now switchboard-machine"
