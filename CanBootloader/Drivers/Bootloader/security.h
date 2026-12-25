#ifndef INC_SECURITY_H_
#define INC_SECURITY_H_

#include <stdbool.h>
#include <stdint.h>

/* Hash exactly size bytes from readable RAM or flash. Reject empty images. */
bool Boot_SHA256(const uint8_t *buffer,
                 uint32_t size,
                 uint8_t hash[32]);

/* Verify a digest using big-endian X || Y and r || s, 32 bytes per integer. */
bool Boot_ECDSA_Verify(const uint8_t publicKey[64],
                      const uint8_t hash[32],
                      const uint8_t signature[64]);

/* Authenticate the image with the embedded public key and raw r || s signature. */
bool Boot_AuthenticateImage(const uint8_t *image,
                            uint32_t size,
                            const uint8_t signature[64]);

#endif /* INC_SECURITY_H_ */
