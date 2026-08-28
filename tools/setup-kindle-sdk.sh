#!/bin/bash
# Wrapper around kindle-sdk/gen-sdk.sh that injects the project's local
# toolchain path. Keeps the upstream script untouched so we can `git pull`
# inside kindle-sdk/ to grab updates without merge conflicts.
#
# Usage:
#   tools/setup-kindle-sdk.sh <platform>
#
# Example:
#   tools/setup-kindle-sdk.sh kindlepw2
#
# Env override (rarely needed):
#   KINDLE_TOOLCHAIN_DIR=/some/where   toolchain root containing <tc_target>/
#   KINDLE_SDK_DIR=kindle-sdk         directory with the upstream gen-sdk.sh

set -euo pipefail

PLATFORM="${1:-}"

if [[ -z "$PLATFORM" ]]; then
    echo "usage: $0 <platform>" >&2
    echo "platforms: kindle, kindle5, kindlehf, kindlepw2" >&2
    exit 1
fi

# Layout: <repo>/tools/setup-kindle-sdk.sh
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

SDK_DIR="${KINDLE_SDK_DIR:-$REPO_ROOT/kindle-sdk}"
GEN_SDK="$SDK_DIR/gen-sdk.sh"

if [[ ! -x "$GEN_SDK" ]]; then
    echo "[!] $GEN_SDK not found or not executable." >&2
    echo "    Clone the SDK: git clone https://github.com/KindleModding/kindle-sdk.git $SDK_DIR" >&2
    exit 1
fi

# Map our public Kindle target name to the koxtoolchain's toolchain triple
# (this is the directory name koxtoolchain extracts under .toolchains/<tc_target>/).
case "$PLATFORM" in
    kindle)    TC_TARGET="arm-kindle-linux-gnueabi"        ;;
    kindle5)   TC_TARGET="arm-kindle5-linux-gnueabi"       ;;
    kindlehf)  TC_TARGET="arm-kindlehf-linux-gnueabihf"    ;;
    kindlepw2) TC_TARGET="arm-kindlepw2-linux-gnueabi"     ;;
    *)
        echo "[!] Unknown platform: $PLATFORM" >&2
        echo "    Supported: kindle, kindle5, kindlehf, kindlepw2" >&2
        exit 1
        ;;
esac

TOOLCHAIN_DIR="${KINDLE_TOOLCHAIN_DIR:-$REPO_ROOT/.toolchains/$PLATFORM}"
# koxtoolchain tarballs have an OUTER arm-<target>/ wrapper that holds
# host-headers (used by gen-sdk.sh to build KindleTool). The TARGET
# toolchain (with sysroot) lives one level deeper:
#   .toolchains/<t>/arm-<t>/            (host: bin/, include/, lib/, share/)
#   .toolchains/<t>/arm-<t>/arm-<t>/    (target: bin/, sysroot/, lib/, ...)
# gen-sdk.sh computes sysroot = tc_dir/<tc_target>/sysroot (gen-sdk.sh:18),
# so to land on the real target sysroot we pass the OUTER arm-<target>/
# as tc_dir, and tc_target = arm-<target>-linux-gnueabi.
KOX_OUTER_DIR="$TOOLCHAIN_DIR/$TC_TARGET"
KOX_INNER_DIR="$KOX_OUTER_DIR/$TC_TARGET"

if [[ ! -d "$KOX_INNER_DIR/sysroot" ]]; then
    echo "[!] Target sysroot not found at $KOX_INNER_DIR/sysroot" >&2
    echo "    Run: make download-toolchain KINDLE_TARGET=$PLATFORM" >&2
    exit 1
fi

# gen-sdk.sh accepts the toolchain dir as its 2nd positional arg and uses
# it directly (no $HOME/x-tools fallback). See kindle-sdk/gen-sdk.sh:254.
echo "[*] Toolchain root: $KOX_OUTER_DIR"
echo "[*] Target sysroot: $KOX_INNER_DIR/sysroot"
echo "[*] SDK:            $GEN_SDK"
echo
exec "$GEN_SDK" "$PLATFORM" "$KOX_OUTER_DIR"
