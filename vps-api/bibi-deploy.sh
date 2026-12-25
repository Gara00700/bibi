#!/bin/sh
# Installs a release bundle made by .github/workflows/release.yml (kept in docs/ci/):
#   vps-api/*.py, web/dist/, firmware.bin and build.txt.
# Order: a copy of the database, the API (rolled back if it does not come up
# healthy), the web app, then the firmware for the keychains.
#
# Install once, as root:
#   install -m 755 vps-api/bibi-deploy.sh /usr/local/sbin/bibi-deploy
#   echo 'deploy ALL=(root) NOPASSWD: /usr/local/sbin/bibi-deploy' > /etc/sudoers.d/bibi-deploy
# where "deploy" is BIBI_DEPLOY_USER of the workflow.
set -eu

bundle="$1"
api=/opt/bibi-api
web=/opt/bibi-source/web/dist
data=/var/lib/bibi-api
backups=/var/backups/bibi
stamp=$(date -u +%Y%m%dT%H%M%SZ)

work=$(mktemp -d)
trap 'rm -rf "$work"; rm -f "$bundle"' EXIT
tar -xzf "$bundle" -C "$work"
build=$(cat "$work/build.txt")
case "$build" in ''|*[!0-9]*) echo "Bad build number" >&2; exit 1 ;; esac

mkdir -p "$backups/$stamp"
if command -v sqlite3 >/dev/null; then
    sqlite3 "$data/accounts.sqlite3" ".backup '$backups/$stamp/accounts.sqlite3'"
else
    cp "$data/accounts.sqlite3" "$backups/$stamp/accounts.sqlite3"
fi
cp "$api"/*.py "$backups/$stamp/"

install -m 644 "$work"/vps-api/*.py "$api/"
systemctl restart bibi-api
healthy=0
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    sleep 1
    if curl -fsS http://127.0.0.1:8787/health >/dev/null; then healthy=1; break; fi
done
if [ "$healthy" != 1 ]; then
    echo "The new API did not come up; restoring the previous one" >&2
    cp "$backups/$stamp"/*.py "$api/"
    systemctl restart bibi-api
    exit 1
fi

mkdir -p "$web"
cp -r "$work"/web/dist/. "$web/"

cp "$work/firmware.bin" "$data/firmware-upload.bin"
chown bibi-api "$data/firmware-upload.bin"
sudo -u bibi-api python3 "$api/publish_firmware.py" "$data/firmware-upload.bin" "$build" --if-newer
rm -f "$data/firmware-upload.bin"
echo "Release of build $build installed (backup in $backups/$stamp)"
