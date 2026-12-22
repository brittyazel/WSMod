#!/bin/bash
# bezgelor_podman.sh - a throwaway Bezgelor server in podman, for the agent's test runs (see README.md)
#
# Runs a Bezgelor checkout (its working tree, uncommitted changes included) in a podman pod of two containers: a fresh
# PostgreSQL database and the Elixir server. Nothing is installed on the machine, and nothing is written into the
# checkout: its files are copied into the server's container (deps/, _build/, .git/ and logs/ left out). Compiled code,
# fetched dependencies and the compiled game data are kept in podman volumes between runs, so only the first start
# compiles everything; the database goes with the pod. Only the game's ports are published, on 127.0.0.1: login 6600, realm 23115, world
# 24000. The server hands out 127.0.0.1 as the world server's address.
#
# Usage:
#   bezgelor_podman.sh start BEZGELOR_DIR      start the pod; returns once the three ports take connections inside it
#   bezgelor_podman.sh account EMAIL PASSWORD  make a verified account (Bezgelor's create_test_account.exs)
#   bezgelor_podman.sh stop                    remove the pod and its database (the volumes stay)
#   bezgelor_podman.sh clean                   also remove the volumes, so the next start compiles from scratch
#
# The extracted game data is read from BEZGELOR_DATA_DIR (default ~/.local/share/bezgelor/data; Bezgelor's
# tools/extract/extract_all.py makes it from your client). WSMOD_BEZGELOR_POD names the pod (default
# wsmod-bezgelor-test), WSMOD_BEZGELOR_READY_SECONDS how long start waits (default 1800: the first start compiles).
# In test_launcher.ini:
#   start = {repo}/mods/agent/bezgelor_podman.sh start {bezgelor}
#   stop = {repo}/mods/agent/bezgelor_podman.sh stop
#   create_account = {repo}/mods/agent/bezgelor_podman.sh account {email} {password}
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

set -euo pipefail

POD="${WSMOD_BEZGELOR_POD:-wsmod-bezgelor-test}"
DATA_DIR="${BEZGELOR_DATA_DIR:-$HOME/.local/share/bezgelor/data}"
READY_SECONDS="${WSMOD_BEZGELOR_READY_SECONDS:-1800}"
# the versions Bezgelor's mise.toml and docker-compose.yml name
ELIXIR_IMAGE="docker.io/library/elixir:1.19.6-otp-28"
POSTGRES_IMAGE="docker.io/library/postgres:16-alpine"
# the database's settings, Bezgelor's development defaults; the database only lives as long as the pod
DB_USER=bezgelor
DB_PASSWORD=bezgelor_dev
DB_NAME=bezgelor_dev
GAME_PORTS=(6600 23115 24000)
# the volumes kept between runs: fetched dependencies, compiled code, mix's Hex and rebar, and the game data as the
# server compiles it on its first start (the extracted data itself is mounted read-only)
VOLUMES=("$POD-deps:/app/deps" "$POD-build:/app/_build" "$POD-mix:/root/.mix" "$POD-hex:/root/.hex"
         "$POD-compiled:/compiled")

# Prints a message to stderr and exits with an error.
# $1 = the message
die() {
    echo "bezgelor_podman: $1" >&2
    exit 1
}

# Prints a progress line.
# $1 = the message
say() {
    echo "bezgelor_podman: $1"
}

# Tells whether the pod exists.
pod_exists() {
    podman pod exists "$POD"
}

# Waits until a command succeeds, checking every 2 seconds, or fails after a time.
# $1 = seconds to wait, $2 = what is awaited (for the messages), the rest = the command
wait_for() {
    local seconds="$1" what="$2"; shift 2
    local deadline=$(( $(date +%s) + seconds ))
    until "$@" > /dev/null 2>&1; do
        if ! podman container exists "$POD-app" || [ "$(podman inspect -f '{{.State.Running}}' "$POD-app")" != "true" ]; then
            podman logs --tail 40 "$POD-app" >&2 || true
            die "the server's container stopped while waiting for $what (its last lines are above)"
        fi
        if [ "$(date +%s)" -ge "$deadline" ]; then
            podman logs --tail 40 "$POD-app" >&2 || true
            die "$what was not ready within $seconds s (the server's last lines are above)"
        fi
        sleep 2
    done
}

# Tells whether every game port takes a connection inside the pod (from the outside, podman's port forwarding answers
# before the server listens).
ports_listening() {
    local port
    for port in "${GAME_PORTS[@]}"; do
        podman exec "$POD-app" bash -c "exec 3<>/dev/tcp/127.0.0.1/$port" || return 1
    done
}

# Removes the pod when a start fails part way, so a failed start leaves nothing running. Set as the EXIT trap by start
# until the server is ready.
remove_unfinished() {
    echo "bezgelor_podman: the start failed; removing the pod" >&2
    podman pod rm -f -t 10 "$POD" > /dev/null 2>&1 || true
}

