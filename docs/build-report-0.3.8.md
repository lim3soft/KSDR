# KSDR 0.3.8 DMR activity

KSDR tracks detected DMR voice bursts on both time slots while the DMR decoder is selected. The main receiver and Digital panel show both independently of audio routing. The decoder extends the activity indication for about half a second to expose short bursts. Retuning resets the DMR decoder state.

The standard app image has digital signalling and LoRa packet support. The optional external vocoder is required for clear DMR, half-rate NXDN and P25 Phase 1 speech. The standard image omits that codec. YSF support covers signalling metadata.

The firmware built with ESP-IDF 5.5.5. The host decoder fixture exercised recorded DMR and the UI fixture exercised both activity indicators. Real RF and onboard speaker audio remain unverified for this build.
