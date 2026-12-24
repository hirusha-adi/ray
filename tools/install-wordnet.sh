#!/usr/bin/env bash
# Optional English definitions from Princeton WordNet 3.1.
# License: https://wordnet.princeton.edu/license-and-commercial-use
# Checksum: https://www.freshports.org/textproc/wordnet/
set -euo pipefail
umask 077

url=https://wordnetcode.princeton.edu/wn3.1.dict.tar.gz
sha256=3f7d8be8ef6ecc7167d39b10d66954ec734280b5bdcd57f7d9eafe429d11c22a
base="${XDG_DATA_HOME:-$HOME/.local/share}/ray"
dest="$base/wordnet"

if [[ -e "$dest" || -L "$dest" ]]; then
    printf 'Leaving existing WordNet path unchanged at %s\n' "$dest" >&2
    exit 1
fi

# Stage on the same filesystem so an interrupted download cannot leave a
# partially installed dictionary visible to Ray.
mkdir -p -- "$base"
stage=$(mktemp -d -- "$base/.wordnet-install.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
trap 'exit 1' HUP INT TERM

printf 'Downloading Princeton WordNet 3.1 from %s\n' "$url"
curl --disable --fail --location --silent --show-error --proto '=https' \
    --connect-timeout 15 --max-time 300 --retry 2 --output "$stage/wordnet.tar.gz" "$url"
(
    cd -- "$stage"
    printf '%s  wordnet.tar.gz\n' "$sha256" | sha256sum --check -
    mkdir dict
    tar --no-same-owner --no-same-permissions --strip-components=1 \
        -C dict -xzf wordnet.tar.gz dict/{index,data}.{noun,verb,adj,adv}
    # The full WordNet 3.1 license is embedded in each index and data file.
    head -n 29 dict/index.noun | sed -E 's/^ *[0-9]+ //' > dict/LICENSE
)

# Also refuse to replace a destination created while the download was running.
mv --no-target-directory --update=none-fail -- "$stage/dict" "$dest"
printf 'Installed WordNet definitions and license in %s\n' "$dest"
