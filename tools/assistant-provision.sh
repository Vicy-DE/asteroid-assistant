#!/bin/sh
# Optional: write API keys into secrets.conf on the watch over SSH.
# The watch's own "Set up from phone" page does the same without a computer.
# The keys travel only through ssh's stdin: never on a command line, never
# through "adb shell" (it echoes its input).
# Usage: tools/assistant-provision.sh [ssh-host]      (default: hoki)
set -eu
HOST=${1:-hoki}
D=/home/ceres/.config/asteroid-assistant

ask() {
    printf '%s' "$1" >&2
    stty -echo 2>/dev/null || true
    IFS= read -r value || value=
    stty echo 2>/dev/null || true
    printf '\n' >&2
    printf '%s' "$value"
}

A=$(ask 'Claude API key (empty: keep the current one): ')
O=$(ask 'OpenAI API key (empty: keep the current one): ')
S=$(ask 'Key for a custom speech-to-text server (empty: keep): ')
if [ -z "$A$O$S" ]; then
    echo "Nothing to change." >&2
    exit 0
fi

{
    [ -z "$A" ] || printf 'anthropic_key=%s\n' "$A"
    [ -z "$O" ] || printf 'openai_key=%s\n' "$O"
    [ -z "$S" ] || printf 'stt_key=%s\n' "$S"
} | ssh "$HOST" "set -e; umask 077; D=$D
install -d -o ceres -g ceres -m 700 \$D
cat > \$D/.secrets.in
f=\$D/secrets.conf
{
    echo '# Ask API keys. Keep this file private (mode 0600).'
    echo '[keys]'
    if [ -f \$f ]; then
        grep '=' \$f | while IFS= read -r line; do
            grep -q \"^\${line%%=*}=\" \$D/.secrets.in || printf '%s\n' \"\$line\"
        done
    fi
    cat \$D/.secrets.in
} > \$D/.secrets.new
rm -f \$D/.secrets.in
chown ceres:ceres \$D/.secrets.new
chmod 600 \$D/.secrets.new
mv \$D/.secrets.new \$f
echo 'secrets.conf updated on the watch.'"
