#include "security.h"
#include "mbedtls/sha256.h"
#include "micro-ecc/uECC.h"
#include <stddef.h>

/* P-256 public key, big-endian X followed by Y. */
const uint8_t gPublicKey[64] =
{
    0x91, 0x4A, 0x8F, 0xFB, 0xF8, 0x34, 0x90, 0xFE,
    0x56, 0xF9, 0x26, 0x6D, 0x8E, 0x11, 0x62, 0x3E,
    0xC5, 0xC2, 0x1C, 0x9B, 0xF1, 0x9E, 0x62, 0x50,
    0xC6, 0x93, 0x97, 0x2B, 0xD9, 0x92, 0x3F, 0x27,
    0x35, 0x9D, 0xD6, 0xB8, 0xF7, 0x67, 0x9D, 0x1C,
    0x9E, 0xA9, 0x71, 0x66, 0xA6, 0x1F, 0x40, 0x69,
    0x18, 0x6B, 0x3A, 0x48, 0x3E, 0xE1, 0xF7, 0x5D,
    0x81, 0x7C, 0x1B, 0xA8, 0x93, 0xDF, 0xFE, 0x66,
};

bool Boot_SHA256(const uint8_t *buffer,
                 uint32_t size,
                 uint8_t hash[32])
{
    /* Reject missing buffers and empty firmware images. */
    if (buffer == NULL || hash == NULL || size == 0U)
    {
        return false;
    }

    /* Read the image in place. The final zero selects SHA-256. */
    int wStatus = mbedtls_sha256(buffer, size, hash, 0);
    return (wStatus == 0);
}

bool Boot_ECDSA_Verify(const uint8_t publicKey[64],
                      const uint8_t hash[32],
                      const uint8_t signature[64])
{
    if (publicKey == NULL || hash == NULL || signature == NULL)
    {
        return false;
    }

    /* Check that the supplied coordinates form a valid P-256 public key. */
    uECC_Curve wCurve = uECC_secp256r1();
    if (uECC_valid_public_key(publicKey, wCurve) != 1)
    {
        return false;
    }

    /* Verify the existing SHA-256 digest without hashing it again. */
    int wStatus = uECC_verify(publicKey, hash, 32U, signature, wCurve);
    return (wStatus == 1);
}

bool Boot_AuthenticateImage(const uint8_t *image,
                            uint32_t size,
                            const uint8_t signature[64])
{
    uint8_t wHash[32];

    /* Only verify the signature if the image was hashed successfully. */
    if (signature == NULL || !Boot_SHA256(image, size, wHash))
    {
        return false;
    }

    return Boot_ECDSA_Verify(gPublicKey, wHash, signature);
}
