#!/bin/bash
# Preuzima jezgro i bazu iz repozitorijuma Jezičara: ./sync.sh /putanja/do/jezicar
# Kopira se samo ono što dodatku treba; core/ se ovde ne menja ručno.
set -euo pipefail
src=$(realpath "${1:?Upotreba: sync.sh /putanja/do/jezicar}")
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
core="$src/crates/jezicar-core"
[[ -f $core/src/lib.rs && -f $core/data/leksika.lex ]] || { echo "Nema jezgra Jezičara u $src" >&2; exit 1; }
version=$(sed -n 's/^version = "\([0-9.]*\)"$/\1/p' "$src/Cargo.toml" | head -1)
[[ -n $version ]] || { echo "Nije pronađena verzija Jezičara" >&2; exit 1; }

tmp=$(mktemp -d "$here/.core.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
cp -r "$core/src" "$core/data" "$core/Cargo.toml" "$tmp/"
chmod 755 "$tmp"
[[ ! -f $src/LICENSE ]] || cp "$src/LICENSE" "$here/LICENSE"
rm -rf "$here/core"
mv "$tmp" "$here/core"
sed -i "s/^version = \".*\"$/version = \"$version\"/" "$here/Cargo.toml"
cargo update --quiet --workspace --offline --manifest-path "$here/Cargo.toml" 2>/dev/null \
    || cargo update --quiet --workspace --manifest-path "$here/Cargo.toml"
echo "Jezičar $version preuzet."
