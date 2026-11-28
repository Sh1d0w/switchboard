#!/usr/bin/env bash
# Checkpoint A smoke test: runs the verification checklist end to end against a real
# OpenAI-compatible endpoint, using an isolated switchboardd (own port, data and
# runtime dirs), so it never touches your normal Switchboard state.
#
#   scripts/smoke.sh [endpoint]      default endpoint: http://localhost:8000/v1
#
# Results are checked inside throwaway containers (never with host git/go in
# agent-written directories).
set -uo pipefail

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
ENDPOINT="${1:-http://localhost:8000/v1}"
WORK="$(mktemp -d "${TMPDIR:-/tmp}/sbsmoke.XXXXXX")"
export XDG_DATA_HOME="$WORK/data"
export SB_ADDR="http://127.0.0.1:7788"
RUN="${XDG_RUNTIME_DIR:-/tmp}/sbsmoke-$$"
SB="$ROOT/bin/sbctl"
PASS=0 FAIL=0
RESULTS=()

ok()   { PASS=$((PASS+1)); RESULTS+=("PASS  $1"); printf '\033[32m✓ %s\033[0m\n' "$1"; }
bad()  { FAIL=$((FAIL+1)); RESULTS+=("FAIL  $1${2:+ — $2}"); printf '\033[31m✗ %s %s\033[0m\n' "$1" "${2:-}"; }
step() { printf '\n\033[1m== %s\033[0m\n' "$1"; }

cleanup() {
  [ -n "${DPID:-}" ] && kill "$DPID" 2>/dev/null
  docker ps -aq --filter label=switchboard=1 --filter "label=switchboard.project=${PROJ:-none}" | xargs -r docker rm -f >/dev/null 2>&1
  [ -n "${PROJ:-}" ] && docker images -q "switchboard/p-$PROJ" | xargs -r docker rmi -f >/dev/null 2>&1
  rm -rf "$RUN"
  echo "logs and data kept in $WORK"
}
trap cleanup EXIT

# inspect runs a command in a throwaway container over the project's git mirror.
inspect() {
  docker run --rm --network none -u "$(id -u):$(id -g)" -v "$XDG_DATA_HOME/switchboard/projects/$PROJ/repos:/r:ro" \
    -e HOME=/tmp "$IMAGE" bash -c "$1"
}

# log_has <chat> <pattern>: the transcript of a chat matches the pattern.
# (capture first: with pipefail, grep -q exiting early would SIGPIPE the writer and fail)
log_has() { local out; out=$("$SB" log "$1" 2>/dev/null | sed 's/\x1b\[[0-9;]*m//g'); grep -qiE "$2" <<<"$out"; }

( cd "$ROOT" && go build -o bin/ ./cmd/... ) || { echo "build failed"; exit 1; }
"$ROOT/bin/switchboardd" -addr 127.0.0.1:7788 -run "$RUN" -repo "$ROOT" >"$WORK/daemon.log" 2>&1 &
DPID=$!
for _ in $(seq 50); do curl -s "$SB_ADDR/api/v1/health" >/dev/null 2>&1 && break; sleep 0.2; done

step "1. Provider: register the endpoint and test the model"
PROV_OUT=$("$SB" provider add smoke "$ENDPOINT" 2>&1) && ok "provider registered" || bad "provider registered" "$PROV_OUT"
MODEL=$(echo "$PROV_OUT" | awk '/model /{print $2; exit}')
TEST=$("$SB" models --test "$MODEL" 2>&1)
echo "$TEST" | grep -q '"tools": true' && ok "model calls tools ($MODEL)" || bad "model calls tools" "$(echo "$TEST" | grep note)"

