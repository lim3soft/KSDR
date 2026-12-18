#include "recorder.h"
#include "receiver.h"
#include "dsp.h"
#include "esp_vfs_fat.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <dirent.h>
#include <unistd.h>

#define SD_ROOT "/sdcard"
#define REC_CHUNK 8192
#define REC_SLOTS 32
#define REC_LIMIT (512u * 1024 * 1024)

enum { SD_IMPORT_CHANNELS = 3, SD_EXPORT_CHANNELS, SD_LIST, SD_PLAY };
typedef struct { uint32_t hz, rate, limit; unsigned kind; char name[REC_NAME_MAX]; } request_t;
typedef struct { size_t size; uint8_t bytes[REC_CHUNK]; } block_t;
static block_t *blocks;
static const char *TAG = "ksdr_sd";
static QueueHandle_t wake, free_slots, data_slots;
static SemaphoreHandle_t mutex;
static atomic_uint wanted, active, producers;
static atomic_bool overflow, replay_cancel;
static recorder_replay_t replay;
static bool replay_eof;
static char filenames[REC_FILES_MAX][REC_NAME_MAX];
static unsigned file_count;
static uint32_t file_revision;
static char message[100] = "Recorder unavailable";

static void report(const char *text)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
    snprintf(message, sizeof(message), "%s", text);
    xSemaphoreGive(mutex);
}
void recorder_status(char *out, size_t size)
{
    if (mutex) xSemaphoreTake(mutex, portMAX_DELAY);
    snprintf(out, size, "%s", message);
    if (mutex) xSemaphoreGive(mutex);
}
static bool submit(const request_t *request)
{
    unsigned off = REC_OFF;
    if (!wake || !atomic_compare_exchange_strong(&wanted, &off, request->kind)) return false;
    if (request->kind == SD_PLAY) atomic_store(&replay_cancel, false);
    if (xQueueSend(wake, request, 0) == pdTRUE) return true;
    atomic_store(&wanted, REC_OFF);
    return false;
}

bool recorder_channels_csv(bool importing)
{
    const request_t request = {.kind = importing ? SD_IMPORT_CHANNELS : SD_EXPORT_CHANNELS};
    return submit(&request);
}

bool recorder_list_request(void)
{
    const request_t request = {.kind = SD_LIST};
    return submit(&request);
}

unsigned recorder_list(char names[][REC_NAME_MAX], unsigned capacity, uint32_t *revision)
{
    if (!mutex) return 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    unsigned count = 0;
    if (file_revision != *revision) {
        *revision = file_revision;
        count = capacity < file_count ? capacity : file_count;
        memcpy(names, filenames, count * REC_NAME_MAX);
    }
    xSemaphoreGive(mutex);
    return count;
}

bool recorder_play(const char *name)
{
    if (!name || !*name || strchr(name, '/') || strchr(name, '\\') || strlen(name) >= REC_NAME_MAX) return false;
    request_t request = {.kind = SD_PLAY};
    strcpy(request.name, name);
    return submit(&request);
}

void recorder_replay_stop(void)
{
    atomic_store(&replay_cancel, true);
}

bool recorder_replay_info(recorder_replay_t *info)
{
    if (!mutex) return false;
    xSemaphoreTake(mutex, portMAX_DELAY);
    *info = replay;
    xSemaphoreGive(mutex);
    return info->kind != REC_OFF;
}

size_t recorder_replay_read(void *out, size_t capacity, bool *ended)
{
    unsigned index;
    size_t size = 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    if (replay.kind && xQueueReceive(data_slots, &index, 0) == pdTRUE) {
        size = blocks[index].size;
        if (size <= capacity) memcpy(out, blocks[index].bytes, size);
        else size = 0;
        xQueueSend(free_slots, &index, 0);
    }
    *ended = !replay.kind || (!size && replay_eof);
    xSemaphoreGive(mutex);
    return size;
}

