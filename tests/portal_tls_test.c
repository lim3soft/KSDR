#include "portal_tls.h"
#include <assert.h>
#include <openssl/rand.h>
#include <stdio.h>

void esp_fill_random(void *out, size_t length)
{
    assert(RAND_bytes(out, length) == 1);
}

static void write_der(const char *path, const uint8_t *bytes, size_t length)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(bytes, 1, length, file) == length);
    assert(fclose(file) == 0);
}

int main(void)
{
    portal_tls_identity_t root, portal;
    uint8_t lan[] = {192, 168, 1, 44};
    uint8_t hotspot[] = {192, 168, 4, 1};
    assert(portal_tls_make_root(&root) == 0);
    write_der("ca.der", root.certificate, root.cert_length);
    assert(portal_tls_make_server(&portal, &root, lan) == 0);
    write_der("lan.der", portal.certificate, portal.cert_length);
    write_der("lan-key.der", portal.private_key, portal.key_length);
    assert(portal_tls_make_root(&root) == 0);
    write_der("hotspot-ca.der", root.certificate, root.cert_length);
    assert(portal_tls_make_server(&portal, &root, hotspot) == 0);
    write_der("hotspot.der", portal.certificate, portal.cert_length);
    return 0;
}
