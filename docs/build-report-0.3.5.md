# KSDR 0.3.5 USB I/Q memory profile

KSDR uses four 8 KiB USB bulk buffers, compared with six 16 KiB buffers previously. This reduces USB DMA payload allocation from 96 KiB to 32 KiB. The driver still uses internal DMA-capable RAM for USB buffers. The 128 KiB read ring prefers PSRAM. The read-only path no longer allocates callback I/Q slots or queues. The ESP-IDF worker and its USB recovery handling remain active.

Driver bring-up failures now log the failing allocation when it occurs in the pull ring, bulk buffer pool or worker creation. The terminal logs DMA free space and its largest block, and the touchscreen shows the largest internal DMA block.

The ESP32-P4 image compiled using ESP-IDF 5.5.5. The host driver policy accepted the new buffer settings and the host UI fixtures passed. USB throughput and remaining board memory need hardware validation.