bool recorder_start(unsigned kind, uint32_t hz, uint32_t rate)
{
    if (kind != REC_WAV && kind != REC_IQ) return false;
    const request_t request = {.hz = hz, .rate = rate, .limit = REC_LIMIT, .kind = kind};
    return submit(&request);
}

bool recorder_clip(uint32_t hz, uint32_t rate)
{
    const request_t request = {.hz = hz, .rate = rate, .limit = rate * 60, .kind = REC_IQ};
    return submit(&request);
}

void recorder_stop(void)
{
    atomic_store(&active, REC_OFF);
    unsigned pending = atomic_load(&wanted);
    if (pending == REC_WAV || pending == REC_IQ)
        atomic_compare_exchange_strong(&wanted, &pending, UINT32_MAX);
}
void recorder_feed(unsigned kind, const void *data, size_t size)
{
    if (atomic_load(&active) != kind || size > REC_CHUNK || !size) return;
    atomic_fetch_add(&producers, 1);
    if (atomic_load(&active) == kind) {
        unsigned slot;
        if (xQueueReceive(free_slots, &slot, 0) == pdTRUE) {
            memcpy(blocks[slot].bytes, data, size);
            blocks[slot].size = size;
            xQueueSend(data_slots, &slot, 0);
        } else {
            atomic_store(&overflow, true);
            atomic_store(&active, REC_OFF);
        }
    }
    atomic_fetch_sub(&producers, 1);
}
static void le32(uint8_t *p, uint32_t n)
{
    for (unsigned i = 0; i < 4; i++) p[i] = (uint8_t)(n >> (8 * i));
}
static bool wav_header(FILE *file, uint32_t bytes)
{
    uint8_t h[44] = {'R','I','F','F',0,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,1,0,
                     0,0,0,0,0,0,0,0,2,0,16,0,'d','a','t','a',0,0,0,0};
    le32(h + 4, bytes + 36);
    le32(h + 24, KSDR_AUDIO_RATE);
    le32(h + 28, KSDR_AUDIO_RATE * 2);
    le32(h + 40, bytes);
    return fseek(file, 0, SEEK_SET) == 0 && fwrite(h, 1, sizeof(h), file) == sizeof(h);
}
static FILE *open_recording(const request_t *r, char *path, size_t size)
{
    struct stat st;
    if (mkdir(SD_ROOT "/KSDR", 0775) && errno != EEXIST) return NULL;
    for (unsigned i = 1; i < 10000; i++) {
        snprintf(path, size, SD_ROOT "/KSDR/%lu_%lu_%04u.%s", (unsigned long)r->hz,
                 (unsigned long)(r->kind == REC_WAV ? KSDR_AUDIO_RATE : r->rate),
                 i, r->kind == REC_WAV ? "wav" : "cu8");
        if (stat(path, &st) != 0) return errno == ENOENT ? fopen(path, "wb") : NULL;
    }
    errno = ENOSPC;
    return NULL;
}
static void channels_csv(bool importing)
{
    const char *path = importing ? SD_ROOT "/KSDR/channels.csv" : SD_ROOT "/KSDR/channels-export.csv";
    if (!importing && mkdir(SD_ROOT "/KSDR", 0775) && errno != EEXIST) {
        report("Could not create KSDR folder");
        return;
    }
    FILE *file = fopen(path, importing ? "r" : "wx");
    if (!file) {
        report(importing ? "Place channels.csv in the KSDR folder" :
               errno == EEXIST ? "Move channels-export.csv before exporting again" : "CSV open failed");
        return;
    }
    unsigned count = 0;
    bool ok = importing ? receiver_channels_import(file, &count) : receiver_channels_export(file);
    if (fclose(file)) ok = false;
    if (!ok) {
        if (!importing) unlink(path);
        report(importing ? "CSV invalid, empty, or library full" : "CSV write failed");
        return;
    }
    char detail[100];
    if (importing) snprintf(detail, sizeof(detail), "Imported %u channels. Reopen the library.", count);
    else snprintf(detail, sizeof(detail), "Saved %s", path);
    report(detail);
}

