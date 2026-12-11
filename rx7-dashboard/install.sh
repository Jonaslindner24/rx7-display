#!/bin/bash
# Installation auf dem Raspberry Pi (Raspberry Pi OS Bookworm):  sudo ./install.sh
set -e
[ "$(id -u)" = 0 ] || { echo "bitte mit sudo ausfuehren"; exit 1; }
apt-get install -y build-essential cmake pkg-config libgpiod-dev libsqlite3-dev i2c-tools wireless-tools
cmake -S . -B build -DMOCK_HARDWARE=OFF
cmake --build build -j2
mkdir -p /opt/rx7 /etc/rx7 /var/lib/rx7
install -m 755 build/rx7-dashboard build/import_places /opt/rx7/
[ -f /etc/rx7/rx7.conf ] || install -m 600 config/rx7.conf.example /etc/rx7/rx7.conf
install -m 644 systemd/rx7-dashboard.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable rx7-dashboard.service
echo
echo "Fertig. Jetzt noch:"
echo "  1. /boot/firmware/config.txt ergaenzen (siehe README) und rebooten"
echo "  2. /etc/rx7/rx7.conf anpassen (upload_url, upload_token, home_wifi, ...)"
echo "  3. Ortsdatenbank: wget https://download.geonames.org/export/dump/AT.zip && unzip AT.zip && /opt/rx7/import_places AT.txt /var/lib/rx7/places.db"
