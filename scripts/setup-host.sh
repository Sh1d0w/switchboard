#!/bin/sh
# Sets up a computer for Switchboard, from nothing: what's missing (git, Docker, Docker
# access, Tailscale, staying up after logout), then either
#   setup-host.sh server    the control plane (switchboardd and sbctl next to this script),
#                           published on the tailnet only
#   setup-host.sh machine   a machine in a control plane's pool (the server's address and the
#                           machine token come on stdin)
#
# The desktop app runs it over SSH and shows its progress; it can also be run by hand. The
# first line of stdin may carry the sudo password (the app asks for it only if sudo needs
# one); by hand, sudo asks for itself. Progress lines start with @:
#   @step <id> <run|ok|skip|fail> <text>    @auth <url>    @need sudo    @result <k>=<v>
# It exits 10 when it needs the sudo password (and has none), 1 on failure.
set -eu

MODE="${1:-}"
HERE="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
ME="$(id -un)"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}" # systemctl --user over ssh
TMP="$(mktemp -d)" # downloads: private to this run
trap 'rm -rf "$TMP"' EXIT
step() { printf '@step %s %s %s\n' "$1" "$2" "$3"; }
fail() { step "$1" fail "$2"; exit 1; }

# The app sends the sudo password (maybe empty) and, for a machine, the server and token.
SUDO_PASS=""
if [ ! -t 0 ]; then
  IFS= read -r SUDO_PASS || true
  if [ "$MODE" = machine ]; then IFS= read -r SERVER || true; IFS= read -r TOKEN || true; fi
fi
[ "$MODE" = machine ] && [ -t 0 ] && { printf 'Server address: '; read -r SERVER; printf 'Machine token: '; stty -echo; read -r TOKEN; stty echo; echo; }

as_root() {
  if [ "$(id -u)" = 0 ]; then "$@"
  elif sudo -n true 2>/dev/null; then sudo "$@"
  elif [ -n "$SUDO_PASS" ]; then printf '%s\n' "$SUDO_PASS" | sudo -S -p '' "$@"
  elif [ -t 0 ]; then sudo "$@"
  else echo "@need sudo"; exit 10
  fi
}

# runs a command that may need the user to approve something in a browser (Tailscale): the
# link is passed on, and it's waited for (10 minutes at most)
with_approval() {
  out="$TMP/approval.out"
  "$@" >"$out" 2>&1 &
  pid=$! sent="" n=0
  while kill -0 "$pid" 2>/dev/null && [ $n -lt 600 ]; do
    url="$(grep -Eo 'https://login\.tailscale\.com/[^ ]+' "$out" | head -1 || true)"
    if [ -n "$url" ] && [ -z "$sent" ]; then echo "@auth $url"; sent=1; fi
    sleep 1; n=$((n + 1))
  done
  kill "$pid" 2>/dev/null || true
  if wait "$pid"; then return 0; else return 1; fi
}

pkg_install() { # git, curl…
  if command -v apt-get >/dev/null; then as_root env DEBIAN_FRONTEND=noninteractive apt-get update -qq && as_root env DEBIAN_FRONTEND=noninteractive apt-get install -y -qq "$@"
  elif command -v dnf >/dev/null; then as_root dnf install -y -q "$@"
  elif command -v pacman >/dev/null; then as_root pacman -S --noconfirm --needed "$@"
  else return 1; fi
}

# the commit count in a version (0.1.0.r142.g1e276b0 → 142), 0 without one
build_number() { n="$(printf '%s' "$1" | tr '.' '\n' | sed -n 's/^r\([0-9][0-9]*\)$/\1/p' | head -1)"; echo "${n:-0}"; }

# ---- this computer ----
step os run "Checking the system"
[ "$(uname -s)" = Linux ] || fail os "Switchboard needs Linux (this is $(uname -s))."
command -v systemctl >/dev/null || fail os "Switchboard runs as a systemd service; this system has no systemd."
case "$(uname -m)" in x86_64) ARCH=amd64 ;; aarch64|arm64) ARCH=arm64 ;; *) fail os "Unsupported processor: $(uname -m)." ;; esac
[ "$MODE" = machine ] && [ "$ARCH" != amd64 ] && fail os "Machines in the pool are x86-64 for now (this is $(uname -m))."
step os ok "Linux, $(uname -m)"

step git run "git"
if command -v git >/dev/null && command -v curl >/dev/null; then step git skip "git and curl are there"
else pkg_install git curl ca-certificates >/dev/null 2>&1 || fail git "Couldn't install git and curl (no apt, dnf or pacman?)."; step git ok "Installed git and curl"; fi

step docker run "Docker"
if command -v docker >/dev/null; then step docker skip "Docker is there"
else
  curl -fsSL https://get.docker.com -o "$TMP/get-docker.sh" || fail docker "Couldn't download Docker's installer."
  as_root sh "$TMP/get-docker.sh" >/dev/null 2>&1 || fail docker "Docker's installer failed (see: curl -fsSL https://get.docker.com | sudo sh)."
  as_root systemctl enable --now docker >/dev/null 2>&1 || true
  step docker ok "Installed Docker"
fi

# Joining the docker group takes effect at the next login. Until then the services run
# under sg docker, so nothing has to restart the user's session.
step docker-access run "Docker access for $ME"
SG=""
if docker info >/dev/null 2>&1; then step docker-access skip "$ME can use Docker"
else
  if ! id -nG "$ME" | tr ' ' '\n' | grep -qx docker; then
    as_root usermod -aG docker "$ME" || fail docker-access "Couldn't add $ME to the docker group."
  fi
  as_root systemctl start docker >/dev/null 2>&1 || true
  sg docker -c "docker info" >/dev/null 2>&1 || fail docker-access "Docker doesn't answer (sudo systemctl status docker)."
  SG="$(command -v sg)"
  step docker-access ok "$ME can use Docker"
