#!/usr/bin/env bash
# Builds the two libraries the macOS build cannot take from Homebrew:
#  - Boost 1.84. Homebrew's Boost is newer and has dropped interfaces that
#    the code still uses.
#  - Berkeley DB 4.8 as a static library, the version the Windows and Linux
#    release builds use. Homebrew has only version 5 as a shared library.
# Usage: macos-libs.sh <directory to install into>
set -euo pipefail

prefix=$1
top=$(cd "$(dirname "$0")/../.." && pwd)
jobs=$(getconf _NPROCESSORS_ONLN)
work=$(mktemp -d)
mkdir -p "$prefix"

fetch() { # <file> <sha256> <url>...
  local file=$1 sum=$2 url
  shift 2
  for url in "$@"; do
    if curl -fsSL --retry 3 -o "$file" "$url"; then break; fi
  done
  if command -v sha256sum > /dev/null; then
    echo "$sum  $file" | sha256sum -c -
  else
    echo "$sum  $file" | shasum -a 256 -c -
  fi
}

cd "$work"
fetch boost.tar.bz2 cc4b893acf645c9d4b698e9a0f08ca8846aa5d6c68275c14c3e7949c24109454 \
  https://archives.boost.io/release/1.84.0/source/boost_1_84_0.tar.bz2
tar -xjf boost.tar.bz2
(
  cd boost_1_84_0
  ./bootstrap.sh --with-toolset=clang --with-libraries=filesystem,system,test --prefix="$prefix" > bootstrap.log 2>&1 || { cat bootstrap.log; exit 1; }
  ./b2 -d0 -j"$jobs" toolset=clang cxxstd=17 link=static variant=release threading=multi install
)

fetch db.tar.gz 12edc0df75bf9abd7f82f821795bcee50f42cb2e5f76a6a281b85732798364ef \
  https://download.oracle.com/berkeley-db/db-4.8.30.NC.tar.gz \
  https://bitcoincore.org/depends-sources/db-4.8.30.NC.tar.gz
tar -xzf db.tar.gz
(
  cd db-4.8.30.NC
  # The same preparation as depends/packages/bdb.mk.
  patch -p1 < "$top/depends/patches/bdb/clang_cxx_11.patch"
  cp -f "$top/depends/config.guess" "$top/depends/config.sub" dist
  build=()
  if [ "$(uname -s)-$(uname -m)" = Darwin-arm64 ]; then build=(--build=aarch64-apple-darwin); fi
  cd build_unix
  ../dist/configure "${build[@]}" --prefix="$prefix" --disable-shared --enable-cxx --disable-replication --with-pic \
    CFLAGS="-O2 -Wno-error=implicit-function-declaration -Wno-error=implicit-int" CXXFLAGS="-O2 -std=c++17" > configure.log 2>&1 \
    || { tail -n 40 configure.log; exit 1; }
  make -j"$jobs" libdb_cxx-4.8.a libdb-4.8.a > make.log 2>&1 || { tail -n 40 make.log; exit 1; }
  make install_lib install_include > install.log 2>&1 || { tail -n 40 install.log; exit 1; }
)

rm -rf "$work"
ls "$prefix/lib"