#!/bin/bash
# Builds eschaton_server for Rocky Linux 9, any release of it (and anything else with glibc 2.34
# or newer), from any Fedora toolbox with clang and cmake:
#
#   cmake/build_server_rocky9.sh        writes build/server-rocky9/eschaton-server-rocky9.zip
#
# It compiles against Rocky's own headers and libraries (a sysroot, downloaded once and checked
# against Rocky's signing key), so nothing newer than what that system has can get in. A plain
# build here can't promise that: Fedora's static libstdc++ needs glibc 2.38, and the server then
# doesn't start. They are the first release's, 9.0: with an updated Rocky 9's, the server needs
# _dl_find_object, which only later releases' glibc has. Nothing is installed, and nothing is
# written outside build/.
set -euo pipefail

cd "$(dirname "$0")/.."
src=$PWD
out=$src/build/server-rocky9
root=$out/sysroot
mirror=https://dl.rockylinux.org/vault/rocky/9.0            # an archive: these never change
key_url=https://dl.rockylinux.org/pub/rocky/RPM-GPG-KEY-Rocky-9
key_fingerprint=21CB256AE16FC54C6E652949702D426D350D275D    # Rocky Enterprise Software Foundation, release 9

if [ ! -e "$root/.complete" ]; then
    rm -rf "$root" "$out/rpm"
    mkdir -p "$root" "$out/rpm/db"
    cd "$out/rpm"
    repos=()
    for r in BaseOS AppStream CRB; do repos+=("--repofrompath=rocky9-$r,$mirror/$r/x86_64/os/"); done
    dnf "${repos[@]}" --repo='rocky9-*' --setopt=cachedir="$out/rpm/cache" download --arch x86_64 \
        glibc glibc-devel glibc-headers kernel-headers gcc libgcc libstdc++-devel libstdc++-static

    curl -fsS -o key "$key_url"
    gpg --show-keys --with-colons key | grep -q "^fpr:*$key_fingerprint:" || { echo "not Rocky 9's signing key"; exit 1; }
    rpmkeys --dbpath "$PWD/db" --import key
    rpmkeys --dbpath "$PWD/db" --define '_pkgverify_level signature' --checksig ./*.rpm

    mkdir -p "$root/usr/lib64" "$root/usr/lib"
    ln -s usr/lib64 "$root/lib64"
    ln -s usr/lib "$root/lib"
    for r in "$PWD"/*.rpm; do (cd "$root" && rpm2cpio "$r" | cpio -idmu --quiet); done
    touch "$root/.complete"
    cd "$src"
fi

cmake -S . -B "$out/cmake" -DESCHATON_SERVER_ONLY=ON -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE="$src/cmake/toolchain-clang.cmake" -DCMAKE_SYSROOT="$root" >"$out/configure.log"
cmake --build "$out/cmake" --parallel 4 --target eschaton_server net_check

# It must run on Rocky 9.0's glibc, and need nothing else.
exe=$out/cmake/eschaton_server
rocky=("$root/lib64/ld-linux-x86-64.so.2" --library-path "$root/lib64")
if readelf -d "$exe" | grep NEEDED | grep -vE '\[(libc|libm)\.so\.6\]|\[ld-linux-x86-64\.so\.2\]'; then
    echo "the server needs more than glibc"; exit 1
fi
"${rocky[@]}" "$exe" --help 2>/dev/null
"${rocky[@]}" "$out/cmake/net_check" | tail -1

commit=$(git rev-parse --short HEAD)
[ -z "$(git status --porcelain src/net src/server_main.cpp)" ] || commit="$commit with changes"
version=$(sed -n 's/.*k_protocol_version = \([0-9]*\);.*/\1/p' src/net/protocol.h)
pkg=$out/eschaton-server
rm -rf "$pkg" "$out/eschaton-server-rocky9.zip"
mkdir -p "$pkg"
strip -o "$pkg/eschaton_server" "$exe"
cat >"$pkg/README.txt" <<TXT
Eschaton dedicated server (headless)
Network protocol $version, built from commit $commit. Players need a game with the
same protocol; any other is refused with "protocol version mismatch".
Built against Rocky Linux 9.0: runs on any release of 9, and needs nothing but glibc (2.34 or newer).

  ./eschaton_server [--port N]     default UDP 47210
  Prints an invite code on start (new each run).

Firewall:
  sudo firewall-cmd --permanent --add-port=47210/udp && sudo firewall-cmd --reload
Clients:
  eschaton --connect <host>[:port] <invite>
TXT
cd "$out"
cmake -E tar cf eschaton-server-rocky9.zip --format=zip eschaton-server
echo "$out/eschaton-server-rocky9.zip"
