#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool rtl_tcp_enable(bool enabled);
bool rtl_tcp_enabled(void);
bool rtl_tcp_connected(void);
void rtl_tcp_network(uint32_t address, uint32_t mask);
void rtl_tcp_feed(const uint8_t *data, size_t size);
