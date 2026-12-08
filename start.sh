#!/usr/bin/env bash
# @file start.sh
# @brief One-command launcher for the DivingMap local development environment. Lines 5-21 are the --help text.
#
# Starts the DivingMap local development environment with one command: the database and the object storage
# (Docker), the C++ backend and the frontend.
#
#   ./start.sh            start everything; press Ctrl-C to stop the backend and the frontend
#   ./start.sh --no-seed  do not import the bundled dive sites
#   ./start.sh --no-open  do not open the browser automatically
#   ./start.sh --share    let friends on the Tailscale network reach it too (Tailscale must be connected)
#   ./start.sh --video    compile the video module into the backend (needs ffmpeg; flipping this switch makes
#                         the whole backend recompile once)
#
# --share uses this machine's Tailscale address by default; to use another address (for example a LAN IP), set
# the environment variable SHARE_HOST. Every start makes sure the 51 real dive sites and their photos are in
# the database: existing ones are skipped, so only the first start needs the network to download the photos
# (a minute or two). The first run also installs the dependencies and compiles, and the backend's C++
# dependencies take ten-odd minutes; later runs only compile incrementally.
# The database and object storage containers keep running after the script exits; stop them with
# docker compose stop.
set -euo pipefail
cd "$(dirname "$0")"

readonly backend_port=8080
readonly frontend_port=5173
readonly server=backend/build/debug/divingmap-server

seed=true
open_browser=true
share=false
video=false
for arg in "$@"; do
  case "$arg" in
    --no-seed) seed=false ;;
    --no-open) open_browser=false ;;
    --share) share=true ;;
    --video) video=true ;;
    -h | --help)
      sed -n '5,21p' "$0" | sed 's/^# \{0,1\}//'
      exit 0
      ;;
    *)
      echo "unknown option: $arg (see --help)" >&2
      exit 2
      ;;
  esac
done

# @brief Prints a highlighted step heading.
# @param $* Text of the heading.
step() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
# @brief Prints an error message in red to stderr and exits with status 1.
# @param $* Text of the error message.
die() {
  printf '\033[1;31mERROR: %s\033[0m\n' "$*" >&2
  exit 1
}

# ---- Check the environment ----

for tool in docker scons npm curl; do
  command -v "$tool" > /dev/null || die "$tool not found; install it first (see the setup section of backend/README.md)"
done
if "$video"; then
  for tool in ffmpeg ffprobe; do
    command -v "$tool" > /dev/null || die "the video module needs $tool; install ffmpeg first (macOS: brew install ffmpeg)"
  done
fi
docker info > /dev/null 2>&1 || die "Docker is not running; start Docker Desktop first"

# ---- Sharing with friends ----

# The address friends use to reach this machine. Empty means the environment is for this machine only.
share_host=""
if "$share"; then
  share_host="${SHARE_HOST:-}"
  if [ -z "$share_host" ]; then
    # On macOS, Tailscale installed from the App Store does not necessarily put its command-line tool on PATH.
    tailscale_cli="$(command -v tailscale || true)"
    if [ -z "$tailscale_cli" ] && [ -x /Applications/Tailscale.app/Contents/MacOS/Tailscale ]; then
      tailscale_cli=/Applications/Tailscale.app/Contents/MacOS/Tailscale
    fi
    [ -n "$tailscale_cli" ] || die "Tailscale not found; install it, or set SHARE_HOST=<address of this machine> to the address friends should use"
    share_host="$("$tailscale_cli" ip -4 2> /dev/null | head -n 1 || true)"
    case "$share_host" in
      [0-9]*.[0-9]*.[0-9]*.[0-9]*) ;;
      *) die "Tailscale is not connected; sign in and connect in Tailscale, then run ./start.sh --share again" ;;
    esac
  fi
  # Photos are uploaded to and downloaded from the object storage directly by the browser, so the URLs the
  # backend signs must be reachable from the friends' browsers too and cannot be the default localhost.
  export S3_ENDPOINT="http://$share_host:9000"
