/* SPDX-License-Identifier: GPL-3.0-only
 * Compile/link only in CI. Not packaged as a test VPK.
 * Actual entropy and TLS connection must be verified on physical Vita.
 */
#include <openssl/opensslv.h>
#include <openssl/ssl.h>
#include <openssl/rand.h>
#include <curl/curl.h>
#include <archive.h>
#include <string.h>
#if !defined(OPENSSL_VERSION_MAJOR) || OPENSSL_VERSION_MAJOR != 3 || OPENSSL_VERSION_MINOR != 5
#error "VUD migration requires OpenSSL 3.5 headers"
#endif
int main(void) {
    unsigned char seed[80];
    if (RAND_bytes(seed, sizeof(seed)) != 1) return 1;
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) return 2;
    SSL_CTX_free(ctx);
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return 3;
    const curl_version_info_data *v = curl_version_info(CURLVERSION_NOW);
    int ok = v && v->ssl_version && strstr(v->ssl_version, "OpenSSL/3.5.10");
    struct archive *a = archive_read_new();
    if (!a) return 4;
    archive_read_free(a);
    curl_global_cleanup();
    return ok ? 0 : 5;
}
