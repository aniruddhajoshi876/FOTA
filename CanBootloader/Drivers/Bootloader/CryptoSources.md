# Boot crypto dependencies

- [Mbed TLS 3.6.8](https://github.com/Mbed-TLS/mbedtls/tree/82e69999f91126589a28b70dd75b69fbcabe2711). Selected SHA-256 and platform files with a local mbedtls_config.h for the smaller software implementation. See mbedtls/LICENSE.
- [micro-ecc](https://github.com/kmackay/micro-ecc/tree/13d27b5c093ff99246b87bad0b4e496afcd5fa41). The first eight defines in uECC.h select portable 32-bit C, optimization level 1 and P-256 only, without point compression. See micro-ecc/LICENSE.txt.

Keep Drivers/Bootloader on the compiler include path. Compile security.c, mbedtls/sha256.c, mbedtls/platform_util.c and micro-ecc/uECC.c with function sections and linker garbage collection.
