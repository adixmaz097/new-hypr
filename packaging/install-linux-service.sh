#!/usr/bin/env bash
set -euo pipefail

if [[ $EUID -ne 0 ]]; then
  echo "Run as root: sudo bash packaging/install-linux-service.sh"
  exit 1
fi

echo "[1/4] Building Mouse C++20 binary..."
make all

echo "[2/4] Creating mouse system user & directories..."
id -u mouse &>/dev/null || useradd --system --no-create-home --shell /usr/sbin/nologin mouse
mkdir -p /opt/mouse/web /var/lib/mouse
install -m 0755 mouse /opt/mouse/mouse
install -m 0644 web/index.html /opt/mouse/web/index.html
chown -R mouse:mouse /opt/mouse /var/lib/mouse

echo "[3/4] Installing systemd unit..."
install -m 0644 packaging/mouse.service /etc/systemd/system/mouse.service
systemctl daemon-reload
systemctl enable --now mouse.service

echo "[4/4] Mouse Search Engine service is LIVE on http://localhost:8080"
systemctl status mouse.service --no-pager
