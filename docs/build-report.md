# KSDR 0.1.0 build report

The ESP32-P4 application, bootloader and partition table compiled successfully. The BSVV Launcher repository’s offline verifier accepted the application image, including the segment structure, checksum and appended SHA-256. A physical device was unavailable for flash, boot or RF validation.

| Item | Result |
|---|---|
| ESP-IDF | v5.5.5, commit `b774170ff46c393eeb5e495ea37936038d3f4f4f` |
| Compiler | Espressif RISC-V GCC 14.2.0, `esp-14.2.0_20260121` |
| SDK profile | ESP32-P4, minimum rev 3.1, default 400 MHz, 16 MiB flash, 80 MHz hex PSRAM |
| Application | 1,330,384 bytes, 68% of 4 MiB app partition free |
| Bootloader | 24,768 bytes |
| Partition table | 3,072 bytes |
| Build-time memory | 212,578 bytes DIRAM allocation reported by IDF size, including 109,112 bytes .bss. Runtime heap and load remain unmeasured. |
| Generated DSP tests | Four FFT windows, FM/AM/SSB/CW, opposite-sideband rejection, muted input and 48 kHz resampling at the five configured input rates |
| Upstream native driver host tests | Six suites passed, covering pure policy, profiles, multi-device, USB guard, Blog V4 band and R820T2 band logic |
| Live performance | Pending on-board measurements. No maximum stable sample rate, CPU load, frame rate or zero-loss assertion. |

The complete build emitted third-party deprecation warnings in esp-rtl-sdr and ESP Video. The IDF size tool also reported that `sram_seg` could not be assigned to a chip memory type. Treat the memory report as a linker summary.

## Generated standalone flash map

| Address | File |
|---|---|
| `0x2000` | `bootloader/bootloader.bin` |
| `0x10000` | `partition_table/partition-table.bin` |
| `0x20000` | `ksdr.bin` |

These offsets are for this project’s standalone partition layout. For launcher installation, upload only `ksdr.bin` to the app library and leave placement to BSVV. Follow [the acceptance guide](acceptance.md) before running any standalone flash command.

The firmware folder includes the actual `flash_args` and `flasher_args.json`. Relative to that folder, the generated command is:

```sh
python -m esptool --chip esp32p4 --port /dev/ttyUSB0 -b 460800 \
  --before default_reset --after hard_reset write_flash @flash_args
```

## Re-run host checks

```sh
./tests/run.sh
cmake -S components/esp_rtl_sdr/tests/host -B /tmp/ksdr-rtl-tests
cmake --build /tmp/ksdr-rtl-tests
ctest --test-dir /tmp/ksdr-rtl-tests --output-on-failure
```

The binary SHA-256 and test output are in `release/0.1.0`. Use the matching `build/ksdr.elf` to decode serial backtraces for this build.
