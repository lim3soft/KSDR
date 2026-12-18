#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
enum { REC_OFF, REC_WAV, REC_IQ };
void recorder_init(void);
bool recorder_channels_csv(bool importing);
#define REC_FILES_MAX 24
#define REC_NAME_MAX 64
typedef struct { unsigned kind; uint32_t hz, rate; } recorder_replay_t;
bool recorder_list_request(void);
unsigned recorder_list(char names[][REC_NAME_MAX], unsigned capacity, uint32_t *revision);
bool recorder_play(const char *name);
void recorder_replay_stop(void);
bool recorder_replay_info(recorder_replay_t *info);
size_t recorder_replay_read(void *out, size_t cap, bool *ended);
bool recorder_start(unsigned kind, uint32_t hz, uint32_t rate);
bool recorder_clip(uint32_t hz, uint32_t rate);
void recorder_stop(void);
void recorder_feed(unsigned kind, const void *data, size_t size);
void recorder_status(char *out, size_t size);

bool recorder_busy(void);
