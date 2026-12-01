# Switchboard base image: every project image is built FROM this.
# The runner is NOT baked in; it is mounted read-only from the Switchboard checkout.
# It's built once, on the control plane; machines pull it from there (imageshare.go).
#
# Pinned by digest, so a rebuild starts from the same Node and Debian. To move on, change the
# tag and the digest together (docker buildx imagetools inspect node:<tag>), to a release at
# least 7 days old.
ARG NODE=node:24.22.3-trixie-slim@sha256:4d00acb4bcc42c454c4eb801526f7ad7f772ea3bd4fd168c5cc2e384abcbb9d4

# OpenCode, the agent harness, installed in a stage of its own: only its binary is kept (the
# npm package carries one per CPU variant, ~200 MB each). On x64 it's the baseline build,
# which runs on every x64 CPU: the image is built on one computer and run on others. Pinned
# (>=7 days old, per the user's npm min-release-age policy).
FROM ${NODE} AS opencode
RUN npm install -g opencode-ai@1.19.6 \
 && case "$(uname -m)" in x86_64) v=x64-baseline ;; aarch64) v=arm64 ;; *) echo "unsupported CPU: $(uname -m)" >&2; exit 1 ;; esac \
 && install -D -m 0755 "/usr/local/lib/node_modules/opencode-ai/node_modules/opencode-linux-$v/bin/opencode" /out/opencode \
 && /out/opencode --version

FROM ${NODE}
LABEL org.opencontainers.image.title="switchboard-base" \
      org.opencontainers.image.description="The image every Switchboard chat starts from" \
      org.opencontainers.image.base.name="docker.io/library/node:24.22.3-trixie-slim"

# Two layers, the big and rarely changed one first (browser, media, X for screenshots), then
# the everyday tools: a pull fetches them side by side, and a change to the tools leaves the
# big one as it was built.
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      chromium ffmpeg imagemagick scrot xvfb xauth x11-apps dbus-x11 fonts-dejavu \
 && rm -rf /var/lib/apt/lists/*
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      git ca-certificates curl ripgrep procps less jq unzip xz-utils python3 make g++ iproute2 net-tools \
 && rm -rf /var/lib/apt/lists/*

COPY --from=opencode /out/opencode /usr/local/bin/opencode

# Agents run as the host user's uid with HOME=/home/sb (bind-mounted per chat).
RUN mkdir -p /home/sb /sb && chmod 1777 /home/sb \
 && git config --system safe.directory '*' \
 && git config --system init.defaultBranch main \
 && opencode --version

ENV OPENCODE_DISABLE_AUTOUPDATE=1 \
    NPM_CONFIG_UPDATE_NOTIFIER=false

WORKDIR /work
