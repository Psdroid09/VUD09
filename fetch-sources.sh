#!/usr/bin/env bash
set -euo pipefail
mkdir openssl-src
git -C openssl-src init
git -C openssl-src fetch --depth=1 https://github.com/openssl/openssl.git 938b2b47eb2a7c2d12fd0f23aa14b560249883ca
git -C openssl-src checkout --detach 938b2b47eb2a7c2d12fd0f23aa14b560249883ca
mkdir curl-src
git -C curl-src init
git -C curl-src fetch --depth=1 https://github.com/curl/curl.git 400fffa90f30c7a2dc762fa33009d24851bd2016
git -C curl-src checkout --detach 400fffa90f30c7a2dc762fa33009d24851bd2016
mkdir libarchive-src
git -C libarchive-src init
git -C libarchive-src fetch --depth=1 https://github.com/libarchive/libarchive.git 03036ffa409a2aa1c5bbad35be2202641a040fda
git -C libarchive-src checkout --detach 03036ffa409a2aa1c5bbad35be2202641a040fda
mkdir paf-reference
git -C paf-reference init
git -C paf-reference fetch --depth=1 https://github.com/WolffsRoom/FileManager.git a7625b4d1a9b4ae553ec1eb530f3d1d0e5ee55d8
git -C paf-reference checkout --detach a7625b4d1a9b4ae553ec1eb530f3d1d0e5ee55d8
