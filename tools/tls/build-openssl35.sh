#!/usr/bin/env bash
# PRIVATE CI: isolated container only; changes its installed SDK libraries.
set -euo pipefail
trap 'echo "Build failed at line $LINENO: $BASH_COMMAND" >&2' ERR
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$ROOT"
export VITASDK=/usr/local/vitasdk
export PATH="$VITASDK/bin:$PATH"
SDK="$VITASDK/arm-vita-eabi"
export PKG_CONFIG_PATH="$SDK/lib/pkgconfig"
JOBS="${JOBS:-4}"
test "$(git -C openssl-src rev-parse HEAD)" = 938b2b47eb2a7c2d12fd0f23aa14b560249883ca
test "$(git -C curl-src rev-parse HEAD)" = 400fffa90f30c7a2dc762fa33009d24851bd2016
test "$(git -C libarchive-src rev-parse HEAD)" = 03036ffa409a2aa1c5bbad35be2202641a040fda
test "$(git -C paf-reference rev-parse HEAD)" = a7625b4d1a9b4ae553ec1eb530f3d1d0e5ee55d8
# Deliberately fail rather than silently fall back to the incompatible 1.1.1.
git -C openssl-src apply --check "$ROOT/tools/tls/openssl-3.5.10-vita.patch"
git -C openssl-src apply "$ROOT/tools/tls/openssl-3.5.10-vita.patch"
(
  cd openssl-src
  ./Configure vita-cross --prefix="$SDK" --libdir=lib \
    --openssldir="$SDK/ssl" --with-rand-seed=getrandom \
    no-asm no-pic no-shared no-pinshared no-dso no-module no-apps no-tests \
    no-ui-console no-async no-dgram no-quic no-egd no-secure-memory no-thread-pool
  make -j"$JOBS" build_libs
  # This is a disposable CI container. Do not use this script on a shared SDK.
  rm -rf "$SDK/include/openssl"
  rm -f "$SDK/lib/libssl.a" "$SDK/lib/libcrypto.a" \
    "$SDK/lib/pkgconfig/openssl.pc" "$SDK/lib/pkgconfig/libssl.pc" "$SDK/lib/pkgconfig/libcrypto.pc"
  make install_sw
)
test "$(pkg-config --modversion openssl)" = 3.5.10
arm-vita-eabi-nm "$SDK/lib/libcrypto.a" > /tmp/vud-openssl-symbols.txt
grep -F 'U sceKernelGetRandomNumber' /tmp/vud-openssl-symbols.txt
# Rebuild the exact curl version used by the original binary (backend ABI changed).
cmake -S curl-src -B build-curl \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DCMAKE_INSTALL_PREFIX="$SDK" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_CURL_EXE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
  -DENABLE_IPV6=OFF -DCURL_DISABLE_SOCKETPAIR=ON -DHAVE_FCNTL_O_NONBLOCK=OFF \
  -DENABLE_THREADED_RESOLVER=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF \
  -DENABLE_CURL_MANUAL=OFF -DCURL_CA_BUNDLE="vs0:data/external/cert/CA_LIST.cer" \
  -DCURL_USE_LIBPSL=OFF -DCURL_USE_OPENSSL=ON -DOPENSSL_ROOT_DIR="$SDK" \
  -DOPENSSL_USE_STATIC_LIBS=TRUE -DCMAKE_REQUIRED_FLAGS=-pthread
sed -i '/HAVE_PIPE2/d' build-curl/lib/curl_config.h
cmake --build build-curl -j"$JOBS"
rm -f "$SDK/lib/libcurl.a" "$SDK/lib/pkgconfig/libcurl.pc"
cmake --install build-curl
# The pinned curl-8_17_0 Git tag keeps -DEV until release tarball packaging.
curl_version="$(pkg-config --modversion libcurl)"
echo "Vita curl: $curl_version"
case "$curl_version" in 8.17.0-DEV|8.17.0) ;; *) exit 1 ;; esac
# Rebuild libarchive against the same new TLS/crypto library, preserving LZMA.
pkg-config --exists liblzma || vdpm install xz
sed -i 's/defined(__BORLANDC__)$/defined(__BORLANDC__) || defined(__vita__)/' libarchive-src/libarchive/archive_write_set_format_iso9660.c
cmake -S libarchive-src -B build-archive -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$VITASDK/share/vita.toolchain.cmake" \
  -DCMAKE_INSTALL_PREFIX="$ROOT/archive-vita" -DCMAKE_INSTALL_LIBDIR=lib \
  -DBUILD_SHARED_LIBS=OFF -DENABLE_LZMA=ON -DENABLE_ACL=OFF -DENABLE_CAT=OFF \
  -DENABLE_CPIO=OFF -DENABLE_LIBXML2=OFF -DENABLE_TAR=OFF -DENABLE_TEST=OFF \
  -DENABLE_UNZIP=OFF -DENABLE_INSTALL=ON -DOPENSSL_ROOT_DIR="$SDK" \
  -DOPENSSL_USE_STATIC_LIBS=TRUE \
  -DCMAKE_C_FLAGS="-std=gnu11 -Wno-error=implicit-function-declaration -Wno-error=int-conversion -Wno-error=incompatible-pointer-types"
cmake --build build-archive -j"$JOBS"
cmake --install build-archive
arm-vita-eabi-nm "$ROOT/archive-vita/lib/libarchive.a" > /tmp/vud-archive-symbols.txt
grep ' U lzma_code' /tmp/vud-archive-symbols.txt
export PKG_CONFIG_PATH="$ROOT/archive-vita/lib/pkgconfig:$PKG_CONFIG_PATH"
# Check the target headers and link all crypto components. This is not a device runtime test.
# Vita GCC injects pthread through -pthread. Keep only the explicit -lpthread
# used by the application so the SDK startup objects are linked once.
probe_flags="$(pkg-config --cflags libcurl libarchive openssl)"
probe_libs="$(pkg-config --static --libs libcurl libarchive openssl)"
probe_args=()
for arg in $probe_flags $probe_libs; do
  case "$arg" in -pthread|-lpthread) continue ;; esac
  probe_args+=("$arg")
done
arm-vita-eabi-gcc -std=gnu11 -Werror -Wl,-q \
  "$ROOT/tools/tls/link_probe.c" \
  -Wl,--start-group "${probe_args[@]}" \
  -lSceLibKernel_stub -lSceKernelThreadMgr_stub -lSceRtc_stub -lSceNet_stub -lSceNetCtl_stub -lpthread -lm -lc -Wl,--end-group \
  -o /tmp/vud-tls-link-probe.elf
cmake -S experimental/scepaf -B build-paf -DPAF_REFERENCE="$ROOT/paf-reference" \
  -DCMAKE_BUILD_TYPE=Release -DVUD_OPENSSL3_LICENSE="$ROOT/openssl-src/LICENSE.txt" \
  -DVUD_CURL_LICENSE="$ROOT/curl-src/COPYING"
cmake --build build-paf -j"$JOBS"
python3 tests/livearea.py --vpk build-paf/VUD09-1.0.vpk
# Binary evidence: link-probe and actual VUD executable must embed OpenSSL3 version.
arm-vita-eabi-strings build-paf/vud_native > /tmp/vud-tls-binary-strings.txt
grep -F 'OpenSSL 3.5.10' /tmp/vud-tls-binary-strings.txt
if grep -F 'OpenSSL 1.1.1t' /tmp/vud-tls-binary-strings.txt; then
  echo "Old TLS backend found; abort" >&2; exit 1
fi
sha256sum build-paf/VUD09-1.0.vpk
