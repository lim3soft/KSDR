# KSDR 0.5.9-voice

Install `ksdr.bin` through **BSVV Launcher → App Library**. Check **Settings → About** for the version. The release includes the channel library, microSD playback, panorama, WebSDR updates and RTL-TCP. See **RECEIVER.md** for operating instructions, **DIGITAL.md** for decoder scope, and **BUILD.md** for verification and limitations.

The source archive contains the pinned mbelib checkout and license notices. To reproduce the voice build, activate ESP-IDF 5.5.5 and run `./tools/build-local-voice.sh ./mbelib`. Standalone flashing uses the generated addresses under `standalone`.