fi

# When a port is taken the backend fails to start and the frontend silently switches to another port, so it
# is better to say so clearly up front.
for port in "$backend_port" "$frontend_port"; do
  if lsof -nP -iTCP:"$port" -sTCP:LISTEN > /dev/null 2>&1; then
    die "port $port is already in use; another copy may be running. Find the process with: lsof -nP -iTCP:$port -sTCP:LISTEN"
  fi
done

# ---- Database and object storage ----

step "Starting the database and object storage"
docker compose up -d

step "Running database migrations"
# migrate depends on db's health check, so it waits until the database is ready before running.
docker compose run --rm --build migrate up

# ---- Backend ----

# scons first checks the third-party dependencies and installs the missing ones itself; on the first run this
# step takes ten-odd minutes.
if "$video"; then
  step "Building the backend (with the video module)"
  scons -C backend -Q video=1
else
  step "Building the backend"
  scons -C backend -Q
fi

# ---- Frontend ----

if [ ! -d frontend/node_modules ]; then
  step "Installing frontend dependencies"
  npm --prefix frontend install
fi

# ---- Sample data ----

if "$seed"; then
  step "Importing dive sites and guide posts"
  docker compose exec -T db psql -U divingmap -d divingmap -q -v ON_ERROR_STOP=1 < backend/db/seed.sql
  step "Importing photos"
  # A failed photo download (for example when offline) does not prevent the start; the missing photos are
  # added on the next start.
  python3 backend/scripts/seed_photos.py || echo "Some photos could not be imported. The app still works; the next start retries them."
fi

# ---- Start ----

# Login tokens are signed with this secret. It is stored in .env (ignored by git) so that users do not have
# to log in again after a restart.
if [ -z "${JWT_SECRET:-}" ] && [ -f .env ]; then
  JWT_SECRET="$(sed -n 's/^JWT_SECRET=//p' .env | head -n 1)"
fi
if [ -z "${JWT_SECRET:-}" ]; then
  JWT_SECRET="dev-$(openssl rand -hex 24)"
  echo "JWT_SECRET=$JWT_SECRET" >> .env
fi
export JWT_SECRET

step "Starting the backend"
"$server" &
backend_pid=$!
trap 'kill "$backend_pid" 2> /dev/null || true' EXIT

for _ in $(seq 1 60); do
  if curl --silent --fail --output /dev/null "http://localhost:$backend_port/api/health"; then
    break
  fi
  kill -0 "$backend_pid" 2> /dev/null || die "the backend failed to start; see its output above"
  sleep 0.5
done
curl --silent --fail --output /dev/null "http://localhost:$backend_port/api/health" \
  || die "the backend was not ready after 30 seconds"

frontend_args=(--port "$frontend_port" --strictPort)
if [ -n "$share_host" ]; then
  # By default only localhost is listened on; with --host all network interfaces are, so machines on the
  # Tailscale network and on the LAN can connect.
  frontend_args+=(--host)
  step "Starting the frontend (press Ctrl-C to quit)"
  echo "  You:     http://localhost:$frontend_port"
  echo "  Friends: http://$share_host:$frontend_port"
  echo "  NOTE: the database (5432) and object storage (9000) use development passwords and are reachable by anyone on the same network. Share only with people you trust."
else
  step "Starting the frontend: http://localhost:$frontend_port (press Ctrl-C to quit)"
fi
if "$open_browser" && command -v open > /dev/null; then
  # Wait until the frontend is listening before opening, so that the browser does not show "cannot connect"
  # first.
  (
    for _ in $(seq 1 60); do
      if curl --silent --output /dev/null "http://localhost:$frontend_port"; then
        open "http://localhost:$frontend_port"
        break
      fi
      sleep 0.5
    done
  ) &
fi
npm --prefix frontend run dev -- "${frontend_args[@]}"