static unsigned file_kind(const char *name)
{
    const char *ext = strrchr(name, '.');
    if (ext && !strcasecmp(ext, ".cu8")) return REC_IQ;
    if (ext && !strcasecmp(ext, ".wav")) return REC_WAV;
    return REC_OFF;
}

static void list_files(void)
{
    DIR *dir = opendir(SD_ROOT "/KSDR");
    xSemaphoreTake(mutex, portMAX_DELAY);
    file_count = 0;
    xSemaphoreGive(mutex);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) && file_count < REC_FILES_MAX) {
            if (!file_kind(entry->d_name) || strlen(entry->d_name) >= REC_NAME_MAX) continue;
            xSemaphoreTake(mutex, portMAX_DELAY);
            strcpy(filenames[file_count++], entry->d_name);
            xSemaphoreGive(mutex);
        }
        closedir(dir);
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    ++file_revision;
    xSemaphoreGive(mutex);
    report(file_count ? "Select a recording" : "No recordings in /KSDR");
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool replay_format(FILE *file, const char *name, recorder_replay_t *info, uint32_t *remaining)
{
    info->kind = file_kind(name);
    if (info->kind == REC_WAV) {
        uint8_t header[44];
        if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
            memcmp(header, "RIFF", 4) || memcmp(header + 8, "WAVEfmt ", 8) ||
            read_le32(header + 16) != 16 || read_le32(header + 20) != 0x00010001 ||
            read_le32(header + 24) != KSDR_AUDIO_RATE || read_le32(header + 32) != 0x00100002 ||
            memcmp(header + 36, "data", 4)) return false;
        info->rate = KSDR_AUDIO_RATE;
        *remaining = read_le32(header + 40);
        return *remaining > 0 && !(*remaining & 1);
    }
    unsigned long hz, rate;
    if (info->kind != REC_IQ || sscanf(name, "%lu_%lu_", &hz, &rate) != 2 ||
        hz < KSDR_MIN_HZ || hz > KSDR_MAX_HZ ||
        (rate != 256000 && rate != 960000 && rate != 1024000 && rate != 1536000 &&
         rate != 2048000 && rate != 2400000)) return false;
    if (fseek(file, 0, SEEK_END)) return false;
    long length = ftell(file);
    if (length <= 0 || (length & 1) || fseek(file, 0, SEEK_SET)) return false;
    info->hz = hz;
    info->rate = rate;
    *remaining = length;
    return true;
}

