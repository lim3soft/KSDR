#pragma once

#include <stddef.h>
#include <stdint.h>

#define PORTAL_CERT_BYTES 1024
#define PORTAL_KEY_BYTES 256

typedef struct {
    uint16_t cert_length;
    uint16_t key_length;
    uint8_t certificate[PORTAL_CERT_BYTES];
    uint8_t private_key[PORTAL_KEY_BYTES];
} portal_tls_identity_t;

int portal_tls_make_root(portal_tls_identity_t *identity);
int portal_tls_make_server(portal_tls_identity_t *identity, const portal_tls_identity_t *root,
                           uint8_t ipv4[4]);
