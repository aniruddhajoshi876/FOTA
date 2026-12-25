#ifndef FOTA_FIRMWARE_SIGN_H
#define FOTA_FIRMWARE_SIGN_H

/* Linux with OpenSSL 3. Link the calling program with -lcrypto. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <openssl/bn.h>
#include <openssl/ec.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/pem.h>

/* Sign exactly size bytes using an unencrypted P-256 PEM private key.
 * Only use signature on success. It contains big-endian r || s.
 */
static inline bool Firmware_Sign(const uint8_t *firmware, uint32_t size,
                                 const char *keyPath, uint8_t signature[64])
{
    if (!firmware || !size || !keyPath || !signature)
    {
        return false;
    }

    FILE *file = fopen(keyPath, "rb");
    if (!file)
    {
        return false;
    }

    /* Supply an empty password so the process never prompts on the console. */
    EVP_PKEY *key = PEM_read_PrivateKey(file, NULL, NULL, (void *)"");
    fclose(file);
    if (!key)
    {
        return false;
    }

    bool success = false;
    EVP_MD_CTX *ctx = NULL;
    ECDSA_SIG *sig = NULL;
    char group[64];
    /* Two 32-byte integers, optional sign bytes and DER headers. */
    unsigned char der[72];
    size_t derSize = sizeof(der);
    const unsigned char *cursor = der;

    /* Require the same curve as the STM32 verifier. */
    if (!EVP_PKEY_is_a(key, "EC") ||
        EVP_PKEY_get_group_name(key, group, sizeof(group), NULL) != 1 ||
        OBJ_txt2nid(group) != NID_X9_62_prime256v1)
    {
        goto cleanup;
    }

    /* Hash the firmware once and sign the digest with ECDSA. */
    ctx = EVP_MD_CTX_new();
    if (!ctx || EVP_DigestSignInit(ctx, NULL, EVP_sha256(), NULL, key) != 1 ||
        EVP_DigestSign(ctx, der, &derSize, firmware, size) != 1)
    {
        goto cleanup;
    }

    /* Convert OpenSSL's DER signature to the fixed-width micro-ecc format. */
    sig = d2i_ECDSA_SIG(NULL, &cursor, (long)derSize);
    if (sig && cursor == der + derSize)
    {
        success = BN_bn2binpad(ECDSA_SIG_get0_r(sig), signature, 32) == 32 &&
                  BN_bn2binpad(ECDSA_SIG_get0_s(sig), signature + 32, 32) == 32;
    }

cleanup:
    ECDSA_SIG_free(sig);
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return success;
}

#endif /* FOTA_FIRMWARE_SIGN_H */
