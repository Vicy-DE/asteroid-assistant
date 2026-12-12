#!/bin/sh
# Optional: "Continue with ChatGPT" in the browser of this computer, for
# watches without the on-watch sign-in page. Needs SSH access to the watch.
#
# The watch runs the whole sign-in itself (PKCE, state, nonce, the loopback
# listener on its own 127.0.0.1 and the token exchange) and keeps the tokens.
# This script only forwards a local port to the watch's loopback port over
# SSH and opens the sign-in address, so the browser's redirect to
# http://127.0.0.1:PORT/auth/callback reaches the watch.
#
# Usage: tools/assistant-signin-chatgpt.sh [ssh-host] [port]   (default: hoki 1455)
set -eu
HOST=${1:-hoki}
PORT=${2:-1455}
DIR=$(mktemp -d)
FIFO=$DIR/out
mkfifo "$FIFO"
trap 'rm -rf "$DIR"' EXIT

echo "Starting the sign-in on the watch ($HOST)..."
ssh -o ExitOnForwardFailure=yes -L "$PORT:127.0.0.1:$PORT" "$HOST" \
    "su ceres -c 'XDG_RUNTIME_DIR=/run/user/1000 asteroid-assistant-cli chatgpt-signin --port $PORT'" > "$FIFO" &
PID=$!

status=1
while IFS= read -r line; do
    case "$line" in
    "PORT "*)
        if [ "${line#PORT }" != "$PORT" ]; then
            echo "Port $PORT is busy on the watch; run again with another port." >&2
            kill "$PID" 2>/dev/null || true
        fi
        ;;
    "URL "*)
        url=${line#URL }
        echo "Opening \"Continue with ChatGPT\" in your browser."
        if ! xdg-open "$url" >/dev/null 2>&1; then
            echo "Open this address in a browser on this computer:"
            echo "$url"
        fi
        ;;
    SIGNED_IN*)
        echo "${line#SIGNED_IN }"
        status=0
        ;;
    esac
done < "$FIFO"
wait "$PID" || true
exit $status
