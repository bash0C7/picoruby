/* The ports for Mbed TLS 4, which moved the block ciphers, MACs and key
 * generation behind the PSA API. cmac.c, hmac.c, cipher.c and pkey.c hold
 * the ones for Mbed TLS 3. Cipher and PKey are not ported: they fail. */
#define MBEDTLS_DECLARE_PRIVATE_IDENTIFIERS
#include "mbedtls/build_info.h"

#if MBEDTLS_VERSION_MAJOR >= 4
#include <string.h>
#include "cmac.h"
#include "hmac.h"
#include "cipher.h"
#include "pkey.h"
#include "mbedtls/error.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"
#include "psa/crypto.h"

typedef struct {
  mbedtls_svc_key_id_t key;
  psa_mac_operation_t operation;
} cmac_instance_t;

int
MbedTLS_cmac_instance_size()
{
  return sizeof(cmac_instance_t);
}

static int
cmac_start(cmac_instance_t *cmac)
{
  cmac->operation = psa_mac_operation_init();
  return psa_mac_sign_setup(&cmac->operation, cmac->key, PSA_ALG_CMAC) == PSA_SUCCESS;
}

int
MbedTLS_cmac_init_aes(unsigned char *data, const unsigned char *key, int key_bitlen)
{
  cmac_instance_t *cmac = (cmac_instance_t *)data;
  psa_key_attributes_t attributes = psa_key_attributes_init();
  cmac->key = MBEDTLS_SVC_KEY_ID_INIT;
  cmac->operation = psa_mac_operation_init();
  /* As in cmac.c, a key of 128 bits only */
  if (key_bitlen != 128) return CMAC_STARTS_FAILED;
  if (psa_crypto_init() != PSA_SUCCESS) return CMAC_FAILED_TO_SETUP;
  psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
  psa_set_key_algorithm(&attributes, PSA_ALG_CMAC);
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
  if (psa_import_key(&attributes, key, key_bitlen / 8, &cmac->key) != PSA_SUCCESS) return CMAC_FAILED_TO_SETUP;
  return cmac_start(cmac) ? CMAC_SUCCESS : CMAC_STARTS_FAILED;
}

int
MbedTLS_cmac_update(unsigned char *data, const unsigned char *input, int input_len)
{
  cmac_instance_t *cmac = (cmac_instance_t *)data;
  return psa_mac_update(&cmac->operation, input, input_len) == PSA_SUCCESS ? CMAC_SUCCESS : CMAC_UPDATE_FAILED;
}

int
MbedTLS_cmac_reset(unsigned char *data)
{
  cmac_instance_t *cmac = (cmac_instance_t *)data;
  psa_mac_abort(&cmac->operation);
  return cmac_start(cmac) ? CMAC_SUCCESS : CMAC_RESET_FAILED;
}

int
MbedTLS_cmac_finish(unsigned char *data, unsigned char *output)
{
  cmac_instance_t *cmac = (cmac_instance_t *)data;
  size_t length;
  return psa_mac_sign_finish(&cmac->operation, output, 16, &length) == PSA_SUCCESS ? CMAC_SUCCESS : CMAC_FINISH_FAILED;
}

void
MbedTLS_cmac_free(unsigned char *data)
{
  cmac_instance_t *cmac = (cmac_instance_t *)data;
  psa_mac_abort(&cmac->operation);
  psa_destroy_key(cmac->key);
}

/* PSA cannot copy a MAC in progress, which MbedTLS_hmac_clone has to, so
 * HMAC is made of two hashes, which can be copied. */
#define HMAC_BLOCK_SIZE 64
#define HMAC_DIGEST_SIZE 32

typedef struct {
  mbedtls_md_context_t inner;
  mbedtls_md_context_t outer;
  unsigned char key[HMAC_BLOCK_SIZE];
} hmac_instance_t;

int
MbedTLS_hmac_instance_size()
{
  return sizeof(hmac_instance_t);
}

static int
hmac_start(mbedtls_md_context_t *md, const unsigned char *key, unsigned char pad)
{
  unsigned char block[HMAC_BLOCK_SIZE];
  for (int i = 0; i < HMAC_BLOCK_SIZE; i++) block[i] = key[i] ^ pad;
  int ok = mbedtls_md_starts(md) == 0 && mbedtls_md_update(md, block, sizeof(block)) == 0;
  mbedtls_platform_zeroize(block, sizeof(block));
  return ok;
}

