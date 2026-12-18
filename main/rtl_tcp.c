#include "rtl_tcp.h"
#include "receiver.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define TCP_PORT 1234
#define TCP_SLOTS 8u
#define TCP_BLOCK 8192u

typedef struct { size_t size; uint8_t bytes[TCP_BLOCK]; } iq_block_t;
static iq_block_t *blocks;
static TaskHandle_t worker;
static SemaphoreHandle_t session_gate;
static atomic_uint address, netmask, read_index, write_index;
static atomic_bool enabled, connected, overflow;

bool rtl_tcp_enabled(void) { return atomic_load(&enabled); }
bool rtl_tcp_connected(void) { return atomic_load(&connected); }

void rtl_tcp_network(uint32_t ip, uint32_t mask)
{
    atomic_store(&netmask, mask);
    atomic_store(&address, ip);
}

void rtl_tcp_feed(const uint8_t *data, size_t size)
{
    // Only the receiver publishes write_index. Only the TCP task consumes it.
    if (!size || size > TCP_BLOCK || !rtl_tcp_connected()) return;
    if (xSemaphoreTake(session_gate, 0) != pdTRUE) return;
    if (!rtl_tcp_connected()) {
        xSemaphoreGive(session_gate);
        return;
    }
    const unsigned write = atomic_load_explicit(&write_index, memory_order_relaxed);
    if (write - atomic_load_explicit(&read_index, memory_order_acquire) == TCP_SLOTS) {
        atomic_store(&overflow, true);
        xSemaphoreGive(session_gate);
        return;
    }
    iq_block_t *block = &blocks[write % TCP_SLOTS];
    memcpy(block->bytes, data, size);
    block->size = size;
    atomic_store_explicit(&write_index, write + 1, memory_order_release);
    xSemaphoreGive(session_gate);
}

static int make_listener(uint32_t ip)
{
    const int fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd < 0) return -1;
    const struct sockaddr_in local = {.sin_family = AF_INET, .sin_port = htons(TCP_PORT), .sin_addr.s_addr = ip};
    const int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if (fcntl(fd, F_SETFL, O_NONBLOCK) == 0 &&
        bind(fd, (const struct sockaddr *)&local, sizeof(local)) == 0 && listen(fd, 1) == 0) return fd;
    close(fd);
    return -1;
}

static bool would_block(void)
{
    return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
}

static void serve_client(int fd, uint32_t ip)
{
    if (fcntl(fd, F_SETFL, O_NONBLOCK) != 0) return;
    receiver_status_t status;
    receiver_get(NULL, &status);
    if (!status.streaming || !status.connected || status.replay) return;

    uint8_t header[12] = {'R','T','L','0',0,0,0,status.rtl_tuner,0,0,0,status.rtl_gain_count};
    if (send(fd, header, sizeof(header), 0) != sizeof(header)) return;
    xSemaphoreTake(session_gate, portMAX_DELAY);
    atomic_store(&overflow, false);
    atomic_store(&read_index, atomic_load(&write_index));
    atomic_store(&connected, true);
    xSemaphoreGive(session_gate);

    uint8_t command[5];
    size_t used = 0, sent = 0;
    while (rtl_tcp_enabled() && ip == atomic_load(&address) && !atomic_load(&overflow)) {
        receiver_get(NULL, &status);
        if (status.paused || status.simulation || status.replay) break;
        int got = recv(fd, command + used, sizeof(command) - used, 0);
        if (got == 0 || (got < 0 && !would_block())) break;
        if (got > 0) {
            used += got;
            if (used == sizeof(command)) {
                uint32_t value;
                memcpy(&value, command + 1, sizeof(value));
                receiver_rtl_command(command[0], ntohl(value));
                used = 0;
            }
        }
        const unsigned read = atomic_load_explicit(&read_index, memory_order_relaxed);
        if (read != atomic_load_explicit(&write_index, memory_order_acquire)) {
            const iq_block_t *block = &blocks[read % TCP_SLOTS];
            int n = send(fd, block->bytes + sent, block->size - sent, 0);
            if (n < 0 && !would_block()) break;
            if (n > 0) {
                sent += n;
                if (sent == block->size) {
                    sent = 0;
                    atomic_store_explicit(&read_index, read + 1, memory_order_release);
                }
                continue;
            }
        }
        vTaskDelay(1);
    }
    xSemaphoreTake(session_gate, portMAX_DELAY);
    atomic_store(&connected, false);
    xSemaphoreGive(session_gate);
}

static void rtl_tcp_task(void *arg)
{
    (void)arg;
    int listener = -1;
    uint32_t bound = 0;
    for (;;) {
        const uint32_t ip = atomic_load(&address);
        if ((!rtl_tcp_enabled() || ip != bound) && listener >= 0) {
            close(listener);
            listener = -1;
        }
        if (rtl_tcp_enabled() && ip) {
            if (listener < 0) {
                listener = make_listener(ip);
                bound = ip;
            }
            if (listener >= 0) {
                struct sockaddr_in peer;
                socklen_t size = sizeof(peer);
                const int client = accept(listener, (struct sockaddr *)&peer, &size);
                if (client >= 0) {
                    const uint32_t mask = atomic_load(&netmask);
                    if (mask && (peer.sin_addr.s_addr & mask) == (ip & mask)) serve_client(client, ip);
                    close(client);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(80));
    }
}

bool rtl_tcp_enable(bool on)
{
    if (on && !worker) {
        blocks = heap_caps_malloc(sizeof(*blocks) * TCP_SLOTS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!blocks) return false;
        session_gate = xSemaphoreCreateMutex();
        if (!session_gate) {
            free(blocks);
            return false;
        }
        if (xTaskCreate(rtl_tcp_task, "ksdr_rtl_tcp", 4096, NULL, 4, &worker) != pdPASS) {
            vSemaphoreDelete(session_gate);
            free(blocks);
            blocks = NULL;
            return false;
        }
    }
    atomic_store(&enabled, on);
    return true;
}
