# Switchboard base image: every project image is built FROM this.
# The runner is NOT baked in; it is mounted read-only from the Switchboard checkout.
FROM node:24-trixie-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      git ca-certificates curl ripgrep procps less jq unzip xz-utils python3 make g++ \
      imagemagick scrot ffmpeg iproute2 net-tools x11-apps xvfb xauth dbus-x11 \
      fonts-dejavu chromium \
 && rm -rf /var/lib/apt/lists/*

# Pinned agent harness (>=7 days old, per the user's npm min-release-age policy).
RUN npm install -g opencode-ai@1.19.6 && npm cache clean --force && opencode --version

# Agents run as the host user's uid with HOME=/home/sb (bind-mounted per chat).
RUN mkdir -p /home/sb /sb && chmod 1777 /home/sb \
 && git config --system safe.directory '*' \
 && git config --system init.defaultBranch main

ENV OPENCODE_DISABLE_AUTOUPDATE=1 \
    NPM_CONFIG_UPDATE_NOTIFIER=false

WORKDIR /work