static int
hmac_start_both(hmac_instance_t *hmac)
{
  return hmac_start(&hmac->inner, hmac->key, 0x36) && hmac_start(&hmac->outer, hmac->key, 0x5c);
}

int
MbedTLS_hmac_init(void *data, const char *algorithm, const unsigned char *key, int key_len)
{
  hmac_instance_t *hmac = (hmac_instance_t *)data;
  const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  mbedtls_md_init(&hmac->inner);
  mbedtls_md_init(&hmac->outer);
  memset(hmac->key, 0, sizeof(hmac->key));
  if (strcmp(algorithm, "sha256") != 0) return HMAC_UNSUPPORTED_HASH;
  if (mbedtls_md_setup(&hmac->inner, sha256, 0) != 0 || mbedtls_md_setup(&hmac->outer, sha256, 0) != 0) return HMAC_SETUP_FAILED;
  if (key_len > HMAC_BLOCK_SIZE) {
    if (mbedtls_md(sha256, key, key_len, hmac->key) != 0) return HMAC_STARTS_FAILED;
  } else {
    memcpy(hmac->key, key, key_len);
  }
  return hmac_start_both(hmac) ? HMAC_SUCCESS : HMAC_STARTS_FAILED;
}

int
MbedTLS_hmac_check_finished(void *data)
{
  return mbedtls_md_info_from_ctx(&((hmac_instance_t *)data)->inner) ? HMAC_SUCCESS : HMAC_ALREADY_FINISHED;
}

void
MbedTLS_hmac_free(void *data)
{
  hmac_instance_t *hmac = (hmac_instance_t *)data;
  mbedtls_md_free(&hmac->inner);
  mbedtls_md_free(&hmac->outer);
  mbedtls_platform_zeroize(hmac->key, sizeof(hmac->key));
}

int
MbedTLS_hmac_clone(void *dst_data, void *src_data)
{
  hmac_instance_t *dst = (hmac_instance_t *)dst_data;
  hmac_instance_t *src = (hmac_instance_t *)src_data;
  mbedtls_md_init(&dst->inner);
  mbedtls_md_init(&dst->outer);
  memcpy(dst->key, src->key, sizeof(dst->key));
  if (MbedTLS_hmac_check_finished(src) != HMAC_SUCCESS) return HMAC_SUCCESS;
  const mbedtls_md_info_t *sha256 = mbedtls_md_info_from_ctx(&src->inner);
  if (mbedtls_md_setup(&dst->inner, sha256, 0) != 0 || mbedtls_md_setup(&dst->outer, sha256, 0) != 0 ||
      mbedtls_md_clone(&dst->inner, &src->inner) != 0 || mbedtls_md_clone(&dst->outer, &src->outer) != 0) {
    MbedTLS_hmac_free(dst);
    return HMAC_SETUP_FAILED;
  }
  return HMAC_SUCCESS;
}

int
MbedTLS_hmac_update(void *data, const unsigned char *input, int input_len)
{
  if (MbedTLS_hmac_check_finished(data) != HMAC_SUCCESS) return HMAC_ALREADY_FINISHED;
  return mbedtls_md_update(&((hmac_instance_t *)data)->inner, input, input_len) == 0 ? HMAC_SUCCESS : HMAC_UPDATE_FAILED;
}

int
MbedTLS_hmac_reset(void *data)
{
  if (MbedTLS_hmac_check_finished(data) != HMAC_SUCCESS) return HMAC_RESET_FAILED;
  return hmac_start_both((hmac_instance_t *)data) ? HMAC_SUCCESS : HMAC_RESET_FAILED;
}

int
MbedTLS_hmac_finish(void *data, unsigned char *output)
{
  hmac_instance_t *hmac = (hmac_instance_t *)data;
  unsigned char inner[HMAC_DIGEST_SIZE];
  if (MbedTLS_hmac_check_finished(data) != HMAC_SUCCESS) return HMAC_ALREADY_FINISHED;
  if (mbedtls_md_finish(&hmac->inner, inner) != 0 || mbedtls_md_update(&hmac->outer, inner, sizeof(inner)) != 0 ||
      mbedtls_md_finish(&hmac->outer, output) != 0) return HMAC_FINISH_FAILED;
  return HMAC_SUCCESS;
}

