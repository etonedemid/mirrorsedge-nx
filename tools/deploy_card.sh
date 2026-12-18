#!/usr/bin/env bash
# mirrorsedge-nx: build the current NRO, deploy it to the SD card, verify it, and refresh test-builds/.
#   bash tools/deploy_card.sh [build number]     build + deploy (build number goes into test-builds/)
#   bash tools/deploy_card.sh [build number] --no-build    deploy the NRO that is already built
# Card I/O goes through kio (kioclient): the only path that handles the ~100 MB NRO reliably
# (mtp-sendfile loses the parent folder, nxdbg get refuses files over its size limit, and
# sphaira's FTP server is often not listening). kio refuses overwrites, so the new file goes
# under a temporary name and is moved into place; the old one is moved to /tmp/opencode.
set -euo pipefail
ROOT=/home/etonedemid/Projects/mirrors-nx
APP=$ROOT/mirrorsedge-nx
BUILD_DIR=$APP/app/out/switch-pgo-use
NRO=$BUILD_DIR/renut.nro
MTPBASE="mtp:/Nintendo Switch/SD Card/switch/mirrorsedge-nx"
TMPNAME="$MTPBASE/mirrorsedge-nx-new.nro"
OLDSTASH=/tmp/opencode
BUILD=1
NUM=""
for a in "$@"; do
  case "$a" in
    --no-build) BUILD=0 ;;
    *) NUM="$a" ;;
  esac
done

if [ "$BUILD" = 1 ]; then
  echo "building $BUILD_DIR ..."
  cmake --build "$BUILD_DIR" -j 12 > "$ROOT/console-logs/build_deploy.log" 2>&1 \
    || { echo "build failed: $ROOT/console-logs/build_deploy.log"; exit 1; }
fi
[ -f "$NRO" ] || { echo "no NRO at $NRO"; exit 1; }
SHA=$(sha1sum "$NRO" | cut -d' ' -f1)
SIZE=$(stat -c %s "$NRO")
echo "NRO: $SIZE bytes, sha1 $SHA"

mkdir -p "$OLDSTASH"
# kio must be up for the moves; it starts on demand, but give it a moment after a kill.
kioclient ls "$MTPBASE/" >/dev/null 2>&1 || { echo "cannot list $MTPBASE"; exit 1; }

echo "uploading as mirrorsedge-nx-new.nro ..."
kioclient cp "$NRO" "$TMPNAME"
kioclient move "$MTPBASE/mirrorsedge-nx.nro" "$OLDSTASH/old-$SHA.nro" 2>/dev/null || true
kioclient move "$TMPNAME" "$MTPBASE/mirrorsedge-nx.nro"
kioclient ls "$MTPBASE/" | grep -q "mirrorsedge-nx.nro" || { echo "deploy not visible on the card"; exit 1; }

# Verify: read the card's copy back through kio and compare the sha1.
echo "verifying (reading the card's copy back) ..."
VERIFY=$OLDSTASH/verify-$SHA.nro
kioclient cp "$MTPBASE/mirrorsedge-nx.nro" "$VERIFY"
VSHA=$(sha1sum "$VERIFY" | cut -d' ' -f1)
rm -f "$VERIFY"
[ "$VSHA" = "$SHA" ] || { echo "sha1 differs after upload: card $VSHA, local $SHA"; exit 1; }
echo "verified: sha1 $SHA"

# test-builds: only the current build stays.
if [ -n "$NUM" ]; then
  DIR=$ROOT/test-builds/G-build"$NUM"
  rm -rf "$DIR"
  mkdir -p "$DIR"
  cp "$NRO" "$DIR/mirrorsedge-nx.nro"
  cp "$ROOT/sd/switch/mirrorsedge-nx/mirrorsedge.toml" "$DIR/mirrorsedge.toml" 2>/dev/null || true
  echo "$NUM" > "$DIR/game_build.txt"
  echo "test-builds/G-build$NUM updated"
fi
echo "done"