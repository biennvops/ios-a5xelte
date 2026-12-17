#!/bin/bash
# Install TrollStore + opa334 ldid onto a live hero2lte iOS 16 device over SSH,
# without rebuilding or reflashing the 20 GiB HFSX root image.
#
#   bash tools/hero2lte-install-trollstore.sh [USER@HOST]
#
# Env overrides:
#   SSH_KEY        default ~/.ssh/id_iphone (if present)
#   TROLLSTORE_URL default TrollStore 2.1.1 release tar
#   LDID_URL       default opa334 ldid v2.1.5-procursus7-new
#   LDID_VERSION   default v2.1.5-procursus7-new
set -euo pipefail

HERE=$(cd "$(dirname "$0")" && pwd)
TARGET="${1:-root@192.168.7.2}"
TS_URL="${TROLLSTORE_URL:-https://github.com/opa334/TrollStore/releases/download/2.1.1/TrollStore.tar}"
LDID_URL="${LDID_URL:-https://github.com/opa334/ldid/releases/download/v2.1.5-procursus7-new/ldid}"
LDID_VER="${LDID_VERSION:-v2.1.5-procursus7-new}"

SSH_OPTS=(-o ConnectTimeout=5)
SCP_OPTS=(-O -q -o ConnectTimeout=5)
if [[ -n "${SSH_KEY:-}" ]]; then
  SSH_OPTS+=(-i "$SSH_KEY")
  SCP_OPTS+=(-i "$SSH_KEY")
elif [[ -f "$HOME/.ssh/id_iphone" ]]; then
  SSH_OPTS+=(-i "$HOME/.ssh/id_iphone")
  SCP_OPTS+=(-i "$HOME/.ssh/id_iphone")
fi

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

echo "1. Fetching TrollStore.tar + ldid ..."
curl -sfL "$TS_URL" -o "$WORK/TrollStore.tar"
curl -sfL "$LDID_URL" -o "$WORK/ldid"

echo "2. Validating plain arm64 Mach-O slices ..."
python3 "$HERE/install-app-to-root.py" --validate-only "$WORK/TrollStore.tar" --ldid "$WORK/ldid"

mkdir -p "$WORK/ext"
tar -xf "$WORK/TrollStore.tar" -C "$WORK/ext"
test -f "$WORK/ext/TrollStore.app/trollstorehelper"

echo "3. Uploading to $TARGET:/private/var/herolte/trollstore/ ..."
ssh "${SSH_OPTS[@]}" "$TARGET" "mkdir -p /private/var/herolte/trollstore"
scp "${SCP_OPTS[@]}" "$WORK/TrollStore.tar" "$TARGET:/private/var/herolte/trollstore/TrollStore.tar"
scp "${SCP_OPTS[@]}" "$WORK/ext/TrollStore.app/trollstorehelper" "$TARGET:/private/var/herolte/trollstore/trollstorehelper"
scp "${SCP_OPTS[@]}" "$WORK/ldid" "$TARGET:/private/var/herolte/trollstore/ldid"

echo "4. Registering TrollStore MCM container & installing ldid ..."
ssh "${SSH_OPTS[@]}" "$TARGET" "set -e
chmod 0755 /private/var/herolte/trollstore/trollstorehelper /private/var/herolte/trollstore/ldid
echo '$LDID_VER' > /private/var/herolte/trollstore/ldid.version
/private/var/herolte/trollstore/trollstorehelper install-trollstore /private/var/herolte/trollstore/TrollStore.tar
/private/var/herolte/trollstore/trollstorehelper install-ldid /private/var/herolte/trollstore/ldid '$LDID_VER'
touch /private/var/herolte/trollstore/.installed
ls -la /private/var/containers/Bundle/Application/*/TrollStore.app/ 2>&1 || true"
echo "Done! TrollStore + ldid installed on $TARGET."
