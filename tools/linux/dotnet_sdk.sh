#!/bin/bash
# The .NET 10 SDK (tools/zaimport), as root: from the distribution where it has it (Ubuntu 24.04+), else from Ubuntu's
# own .NET backports PPA (22.04, the image the AppImage is built in).
set -euo pipefail
if command -v dotnet >/dev/null && dotnet --list-sdks | grep -q '^10\.'; then exit 0; fi
export DEBIAN_FRONTEND=noninteractive
apt-get update
if ! apt-cache show dotnet-sdk-10.0 >/dev/null 2>&1; then
    apt-get install -y --no-install-recommends software-properties-common gpg gpg-agent
    add-apt-repository -y ppa:dotnet/backports
    apt-get update
fi
apt-get install -y --no-install-recommends dotnet-sdk-10.0
