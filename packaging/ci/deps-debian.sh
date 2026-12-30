#!/bin/sh
# Build requirements on Debian 13 and later (run as root). Debian does not ship
# .NET 10, so Microsoft's package repository is added first.
set -eu
export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends ca-certificates wget
. /etc/os-release
wget -q "https://packages.microsoft.com/config/debian/$VERSION_ID/packages-microsoft-prod.deb" -O /tmp/microsoft.deb
dpkg -i /tmp/microsoft.deb
rm /tmp/microsoft.deb
exec "$(dirname "$0")/deps-ubuntu.sh"