bool Mbedtls_cipher_is_cbc(int cipher_type) { return false; }

void
Mbedtls_cipher_type_key_iv_len(const char *cipher_name, int *cipher_type, unsigned char *key_len, unsigned char *iv_len)
{
  *cipher_type = 0;
  *key_len = 0;
  *iv_len = 0;
}

const char* MbedTLS_cipher_cipher_name(int index) { return ""; }
int MbedTLS_cipher_instance_size() { return 1; }
int MbedTLS_cipher_new(unsigned char *data, int cipher_type, unsigned char key_len, unsigned char iv_len) { return CIPHER_FAILED_TO_SETUP; }
void MbedTLS_cipher_set_encrypt_to_operation(unsigned char *data) {}
void MbedTLS_cipher_set_decrypt_to_operation(unsigned char *data) {}
unsigned char MbedTLS_cipher_get_key_len(const unsigned char *data) { return 0; }
int MbedTLS_cipher_set_key(unsigned char *data, const unsigned char *key, int key_len_bits) { return CIPHER_SETKEY_FAILED; }
unsigned char MbedTLS_cipher_get_iv_len(const unsigned char *data) { return 0; }
int MbedTLS_cipher_set_iv(unsigned char *data, const unsigned char *iv, size_t iv_len) { return CIPHER_SET_IV_FAILED; }
int MbedTLS_cipher_update_ad(unsigned char *data, const unsigned char *ad, size_t ad_len) { return CIPHER_UPDATE_AD_FAILED; }
int MbedTLS_cipher_update(unsigned char *data, const unsigned char *input, size_t ilen, unsigned char *output, size_t *olen) { return CIPHER_UPDATE_FAILED; }
int MbedTLS_cipher_finish(unsigned char *data, unsigned char *output, size_t *olen, int *mbedtls_err) { *mbedtls_err = PSA_ERROR_NOT_SUPPORTED; return CIPHER_FINISH_FAILED; }
void MbedTLS_strerror(int errnum, char *buf, size_t buflen) { mbedtls_strerror(errnum, buf, buflen); }
int MbedTLS_cipher_write_tag(unsigned char *data, unsigned char *tag, size_t *tag_len) { return CIPHER_WRITE_TAG_FAILED; }
int MbedTLS_cipher_check_tag(unsigned char *data, const unsigned char *tag, size_t tag_len) { return CIPHER_CHECK_TAG_FAILED; }
void MbedTLS_cipher_free(unsigned char *data) {}

int MbedTLS_pkey_instance_size(void) { return 1; }
void MbedTLS_pkey_init(void *ctx) {}
void MbedTLS_pkey_free(void *ctx) {}
bool MbedTLS_pkey_is_public(void *ctx) { return false; }
bool MbedTLS_pkey_is_private(void *ctx) { return false; }
int MbedTLS_pkey_generate_rsa(void *ctx, int bits, long exponent, const unsigned char *pers, size_t pers_len) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_generate_ec(void *ctx, const char *curve_name, const unsigned char *pers, size_t pers_len) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_from_pem(void *ctx, const unsigned char *pem, size_t pem_len) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_from_pem_ec(void *ctx, const unsigned char *pem, size_t pem_len) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_to_pem(void *ctx, unsigned char *buf, size_t size) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_get_public_key(void *pub_ctx, void *prv_ctx) { return PSA_ERROR_NOT_SUPPORTED; }
int MbedTLS_pkey_verify(void *ctx, const unsigned char *md_ctx, const unsigned char *input, size_t input_len, const unsigned char *sig, size_t sig_len) { return PKEY_VERIFY_FAILED; }
int MbedTLS_pkey_sign(void *ctx, const unsigned char *md_ctx, const unsigned char *input, size_t input_len, unsigned char *sig, size_t sig_size, size_t *sig_len, const unsigned char *pers, size_t pers_len) { return PKEY_SIGN_FAILED; }
void MbedTLS_pkey_strerror(int ret, char *buf, size_t buflen) { mbedtls_strerror(ret, buf, buflen); }
#endif
