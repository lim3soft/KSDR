#include "lorawan.h"
#include "mbedtls/aes.h"
#include "mbedtls/cipher.h"
#include "mbedtls/cmac.h"
#include "mbedtls/platform_util.h"
#include <string.h>

static int nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool read_key(const char *str, uint8_t key[16])
{
    if (strlen(str) != 32) return false;
    for (unsigned i = 0; i < 16; i++) {
        int h = nibble(str[2*i]), l = nibble(str[2*i+1]);
        if (h < 0 || l < 0) return false;
        key[i] = (uint8_t)((h << 4) | l);
    }
    return true;
}

bool lorawan_configure(lorawan_keys_t *keys, const char *app, const char *network, const char *counter)
{
    lorawan_keys_t tmp = {.configured = true};
    bool valid = strlen(counter) <= 4 && read_key(app, tmp.app) && read_key(network, tmp.network);
    for (; valid && *counter; counter++) {
        int v = nibble(*counter);
        if (v < 0) valid = false;
        else tmp.counter_high = (uint16_t)((tmp.counter_high << 4) | v);
    }
    if (valid) *keys = tmp;
    mbedtls_platform_zeroize(&tmp, sizeof(tmp));
    return valid;
}

bool lorawan_open(const uint8_t *frame, size_t len, const lorawan_keys_t *keys, lorawan_payload_t *out)
{
    if (!keys->configured || len < 13 || len > 255 || (frame[0] & 3)) return false;
    unsigned type = frame[0] >> 5;
    if (type < 2 || type > 5) return false;
    size_t port = 8u + (frame[5] & 15u);
    if (port + 1 >= len - 4) return false;

    uint8_t block[16 + 251] = {0};
    block[0] = 0x49;
    block[5] = type & 1u;
    memcpy(block + 6, frame + 1, 4);
    memcpy(block + 10, frame + 6, 2);
    block[12] = keys->counter_high & 255;
    block[13] = keys->counter_high >> 8;
    block[15] = (uint8_t)(len - 4);
    memcpy(block + 16, frame, len - 4);

    uint8_t mac[16];
    const mbedtls_cipher_info_t *cipher = mbedtls_cipher_info_from_type(MBEDTLS_CIPHER_AES_128_ECB);
    if (!cipher || mbedtls_cipher_cmac(cipher, keys->network, 128, block, len + 12, mac) != 0) return false;
    unsigned mismatch = 0;
    for (unsigned i = 0; i < 4; i++) mismatch |= mac[i] ^ frame[len - 4 + i];
    if (mismatch) return false;

    const size_t payload_size = len - 4 - port - 1;
    if (payload_size > sizeof(out->bytes)) return false;
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    int rc = mbedtls_aes_setkey_enc(&aes, frame[port] ? keys->app : keys->network, 128);
    block[0] = 1;
    uint8_t stream[16];
    for (unsigned k = 0; !rc && k < payload_size; k++) {
        if (!(k % 16)) {
            block[15] = (uint8_t)(k / 16 + 1);
            rc = mbedtls_aes_crypt_ecb(&aes, MBEDTLS_AES_ENCRYPT, block, stream);
        }
        if (!rc) out->bytes[k] = frame[port + 1 + k] ^ stream[k % 16];
    }
    mbedtls_aes_free(&aes);
    mbedtls_platform_zeroize(stream, sizeof(stream));
    if (rc) return false;
    out->length = payload_size;
    out->port = frame[port];
    out->devaddr = (uint32_t)frame[1] | ((uint32_t)frame[2] << 8) |
                   ((uint32_t)frame[3] << 16) | ((uint32_t)frame[4] << 24);
    out->counter = ((uint32_t)keys->counter_high << 16) | ((unsigned)frame[7] << 8) | frame[6];
    return true;
}