step "2. Project: bootstrap image builds once, then is reused"
cat >"$WORK/bootstrap.sh" <<'EOF'
apt-get update -qq
apt-get install -y -qq --no-install-recommends golang-go >/dev/null
go version
EOF
PROJ=$("$SB" project create smoke-calc --bootstrap-file "$WORK/bootstrap.sh" --env SMOKE_VAR=hello-from-env)
"$SB" project secret "$PROJ" SMOKE_SECRET s3cr3t-smoke-value-91 --scope chat
"$SB" project build "$PROJ" >"$WORK/build1.log" 2>&1 && grep -q "ready" "$WORK/build1.log" && ok "image built" || bad "image built" "$(tail -3 "$WORK/build1.log")"
T0=$(date +%s%N); "$SB" project build "$PROJ" >"$WORK/build2.log" 2>&1; T1=$(date +%s%N)
MS=$(( (T1 - T0) / 1000000 ))
[ "$MS" -lt 5000 ] && ok "second build reused the image (${MS} ms)" || bad "image reuse" "took ${MS} ms"
IMAGE=$("$SB" project show "$PROJ" | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["project"]["image"])')

step "3. Chat: real work in a container, memory on request, env + secret masking"
timeout 600 "$SB" chat new "$PROJ" --wait "In /work/smoke-calc create a Go module named calc with Add and Sub plus table-driven tests, run go test, and commit. Also remember for this project: we always use table-driven tests." >"$WORK/chat1.log" 2>&1
C1=$(head -1 "$WORK/chat1.log")
inspect "git clone -q /r/smoke-calc.git /tmp/c && cd /tmp/c && git checkout -q sb/$C1 && go test ./... 2>&1" >"$WORK/test1.log" 2>&1 \
  && ok "chat's committed code passes go test (checked in a clean container)" || bad "chat code passes go test" "$(tail -3 "$WORK/test1.log")"
grep -rqi "table" "$XDG_DATA_HOME/switchboard/projects/$PROJ/memory" --include='*.md' && ok "agent wrote the preference to project memory" || bad "memory write"
docker exec "sb-$C1" printenv SMOKE_VAR 2>/dev/null | grep -q "hello-from-env" && ok "project variable reached the container" || bad "env var in container"
docker exec "sb-$C1" printenv SMOKE_SECRET 2>/dev/null | grep -q "s3cr3t-smoke-value-91" && ok "chat-scope secret reached the container" || bad "secret in container"
if log_has "$C1" "s3cr3t-smoke-value-91"; then bad "secret never appears raw in the transcript"; else ok "secret never appears raw in the transcript"; fi

step "4. Memory persists into a brand-new chat"
timeout 300 "$SB" chat new "$PROJ" --wait "Without looking at code: what testing convention does this project use? One sentence." >"$WORK/chat2.log" 2>&1
C2=$(head -1 "$WORK/chat2.log")
log_has "$C2" "table" && ok "new chat knows the convention from memory" || bad "memory in new chat"

step "5. Orchestrator: two helpers in parallel, reports, merge, artifact, todos"
timeout 1200 "$SB" chat new "$PROJ" --orchestrator --wait "The calc module is on branch sb/$C1. Fetch and merge origin/sb/$C1 into your branch first. Then use two helpers in parallel: one adds Mul, one adds Div (returns an error on divide by zero), each with table-driven tests. Wait for both reports, merge their branches, run go test, commit, and write a short plan artifact describing the work." >"$WORK/orch.log" 2>&1
O=$(head -1 "$WORK/orch.log")
"$SB" chats "$PROJ" >"$WORK/tree.txt"
HELPERS=$(grep -c "^  t" "$WORK/tree.txt" || true)
[ "$HELPERS" -ge 2 ] && ok "orchestrator started $HELPERS helpers" || bad "helpers started" "$(cat "$WORK/tree.txt")"
log_has "$O" "\[report\]|helper .* reported" && ok "helpers reported back to the orchestrator" || bad "helper reports"
inspect "git clone -q /r/smoke-calc.git /tmp/c && cd /tmp/c && git checkout -q sb/$O && grep -q 'func Mul' *.go && grep -q 'func Div' *.go && go test ./... 2>&1" >"$WORK/test2.log" 2>&1 \
  && ok "merged result has Mul and Div and passes go test" || bad "merged result" "$(tail -4 "$WORK/test2.log")"
"$SB" artifacts "$PROJ" | grep -q "ar_" && ok "plan artifact created" || bad "artifact created"
if curl -s -H "Authorization: Bearer $(cat "$XDG_DATA_HOME/switchboard/token")" "$SB_ADDR/api/v1/threads/$O" | grep -q '"todos":\[{'; then ok "todo list recorded"
else RESULTS+=("WARN  orchestrator did not write a todo list (model's choice)"); printf '\033[33m! orchestrator did not write a todo list (model choice; not a failure)\033[0m\n'; fi

