#!/usr/bin/env bash
set -euo pipefail

if [[ ${1:-} == --help ]]; then
    cat <<'EOF'
Usage: build-arch-package.sh [makepkg arguments...]

Build the current local source into an Arch/CachyOS package in dist/.
Source snapshots, compilation and staging live in /tmp and are removed on exit.
Run as a normal user. Arguments are passed to makepkg (for example -s or -si).
Use --verifysource to check the snapshot without compiling, or --allsource to
save a source package in dist/. CMAKE_BUILD_PARALLEL_LEVEL defaults to 2.
EOF
    exit 0
fi

if (( EUID == 0 )); then
    printf 'Run this script as a normal user; makepkg must not run as root.\n' >&2
    exit 1
fi

repo_root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
recipe="$repo_root/packaging/arch/PKGBUILD"
# Read only the literal project version; keep package and application versions aligned.
project_version=$(sed -nE 's/^project\(LyricLinux VERSION ([0-9.]+) LANGUAGES CXX\)$/\1/p' "$repo_root/CMakeLists.txt")
package_version=$(sed -n 's/^pkgver=//p' "$recipe")
if [[ -z $project_version || $project_version != "$package_version" ]]; then
    printf 'CMake project version and PKGBUILD pkgver must match.\n' >&2
    exit 1
fi
command -v makepkg >/dev/null || {
    printf 'makepkg is required; install base-devel on Arch/CachyOS.\n' >&2
    exit 1
}

work_dir=$(mktemp -d /tmp/lyric-linux-package.XXXXXXXX)
trap 'rm -rf -- "$work_dir"' EXIT
source_name="lyric-linux-$project_version"
# An explicit source allowlist avoids including task state, caches or dist/.
tar -czf "$work_dir/$source_name.tar.gz" \
    --transform="s,^,$source_name/," -C "$repo_root" \
    CMakeLists.txt cmake src qml resources licenses tests docs \
    LICENSE README.md README.zh-CN.md THIRD_PARTY.md .clang-format packaging scripts
source_checksum=$(sha256sum "$work_dir/$source_name.tar.gz")
source_checksum=${source_checksum%% *}
sed "s/@SOURCE_SHA256@/$source_checksum/" "$recipe" > "$work_dir/PKGBUILD"

mkdir -p "$repo_root/dist"
cd -- "$work_dir"
# Override user makepkg output directories so intermediate data stays in /tmp.
export BUILDDIR="$work_dir/build-area" SRCDEST="$work_dir"
export PKGDEST="$repo_root/dist" SRCPKGDEST="$repo_root/dist" LOGDEST="$work_dir"
export TMPDIR="$work_dir"
makepkg "$@"
printf '\nPackage output directory: %s/dist\n' "$repo_root"