# Starts the pod: the database, then the server from a copy of the checkout; returns once the game ports listen.
# $1 = the Bezgelor checkout
start() {
    local checkout="$1"
    [ -f "$checkout/mix.exs" ] || die "$checkout is not a Bezgelor checkout (no mix.exs)"
    [ -n "$(ls -A "$DATA_DIR" 2>/dev/null)" ] ||
        die "no game data in $DATA_DIR: make it with python3 -I tools/extract/extract_all.py --client-dir <install>/Patch --out $DATA_DIR"
    pod_exists && die "the pod $POD exists already (bezgelor_podman.sh stop removes it)"

    local publish=() port
    for port in "${GAME_PORTS[@]}"; do
        publish+=(-p "127.0.0.1:$port:$port")
    done
    podman pod create --name "$POD" "${publish[@]}" > /dev/null
    trap remove_unfinished EXIT
    say "pod $POD, game ports published on 127.0.0.1"

    podman run -d --pod "$POD" --name "$POD-db" \
        -e POSTGRES_USER="$DB_USER" -e POSTGRES_PASSWORD="$DB_PASSWORD" -e POSTGRES_DB="$DB_NAME" \
        "$POSTGRES_IMAGE" > /dev/null
    local db_deadline=$(( $(date +%s) + 120 ))
    until podman exec "$POD-db" pg_isready -U "$DB_USER" -d "$DB_NAME" > /dev/null 2>&1; do
        [ "$(date +%s)" -lt "$db_deadline" ] || die "the database did not come up within 120 s"
        sleep 1
    done
    say "database ready"

    local volume_args=() volume
    for volume in "${VOLUMES[@]}"; do
        volume_args+=(-v "$volume")
    done
    # deps.get and the compile reuse the volumes; the database is made and migrated, then seeded from bezgelor_db,
    # where its seeds are (the realm and its world address, from WORLD_PUBLIC_ADDRESS); then the servers run in the
    # foreground of the container. The seeds run with bezgelor_db's own boot sync of permissions and roles turned off
    # (sync_permissions_at_boot): started with them, it inserts the same roles at the same time on a fresh database,
    # and one of the two fails on the roles' unique name
    podman create --pod "$POD" --name "$POD-app" -w /app "${volume_args[@]}" -v "$DATA_DIR:/data:ro" \
        -e MIX_ENV=dev -e POSTGRES_HOST=127.0.0.1 -e POSTGRES_PORT=5432 -e POSTGRES_USER="$DB_USER" \
        -e POSTGRES_PASSWORD="$DB_PASSWORD" -e POSTGRES_DB="$DB_NAME" -e WORLD_PUBLIC_ADDRESS=127.0.0.1 \
        -e BEZGELOR_DATA_DIR=/data -e BEZGELOR_COMPILED_DIR=/compiled \
        "$ELIXIR_IMAGE" \
        sh -c 'mix local.hex --force --if-missing && mix local.rebar --force --if-missing && mix deps.get &&
               mix ecto.create && mix ecto.migrate &&
               (cd apps/bezgelor_db && mix run --no-start -e "
                    Application.put_env(:bezgelor_db, :sync_permissions_at_boot, false)
                    {:ok, _} = Application.ensure_all_started(:bezgelor_db)
                    Code.eval_file(\"priv/repo/seeds.exs\")") &&
               exec mix phx.server' > /dev/null
    # the working tree, with its files' times, so the compile in the volume only redoes what changed; under app/ and
    # copied to /, since /app is only made when the container starts
    tar -C "$checkout" --exclude=./deps --exclude=./_build --exclude=./.git --exclude=./logs --exclude=./node_modules \
        --transform 's,^\.,app,' -cf - . | podman cp - "$POD-app:/"
    podman start "$POD-app" > /dev/null
    say "server starting from a copy of $checkout ($(git -C "$checkout" describe --always --dirty 2>/dev/null || echo 'not a git checkout'))"

    wait_for "$READY_SECONDS" "the game ports" ports_listening
    trap - EXIT
    say "server ready: ports ${GAME_PORTS[*]} listen"
}

# Makes a verified account in the running server's database.
# $1 = the email address, $2 = the password
account() {
    pod_exists || die "the pod $POD is not running (bezgelor_podman.sh start first)"
    podman exec -w /app "$POD-app" mix run --no-start tools/botkit/scripts/create_test_account.exs "$1" "$2"
}

# Removes the pod and its containers (the database with them); the volumes stay.
stop() {
    if pod_exists; then
        podman pod rm -f -t 10 "$POD" > /dev/null
        say "pod $POD removed"
    else
        say "no pod $POD"
    fi
}

# Removes the pod and the volumes.
clean() {
    stop
    local volume
    for volume in "${VOLUMES[@]}"; do
        podman volume rm -f "${volume%%:*}" > /dev/null 2>&1 || true
    done
    say "volumes removed"
}

case "${1:-}" in
    start)
        [ $# -eq 2 ] || die "usage: $0 start BEZGELOR_DIR"
        start "$2"
        ;;
    account)
        [ $# -eq 3 ] || die "usage: $0 account EMAIL PASSWORD"
        account "$2" "$3"
        ;;
    stop) stop ;;
    clean) clean ;;
    *) die "usage: $0 start BEZGELOR_DIR | account EMAIL PASSWORD | stop | clean" ;;
esac
