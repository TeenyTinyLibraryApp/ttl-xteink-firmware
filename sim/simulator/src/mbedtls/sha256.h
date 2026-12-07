#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

// TTL-SIM: a real streaming SHA-256 (the upstream stub XORed bytes, so no checksum ever matched).
#ifdef __APPLE__
struct mbedtls_sha256_context {
  CC_SHA256_CTX ctx;
};
inline void mbedtls_sha256_init(mbedtls_sha256_context* ctx) { std::memset(ctx, 0, sizeof(*ctx)); }
inline int mbedtls_sha256_starts(mbedtls_sha256_context* ctx, int) { return CC_SHA256_Init(&ctx->ctx) ? 0 : -1; }
inline int mbedtls_sha256_update(mbedtls_sha256_context* ctx, const unsigned char* input, size_t ilen) {
  return ctx && input && ilen ? (CC_SHA256_Update(&ctx->ctx, input, static_cast<CC_LONG>(ilen)) ? 0 : -1) : 0;
}
inline int mbedtls_sha256_finish(mbedtls_sha256_context* ctx, unsigned char output[32]) {
  return CC_SHA256_Final(output, &ctx->ctx) ? 0 : -1;
}
#else
struct mbedtls_sha256_context {
  SHA256_CTX ctx;
};
inline void mbedtls_sha256_init(mbedtls_sha256_context* ctx) { std::memset(ctx, 0, sizeof(*ctx)); }
inline int mbedtls_sha256_starts(mbedtls_sha256_context* ctx, int) { return SHA256_Init(&ctx->ctx) ? 0 : -1; }
inline int mbedtls_sha256_update(mbedtls_sha256_context* ctx, const unsigned char* input, size_t ilen) {
  return ctx && input && ilen ? (SHA256_Update(&ctx->ctx, input, ilen) ? 0 : -1) : 0;
}
inline int mbedtls_sha256_finish(mbedtls_sha256_context* ctx, unsigned char output[32]) {
  return SHA256_Final(output, &ctx->ctx) ? 0 : -1;
}
#endif

inline void mbedtls_sha256_free(mbedtls_sha256_context*) {}

// One-shot digest (firmware BookmarkUtil::syncId). Uses the host's real
// SHA-256 so sync IDs match the ones a device computes for the same input.
inline int mbedtls_sha256(const unsigned char* input, size_t ilen, unsigned char output[32], int is224) {
  if (is224 != 0 || !output || (!input && ilen != 0)) return -1;
#ifdef __APPLE__
  CC_SHA256(input, static_cast<CC_LONG>(ilen), output);
#else
  SHA256(input, ilen, output);
#endif
  return 0;
}
