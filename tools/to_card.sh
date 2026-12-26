#!/bin/sh
# Copies a folder's contents into /samples on the synth's SD card in a reader (the fast way; over Wi-Fi: card_get.py put).
#     sh tools/to_card.sh copy FOLDER CARD      CARD: where it is mounted, /Volumes/NAME on a Mac
#     sh tools/to_card.sh check FOLDER CARD     compares every byte; take the card out and in again first
# What is on the card is never replaced or deleted. Copying again goes on where it stopped.
set -u
[ $# = 3 ] && [ -d "$2" ] || { sed -n 2,5p "$0"; exit 2; }
from=$(cd "$2" && pwd) to="$(cd "$3" 2>/dev/null && pwd)/samples"
[ -d "$to/Retro Drums" ] || { echo "$3 is not the synth's card: no samples/Retro Drums"; exit 2; }
cd "$from" || exit 2
list=$(mktemp) || exit 2
trap 'rm -f "$list"' EXIT
find . -type f ! -name '.*' | sort > "$list"
new=0 there=0 bad=0
if [ "$1" = copy ]; then
  need=$(du -sk . | cut -f1) free=$(df -Pk "$to" | awk 'NR==2 {print $4}')
  [ "$free" -gt "$((need + 100000))" ] || { echo "not enough room: $free KB free, $need KB wanted"; exit 1; }
  while IFS= read -r f; do
    d="$to/${f#./}"
    if [ -e "$d" ]; then there=$((there + 1)); continue; fi
    mkdir -p "$(dirname "$d")" && cat "$f" > "$d.part" && mv "$d.part" "$d" || { echo "failed: $f"; rm -f "$d.part"; bad=$((bad + 1)); break; }
    new=$((new + 1))
  done < "$list"
  sync
  echo "$new copied, $there already there, $bad failed, of $(wc -l < "$list")"
elif [ "$1" = check ]; then
  while IFS= read -r f; do
    if cmp -s "$f" "$to/${f#./}"; then there=$((there + 1)); else echo "missing or different: $f"; bad=$((bad + 1)); fi
  done < "$list"
  echo "$there identical, $bad not, of $(wc -l < "$list")"
else sed -n 2,5p "$0"; exit 2; fi
[ "$bad" = 0 ]
