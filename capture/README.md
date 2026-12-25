# Screenshot beta

For an original OP-1 with the Hundekraft 3.4 beta 25 feature API. Experimental, pending a hardware test.

Install capture.knl in Qennel and restart the OP-1. Use normal USB mode. Close MIDI routing apps first. Refresh the inventory, open the desired screen on the OP-1, click Screenshot and choose a PNG destination.

This uses **polyphonic pressure on MIDI channels 15 and 16** for control and data. Keep those channels free and avoid MIDI thru. Never route this stream to another instrument. No notes or flash writes are needed for a capture. The plugin reserves about 156 KiB of RAM while loaded. Disable it and restart to reclaim that memory.

The plugin copies a live RGB565 overlay frame. Dimensions are 320 × 160, 376 × 188 or 400 × 200. Native takeover screens bypass overlays. A later toast, text editor or other overlay may be absent. This is a still image, not a continuous video feed.

## Build

Use the matching SDK and Blackfin toolchain from the Hundekraft workshop. From the Qennel root run:

    python3 "$KENNEL/tools/kennel/pack.py" capture -o capture.knl
    cc -O2 capture/test.c -o /tmp/check-frame
    node capture/test.cjs /tmp/check-frame
    node test.cjs
    sh build.sh

The host test compares every decoded pixel with generated RGB565 data for all three panel sizes and exercises damaged packets and retries. It does not simulate the device's USB queues.
