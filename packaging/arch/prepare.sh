#!/usr/bin/env bash
# Generate the release tarball and a standalone, checksum-pinned PKGBUILD.
set -euo pipefail
cd "$(dirname -- "${BASH_SOURCE[0]}")/../.."
ref=${1:-HEAD}
version=$(git show "$ref:CMakeLists.txt" | sed -nE 's/^project\(Klap VERSION ([0-9]+\.[0-9]+\.[0-9]+) .*/\1/p')
if [[ -z $version || ${GITHUB_REF_NAME:-v$version} != "v$version" ]]; then
    echo "Expected tag v$version matching the CMake project version" >&2
    exit 1
fi
mkdir dist
name="klap-$version"
git archive --format=tar --prefix="$name/" "$ref" -- \
    CMakeLists.txt LICENSE LICENSES README.md CONTRIBUTING.md \
    packaging protocols qml scripts src tests | gzip -n >"dist/$name.tar.gz"
checksum=$(sha256sum "dist/$name.tar.gz")
sed -e "s/@VERSION@/$version/g" -e "s/@SHA256@/${checksum%% *}/g" \
    packaging/arch/PKGBUILD.in >dist/PKGBUILD
