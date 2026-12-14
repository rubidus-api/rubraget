#!/bin/sh
# Stage release assets in dist/: .msi installer, standalone -win-x64.exe, manuals (if built), SHA256SUMS.
# Usage: sh scripts/dist.sh [version]
set -eu

root=$(cd "$(dirname "$0")/.." && pwd)
ver=${1:-$(tr -d ' \t\r\n' < "$root/VERSION")}
exe_name="rubraget-$ver-win-x64.exe"
msi_name="rubraget-$ver.msi"
dist="$root/dist"
stage="$dist/rubraget-$ver"

cd "$root"
if [ ! -x "$root/nob" ]; then
  cc nob.c -o nob
fi
./nob build -target windows

[ -f "$root/build/windows/rubraget.exe" ] || {
  echo "dist: missing build/windows/rubraget.exe" >&2
  exit 1
}

rubrapack_bin=${RUBRAPACK:-}
if [ -z "$rubrapack_bin" ]; then
  if command -v rubrapack >/dev/null 2>&1; then
    rubrapack_bin=$(command -v rubrapack)
  else
    rubrapack_bin=$(ls -1 "$root"/../rubrapack/dist/v*/rubrapack-*-linux-x86_64 2>/dev/null | sort -V | tail -n1 || true)
  fi
fi
[ -n "$rubrapack_bin" ] && [ -x "$rubrapack_bin" ] || {
  echo "dist: missing rubrapack executable (set RUBRAPACK or place ../rubrapack/dist/v*/rubrapack-*-linux-x86_64)" >&2
  exit 1
}

mkdir -p "$dist"
rm -rf "$stage"
rm -f "$dist"/rubraget-*.msi "$dist"/rubraget-*-win-x64.exe "$dist"/rubraget-manual-*.pdf "$dist/SHA256SUMS"

cp "$root/build/windows/rubraget.exe" "$dist/$exe_name"
if command -v x86_64-w64-mingw32-strip >/dev/null 2>&1; then
  x86_64-w64-mingw32-strip --strip-unneeded "$dist/$exe_name"
fi

mkdir -p "$stage"
cp "$dist/$exe_name" "$stage/rubraget.exe"
cp "$root/README.md" "$root/CHANGELOG.md" "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" "$stage/"

"$rubrapack_bin" build "$root/resources/distribution/rubraget.toml" \
  -o "$dist/$msi_name" \
  -D "VERSION=$ver" \
  -D "STAGE=../../dist/rubraget-$ver"
"$rubrapack_bin" lint "$dist/$msi_name"

rm -rf "$stage"

for lang in en ko; do
  pdf_src="$root/build/pages/download/rubraget-manual-$ver-$lang.pdf"
  if [ -s "$pdf_src" ]; then
    cp "$pdf_src" "$dist/"
  fi
done

(
  cd "$dist"
  files="$msi_name $exe_name"
  for lang in en ko; do
    pdf="rubraget-manual-$ver-$lang.pdf"
    if [ -s "$pdf" ]; then
      files="$files $pdf"
    fi
  done
  # shellcheck disable=SC2086
  sha256sum $files > SHA256SUMS
)

echo "dist: staged $dist ($msi_name + $exe_name)"
ls -lh "$dist"