static void play_file(const char *name)
{
    char path[sizeof(SD_ROOT "/KSDR/") + REC_NAME_MAX];
    snprintf(path, sizeof(path), SD_ROOT "/KSDR/%s", name);
    FILE *file = fopen(path, "rb");
    recorder_replay_t info = {0};
    uint32_t remaining;
    if (!file || !replay_format(file, name, &info, &remaining)) {
        if (file) fclose(file);
        report("Unsupported recording format or filename");
        return;
    }
    report(path);
    xSemaphoreTake(mutex, portMAX_DELAY);
    replay_eof = false;
    replay = info;
    xSemaphoreGive(mutex);

    const size_t chunk_size = info.kind == REC_WAV ? KSDR_PCM_BLOCK * 2 : REC_CHUNK;
    uint8_t *buffer = heap_caps_aligned_alloc(64, chunk_size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    bool failed = !buffer;
    while (remaining && !failed && !atomic_load(&replay_cancel)) {
        unsigned index;
        if (xQueueReceive(free_slots, &index, pdMS_TO_TICKS(40)) != pdTRUE) continue;
        const size_t size = remaining < chunk_size ? remaining : chunk_size;
        failed = fread(buffer, 1, size, file) != size;
        if (failed) {
            xQueueSend(free_slots, &index, 0);
            break;
        }
        blocks[index].size = size;
        memcpy(blocks[index].bytes, buffer, size);
        xQueueSend(data_slots, &index, 0);
        remaining -= size;
    }
    free(buffer);
    fclose(file);
    xSemaphoreTake(mutex, portMAX_DELAY);
    replay_eof = true;
    xSemaphoreGive(mutex);
    while (!atomic_load(&replay_cancel)) vTaskDelay(pdMS_TO_TICKS(20));

    xSemaphoreTake(mutex, portMAX_DELAY);
    replay.kind = REC_OFF;
    unsigned index;
    while (xQueueReceive(data_slots, &index, 0) == pdTRUE) xQueueSend(free_slots, &index, 0);
    xSemaphoreGive(mutex);
    report(failed ? "SD playback read failed" : remaining ? "Playback stopped" : "Playback finished");
}

static void write_sigmf(const char *data_path, const request_t *r)
{
    char path[106];
    const size_t len = strlen(data_path);
    if (len < 4 || len - 4 + sizeof(".sigmf-meta") > sizeof(path)) return;
    snprintf(path, sizeof(path), "%.*s.sigmf-meta", (int)(len - 4), data_path);
    FILE *meta = fopen(path, "wx");
    if (!meta) return;
    fprintf(meta, "{\"global\":{\"core:datatype\":\"cu8\",\"core:sample_rate\":%lu,"
                  "\"core:version\":\"1.2.0\",\"core:dataset\":\"%s\"},"
                  "\"captures\":[{\"core:sample_start\":0,\"core:frequency\":%lu}],\"annotations\":[]}\n",
                  (unsigned long)r->rate, strrchr(data_path, '/') + 1, (unsigned long)r->hz);
    fclose(meta);
}

static void storage_task(void *unused)
{
    (void)unused;
    for (;;) {
        request_t r;
        xQueueReceive(wake, &r, portMAX_DELAY);
        report("Mounting SD card...");
        sd_pwr_ctrl_handle_t power = NULL;
        const sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = 4};
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.slot = SDMMC_HOST_SLOT_0;
        // Use the same SDMMC wiring and timing as the KSDIY launcher.
        host.flags &= ~(SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR);
        host.flags |= SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
        host.max_freq_khz = 10000;
        const sdmmc_slot_config_t slot = {.clk=43,.cmd=44,.d0=39,.d1=40,.d2=41,.d3=42,
                                        .width=1,.cd=SDMMC_SLOT_NO_CD,.wp=SDMMC_SLOT_NO_WP};
        const esp_vfs_fat_sdmmc_mount_config_t mount = {
            .max_files=2,.format_if_mount_failed=false,.disk_status_check_enable=true
        };
        sdmmc_card_t *card = NULL;
        esp_err_t err = sd_pwr_ctrl_new_on_chip_ldo(&ldo, &power);
        if (err == ESP_OK) {
            host.pwr_ctrl_handle = power;
            err = esp_vfs_fat_sdmmc_mount(SD_ROOT, &host, &slot, &mount, &card);
        }
        char path[96], detail[100];
        FILE *fp = NULL;
        uint8_t *write_buffer = NULL;
        if (err != ESP_OK) {
            snprintf(detail, sizeof(detail), "SD mount failed (%s)", esp_err_to_name(err));
            report(detail);
            ESP_LOGW(TAG, "%s", detail);
        } else if (r.kind == SD_LIST) {
            list_files();
        } else if (r.kind == SD_PLAY) {
            play_file(r.name);
        } else if (r.kind == SD_IMPORT_CHANNELS || r.kind == SD_EXPORT_CHANNELS) {
            channels_csv(r.kind == SD_IMPORT_CHANNELS);
        } else if (atomic_load(&wanted) == r.kind) {
            write_buffer = heap_caps_aligned_alloc(64, REC_CHUNK, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
            if (!write_buffer) report("Could not allocate the SD write buffer");
            else {
                fp = open_recording(&r, path, sizeof(path));
                if (!fp) {
                    snprintf(detail, sizeof(detail), "SD file creation failed (%s)", strerror(errno));
                    report(detail);
                    ESP_LOGW(TAG, "%s", detail);
                }
            }
        } else report("SD recording cancelled");

        if (fp) {
            bool ok = r.kind != REC_WAV || wav_header(fp, 0);
            int write_error = ok ? 0 : errno;
            const char *stage = "WAV header";
            uint32_t bytes = 0;
            atomic_store(&overflow, false);
            if (ok && atomic_load(&wanted) == r.kind) {
                atomic_store(&active, r.kind);
                report(path);
            }
            while (ok && bytes < r.limit) {
                unsigned index;
                if (xQueueReceive(data_slots, &index, pdMS_TO_TICKS(40)) == pdTRUE) {
                    size_t size = blocks[index].size;
                    if (size > r.limit - bytes) size = r.limit - bytes;
                    memcpy(write_buffer, blocks[index].bytes, size);
                    xQueueSend(free_slots, &index, 0);
                    errno = 0;
                    size_t n = fwrite(write_buffer, 1, size, fp);
                    bytes += n;
                    ok = n == size;
                    if (!ok) {
                        stage = "data";
                        write_error = errno;
                    }
                } else if (!atomic_load(&active) && !atomic_load(&producers)) break;
            }
            atomic_store(&active, REC_OFF);
            while (atomic_load(&producers)) vTaskDelay(1);
            unsigned index;
            while (xQueueReceive(data_slots, &index, 0) == pdTRUE) xQueueSend(free_slots, &index, 0);
            if (r.kind == REC_WAV && !wav_header(fp, bytes & ~1u) && ok) {
                ok = false;
                stage = "WAV finalization";
                write_error = errno;
            }
            if (fclose(fp) != 0 && ok) {
                ok = false;
                stage = "flush/close";
                write_error = errno;
            }
            if (!ok) {
                snprintf(detail, sizeof(detail), "SD %s write failed (%s)", stage,
                         strerror(write_error ? write_error : EIO));
                report(detail);
                ESP_LOGW(TAG, "%s after %lu bytes", detail, (unsigned long)bytes);
            } else if (atomic_load(&overflow)) report("SD too slow. Saved partial recording.");
            else if (!bytes) report("Recording saved with no samples");
            else {
                if (r.kind == REC_IQ) write_sigmf(path, &r);
                report(path);
            }
        }
        free(write_buffer);
        if (card) esp_vfs_fat_sdcard_unmount(SD_ROOT, card);
        if (power) sd_pwr_ctrl_del_on_chip_ldo(power);
        atomic_store(&wanted, REC_OFF);
    }
}
void recorder_init(void)
{
    mutex = xSemaphoreCreateMutex();
    blocks = heap_caps_malloc(sizeof(*blocks) * REC_SLOTS, MALLOC_CAP_SPIRAM);
    free_slots = xQueueCreate(REC_SLOTS, sizeof(unsigned));
    data_slots = xQueueCreate(REC_SLOTS, sizeof(unsigned));
    wake = xQueueCreate(1, sizeof(request_t));
    if (!mutex || !blocks || !free_slots || !data_slots || !wake) { wake = NULL; return; }
    for (unsigned i = 0; i < REC_SLOTS; i++) xQueueSend(free_slots, &i, 0);
    if (xTaskCreate(storage_task, "ksdr_sd", 5120, NULL, 5, NULL) != pdPASS) { wake = NULL; return; }
    report("Ready. Files are saved under /sdcard/KSDR.");
}

bool recorder_busy(void)
{
    // The writer clears wanted only after closing files and unmounting the card.
    return atomic_load(&wanted) != REC_OFF;
}