step "6. Artifact edits never overwrite each other"
AR=$("$SB" artifacts "$PROJ" | awk '{print $1; exit}')
TOK=$(cat "$XDG_DATA_HOME/switchboard/token")
V=$(curl -s -H "Authorization: Bearer $TOK" "$SB_ADDR/api/v1/artifacts/$AR" | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["version"])')
curl -s -o /dev/null -w '%{http_code}' -X PUT -H "Authorization: Bearer $TOK" -d "{\"content\":\"user edit\",\"base_version\":$V}" "$SB_ADDR/api/v1/artifacts/$AR" | grep -q 200 && ok "user edit saved as v$((V+1))" || bad "user edit"
curl -s -o /dev/null -w '%{http_code}' -X PUT -H "Authorization: Bearer $TOK" -d "{\"content\":\"stale\",\"base_version\":$V}" "$SB_ADDR/api/v1/artifacts/$AR" | grep -q 409 && ok "stale edit rejected (409)" || bad "stale edit rejected"

step "7. Network policy (checked from inside a chat container)"
CT="sb-$C2"
"$SB" send "$C2" "hi" >/dev/null 2>&1; for _ in $(seq 60); do docker inspect "$CT" >/dev/null 2>&1 && break; sleep 1; done; sleep 3
NET=$(docker exec "$CT" sh -c 'curl -s -o /dev/null -w "%{http_code}" https://example.com; echo; curl -s -m5 -o /dev/null -w "%{http_code}" http://192.168.1.1/; echo; curl -s -m5 -o /dev/null -w "%{http_code}" http://100.100.100.100/; echo; curl -s -m5 -o /dev/null --noproxy "*" -w "%{http_code}" https://example.com; echo' 2>/dev/null | tr '\n' ' ')
read -r PUB LAN TAIL DIRECT <<<"$NET"
[ "$PUB" = 200 ] && ok "open mode: public internet works" || bad "public internet" "$NET"
[ "$LAN" = 403 ] && [ "$TAIL" = 403 ] && ok "LAN and tailnet addresses refused" || bad "LAN/tailnet refused" "$NET"
[ "$DIRECT" = 000 ] && ok "no route around the proxy" || bad "proxy bypass" "$NET"
"$SB" project set "$PROJ" --network restricted --allow @npm >/dev/null
R=$(docker exec "$CT" sh -c 'curl -s -o /dev/null -w "%{http_code}" https://registry.npmjs.org/; echo; curl -s -m5 -o /dev/null -w "%{http_code}" https://example.com; echo' 2>/dev/null | tr '\n' ' ')
read -r NPM EX <<<"$R"
[ "$NPM" = 200 ] && [ "$EX" != 200 ] && ok "restricted mode: allowlist enforced" || bad "allowlist" "$R"
"$SB" project set "$PROJ" --network open >/dev/null

step "8. Stop tree halts an orchestrator and its helpers"
O2=$("$SB" chat new "$PROJ" --orchestrator "Start two helpers: one writes a long README about calc, one adds a Pow function with tests. Wait for them.")
for _ in $(seq 120); do "$SB" chats "$PROJ" | grep -A9 "^$O2" | grep -q "^  t" && break; sleep 2; done
sleep 5
"$SB" stop "$O2" --tree
sleep 8
"$SB" chats "$PROJ" >"$WORK/tree2.txt"
if awk -v o="$O2" '$1==o{f=1;print;next} f&&/^  /{print;next} f{exit}' "$WORK/tree2.txt" | grep -qE " (running|starting) "; then
  bad "stop tree" "$(cat "$WORK/tree2.txt")"
else
  ok "stop tree left nothing running"
fi

printf '\n\033[1mResult: %d passed, %d failed\033[0m\n' "$PASS" "$FAIL"
printf '%s\n' "${RESULTS[@]}" >"$WORK/results.txt"
[ "$FAIL" -eq 0 ]
