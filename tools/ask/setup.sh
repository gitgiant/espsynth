#!/bin/sh
# Ask Claude (ask.py) as a service on the VM. Run on the VM, as the user it runs for:
#   sh tools/ask/setup.sh        install or update it, and start it
#   sh tools/ask/setup.sh key    type in the API key, the page's password and the monthly limit (nothing is shown or logged)
# SYNTH=address and PORT=number change where it looks for the synth and where the page is.
set -e
cd "$(dirname "$0")/../.."
CONF=$HOME/.config/espsynth ENV=$HOME/.config/espsynth/ask.env UNIT=$HOME/.config/systemd/user/ask-claude.service
umask 077
mkdir -p "$CONF" "$(dirname "$UNIT")"
if [ "$1" = key ]; then
  trap 'stty echo 2>/dev/null' EXIT INT TERM
  stty -echo
  printf 'API key: '; read -r KEY; echo
  printf 'Password for the page, 8 characters or more: '; read -r PASS; echo
  stty echo
  printf 'Dollars a month at most [5]: '; read -r LIMIT
  [ -n "$KEY" ] && [ ${#PASS} -ge 8 ] || { echo "Nothing changed: the key is empty or the password is too short."; exit 1; }
  case "$KEY$PASS$LIMIT" in *[\"\\\ ]*) echo 'Nothing changed: no spaces, quotes or backslashes, please.'; exit 1 ;; esac
  printf 'ANTHROPIC_API_KEY="%s"\nASK_PASSWORD="%s"\nASK_LIMIT="%s"\n' "$KEY" "$PASS" "${LIMIT:-5}" > "$ENV.new"
  mv "$ENV.new" "$ENV"
elif [ ! -f "$ENV" ]; then   # a password nobody knows, until "key" is run
  printf 'ASK_PASSWORD="%s"\n' "$(head -c 24 /dev/urandom | base64 | tr -d '+/=')" > "$ENV"
fi
V=tools/out/ask-venv
[ -x $V/bin/python ] || python3 -m venv $V
$V/bin/pip install -q 'anthropic>=2.25,<3' 'websockets>=13'
cat > "$UNIT" <<EOF
[Unit]
Description=Ask Claude, sounds for the synth
[Service]
EnvironmentFile=$ENV
ExecStart="$PWD/$V/bin/python" "$PWD/tools/ask/ask.py" --synth ${SYNTH:-192.168.0.61} --port ${PORT:-8088}
Restart=on-failure
RestartSec=5
[Install]
WantedBy=default.target
EOF
systemctl --user daemon-reload
systemctl --user enable -q ask-claude
systemctl --user restart ask-claude
loginctl enable-linger 2>/dev/null || echo "It runs only while you are logged in to the VM (loginctl enable-linger was refused)."
sleep 2
systemctl --user is-active ask-claude
echo "The page: http://$(hostname -I | cut -d' ' -f1):${PORT:-8088}"
