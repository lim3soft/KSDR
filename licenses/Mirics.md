# Mirics receiver integration

The RSP1 register plan and stream conventions in components/esp_rtl_sdr/private/rsp1.hpp and the associated USB integration are adapted from libmirisdr, copyright 2013 Miroslav Slugen and contributors, under GPL-2.0-or-later. See libmirisdr-COPYING.

- https://github.com/f4exb/libmirisdr-4/tree/fd0452e31264f065bb315e74313384ca4a121ef1/src
- https://github.com/BertoldVdb/libmirisdr-6/tree/154ff16594c61d48b759a96d81408e0de1eb95ff/src

KSDR replaces desktop USB I/O with ESP-IDF host transfers and uses a 252-pair signed 14-bit bulk format with adaptive scaling, fractional tuning with fixed modulus, relative gain and in-place CU8 conversion for its existing DSP. No SDRplay proprietary API or replacement dongle firmware is bundled. The original esp-rtl-sdr license remains in its component directory.