fi

step tailscale run "Tailscale"
if ! command -v tailscale >/dev/null; then
  curl -fsSL https://tailscale.com/install.sh -o "$TMP/ts-install.sh" || fail tailscale "Couldn't download Tailscale's installer."
  as_root sh "$TMP/ts-install.sh" >/dev/null 2>&1 || fail tailscale "Tailscale's installer failed."
fi
if ! tailscale status >/dev/null 2>&1; then
  as_root true # (asks for the password here, not inside the wait below)
  step tailscale run "Sign this computer into your tailnet (a browser tab opens)"
  with_approval as_root tailscale up || fail tailscale "It wasn't added to the tailnet in time; try again."
fi
NAME="$(tailscale status --peers=false --json 2>/dev/null | sed -n 's/.*"DNSName": *"\([^"]*\)\.".*/\1/p' | head -1)"
step tailscale ok "On the tailnet as ${NAME:-this computer}"

step linger run "Staying up after logout"
if loginctl show-user "$ME" -p Linger 2>/dev/null | grep -q yes; then step linger skip "Already on"
else as_root loginctl enable-linger "$ME" || fail linger "Couldn't turn on lingering for $ME."; step linger ok "On"; fi

# ---- the control plane ----
if [ "$MODE" = server ]; then
  [ -n "$NAME" ] || fail tailscale "This computer has no tailnet name (MagicDNS off?)."
  URL="https://$NAME"
  step install run "Installing Switchboard"
  # Funnel would put it on the internet: refuse before installing or publishing anything
  FUNNEL="$(tailscale funnel status 2>&1)" || fail install "Couldn't check Tailscale Funnel: $FUNNEL"
  if printf '%s' "$FUNNEL" | grep -q "Funnel on"; then
    fail install "Tailscale Funnel is on here, which would put Switchboard on the internet. Turn it off first: tailscale funnel reset"
  fi
  [ -x "$HERE/switchboardd" ] && [ -x "$HERE/sbctl" ] || fail install "switchboardd and sbctl aren't next to this script."
  mkdir -p "$HOME/.local/bin"
  NEW="$("$HERE/switchboardd" version)" || fail install "The server doesn't run here."
  HAVE="$("$HOME/.local/bin/switchboardd" version 2>/dev/null || echo none)"
  if [ "$HAVE" != none ] && [ "$(build_number "$HAVE")" -gt "$(build_number "$NEW")" ]; then
    INSTALLED="$HAVE (newer than this app's $NEW, so kept)"
  else
    for b in switchboardd sbctl; do
      install -m 755 "$HERE/$b" "$HOME/.local/bin/$b.new" || fail install "Couldn't install $b."
      mv "$HOME/.local/bin/$b.new" "$HOME/.local/bin/$b" || fail install "Couldn't install $b."
    done
    INSTALLED="$NEW"
  fi
  UNIT="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user/switchboardd.service"
  mkdir -p "$(dirname "$UNIT")"
  RUN="%h/.local/bin/switchboardd -addr 127.0.0.1:7777 -public-url $URL"
  [ -z "$SG" ] || RUN="$SG docker -c 'exec $HOME/.local/bin/switchboardd -addr 127.0.0.1:7777 -public-url $URL'"
  cat >"$UNIT" <<EOF
[Unit]
Description=Switchboard control plane ($URL)
After=network-online.target docker.service

[Service]
ExecStart=$RUN
Restart=on-failure
RestartSec=3

[Install]
WantedBy=default.target
EOF
  systemctl --user daemon-reload
  systemctl --user enable switchboardd >/dev/null 2>&1
  systemctl --user restart switchboardd
  n=0; until curl -s -o /dev/null http://127.0.0.1:7777/api/v1/health; do
    n=$((n + 1)); [ $n -gt 50 ] && fail install "It didn't start: journalctl --user -u switchboardd"; sleep 0.2
  done
  step install ok "Running $INSTALLED"

  step publish run "Publishing it on your tailnet"
  if ! with_approval tailscale serve --bg 7777; then # it may need permission to, once
    as_root tailscale set --operator="$ME" >/dev/null 2>&1 || true
    with_approval tailscale serve --bg 7777 || fail publish "tailscale serve didn't work (HTTPS certificates on for the tailnet?)."
  fi
  step publish ok "$URL (tailnet only)"
  echo "@result url=$URL"
fi

# ---- a machine in the pool ----
if [ "$MODE" = machine ]; then
  step agent run "Installing the machine agent"
  [ -n "${SERVER:-}" ] && [ -n "${TOKEN:-}" ] || fail agent "The server's address and the machine token are needed."
  curl -fsSL "$SERVER/machine/install.sh" -o "$TMP/sb-machine.sh" || fail agent "Couldn't reach $SERVER from here (is this computer on the same tailnet?)."
  # the token goes in the environment, never on a command line
  export SB_TOKEN="$TOKEN" SB_SG="$SG"
  if [ -n "$SG" ]; then sg docker -c "sh '$TMP/sb-machine.sh' '$SERVER'" >"$TMP/sb-machine.log" 2>&1
  else sh "$TMP/sb-machine.sh" "$SERVER" >"$TMP/sb-machine.log" 2>&1; fi || { tail -3 "$TMP/sb-machine.log" | sed 's/^/  /'; fail agent "The agent's installer failed."; }
  step agent ok "Connected to $SERVER"
fi
case "$HERE" in */.cache/switchboard-setup) rm -rf "$HERE" ;; esac # what the app copied
