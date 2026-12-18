#include "lora.h"
#include "lorarx_core.h"
#include "lorawan.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static lora_detector_t detector;
int main(int argc, char **argv)
{
    assert((argc == 2 || argc == 3) && lorarx_init());
    assert(lora_detector_configure(&detector,1024000,125000,7));
    lorarx_reset(7,125000,false);
    detector.decode_packets = true;
    FILE *in = fopen(argv[1],"rb");
    assert(in);
    unsigned hits = 0;
    uint8_t data[2048];
    size_t bytes;
    while ((bytes = fread(data,1,sizeof(data),in))) {
        lora_detector_feed(&detector,data,bytes/2);
        lorarx_packet_t packet;
        if (lorarx_take(&packet)) {
            if (argc == 3) {
                lorawan_keys_t keys = {0};
                lorawan_payload_t payload;
                assert(packet.has_crc && packet.sync_word == 0x34);
                assert(lorawan_configure(&keys, "000102030405060708090a0b0c0d0e0f",
                                         "101112131415161718191a1b1c1d1e1f", "1"));
                assert(lorawan_open(packet.bytes, packet.length, &keys, &payload));
                assert(payload.length == 15 && !memcmp(payload.bytes, "KSDR own sensor", 15));
                puts("1.024 MSPS CU8 -> LoRa PHY -> LoRaWAN MIC -> verified plaintext.");
            } else {
                static const char expected[] = "KSDR LoRa payload";
                assert(packet.length == sizeof(expected)-1 && packet.has_crc && packet.sync_word == 0x12);
                assert(!memcmp(packet.bytes,expected,sizeof(expected)-1));
                puts("1.024 MSPS CU8 -> LoraRX -> verified 17-byte LoRa payload.");
            }
            hits++;
        }
    }
    fclose(in);
    assert(hits == 1);
    return 0;
}
