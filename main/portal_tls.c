#include "portal_tls.h"
#include "esp_random.h"
#include "mbedtls/oid.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/x509_crt.h"
#include <string.h>

static int cert_rng(void *ctx, unsigned char *out, size_t len)
{
    (void)ctx;
    esp_fill_random(out, len);
    return 0;
}

static int make_identity(portal_tls_identity_t *identity, const portal_tls_identity_t *root,
                         uint8_t ipv4[4])
{
    static const char root_name[] = "CN=KSDR Local Portal CA";
    mbedtls_pk_context key, issuer;
    mbedtls_x509write_cert cert;
    mbedtls_pk_init(&key);
    mbedtls_pk_init(&issuer);
    mbedtls_x509write_crt_init(&cert);
    memset(identity, 0, sizeof(*identity));
    uint8_t serial[16];
    esp_fill_random(serial, sizeof(serial));
    serial[0] = (serial[0] & 0x7f) | 1;

    int rc = mbedtls_pk_setup(&key, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY));
    if (!rc) rc = mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(key), cert_rng, NULL);
    if (!rc && root) rc = mbedtls_pk_parse_key(&issuer, root->private_key, root->key_length,
                                              NULL, 0, cert_rng, NULL);
    mbedtls_x509write_crt_set_version(&cert, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
    mbedtls_x509write_crt_set_subject_key(&cert, &key);
    mbedtls_x509write_crt_set_issuer_key(&cert, root ? &issuer : &key);
    if (!rc) rc = mbedtls_x509write_crt_set_serial_raw(&cert, serial, sizeof(serial));
    if (!rc) rc = mbedtls_x509write_crt_set_subject_name(&cert, root ? "CN=KSDR Local Portal" : root_name);
    if (!rc) rc = mbedtls_x509write_crt_set_issuer_name(&cert, root_name);
    if (!rc) rc = mbedtls_x509write_crt_set_validity(&cert, "20200101000000", "20491231000000");
    if (!rc) rc = mbedtls_x509write_crt_set_basic_constraints(&cert, !root, root ? -1 : 0);
    if (!rc) rc = mbedtls_x509write_crt_set_subject_key_identifier(&cert);
    if (!rc && root) rc = mbedtls_x509write_crt_set_authority_key_identifier(&cert);
    if (!rc) rc = mbedtls_x509write_crt_set_key_usage(&cert, root ? MBEDTLS_X509_KU_DIGITAL_SIGNATURE :
                                                            MBEDTLS_X509_KU_KEY_CERT_SIGN);
    if (!rc && root) {
        mbedtls_x509_san_list san = {
            .node.type = MBEDTLS_X509_SAN_IP_ADDRESS,
            .node.san.unstructured_name = {.p = ipv4, .len = 4}
        };
        static unsigned char server_auth[] = MBEDTLS_OID_SERVER_AUTH;
        mbedtls_asn1_sequence usage = {
            .buf = {.tag = MBEDTLS_ASN1_OID, .p = server_auth, .len = sizeof(server_auth) - 1}
        };
        rc = mbedtls_x509write_crt_set_subject_alternative_name(&cert, &san);
        if (!rc) rc = mbedtls_x509write_crt_set_ext_key_usage(&cert, &usage);
    }

    if (!rc) {
        int length = mbedtls_x509write_crt_der(&cert, identity->certificate,
                                              sizeof(identity->certificate), cert_rng, NULL);
        if (length > 0) {
            identity->cert_length = length;
            memmove(identity->certificate, identity->certificate + sizeof(identity->certificate) - length, length);
            length = mbedtls_pk_write_key_der(&key, identity->private_key, sizeof(identity->private_key));
            if (length > 0) {
                identity->key_length = length;
                memmove(identity->private_key, identity->private_key + sizeof(identity->private_key) - length, length);
                mbedtls_platform_zeroize(identity->private_key + length, sizeof(identity->private_key) - length);
            } else rc = length;
        } else rc = length;
    }
    mbedtls_x509write_crt_free(&cert);
    mbedtls_pk_free(&issuer);
    mbedtls_pk_free(&key);
    if (rc) mbedtls_platform_zeroize(identity, sizeof(*identity));
    return rc;
}

int portal_tls_make_root(portal_tls_identity_t *identity)
{
    return make_identity(identity, NULL, NULL);
}

int portal_tls_make_server(portal_tls_identity_t *identity, const portal_tls_identity_t *root,
                           uint8_t ipv4[4])
{
    return make_identity(identity, root, ipv4);
}
