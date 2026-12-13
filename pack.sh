#!/bin/sh
# Build the release archive: pack.sh REPO_DIR OUT.lha (needs lha at /opt/homebrew/bin/lha)
set -eu
REPO=$1; OUT=$2
case $OUT in /*) ;; *) OUT=$PWD/$OUT;; esac
LHA=/opt/homebrew/bin/lha
cd "$REPO"
nice -n 19 make SuperType
ST=$(mktemp -d)
trap 'rm -rf "$ST"' EXIT
D=$ST/SuperType; mkdir "$D"
cp SuperType README.md CHANGELOG.md LICENSE "$D/"
rm -f "$OUT"
# header level 2, lh5, as HappyCursor's pack.sh
(cd "$ST" && "$LHA" -ao52 "$OUT" SuperType) >/dev/null
L=$("$LHA" l "$OUT"); echo "$L"
for f in SuperType README.md CHANGELOG.md LICENSE; do
  echo "$L" | grep -q " SuperType/$f" || { echo "MISSING: $f" >&2; exit 1; }
done
echo "pack OK: $OUT"
