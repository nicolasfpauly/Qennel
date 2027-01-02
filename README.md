# Qennel 3.4.0 · Developer Preview · Build 142

Plugins, presets, audio and screen capture for the original OP-1 running Hundekraft. Apple Silicon · macOS 13+

[Download the packaged 2.5.1 release for Apple Silicon](https://github.com/nicolasfpauly/Qennel/releases/download/v2.5.1/Qennel-2.5.1-macOS-arm64.zip) · [Screenshots and quick start](https://nicolasfpauly.github.io/Qennel/)

<img src="docs/plugins.png" width="640" alt="Qennel plugin manager">

[Plugin field guide](https://nicolasfpauly.github.io/Qennel/knl/) · [Capture](#capture) · [Local MCP server](#local-mcp-server)

### Send sequences over USB MIDI

Build 142 is available from source. Build with `sh build.sh` on an Apple Silicon Mac with Xcode Command Line Tools and Python 3. Open the app from `build/Qennel.zip`.

1. Connect an original OP-1 in normal USB MIDI mode with a Hundekraft build that supports live sequencer presets.
2. Go to **presets → seq**. Open an Endless or Finger pattern for synth or drum, or tick several saved sequences.
3. Choose **send to op-1**. Review the names and any replacements, then confirm. Sending the editor pattern does not save a new iCloud copy.
4. Qennel checks the transfer result and reads the device list again. **On OP-1** in MIDI mode means the side, sequencer and name match. To compare file contents, use Disk mode.

[![Endless sequence editor in Qennel](docs/sequencers.png)](https://nicolasfpauly.github.io/Qennel/#sequences)

### Tape and library

Explore [Audio](https://nicolasfpauly.github.io/Qennel/#audio). Choose **demo** to try it offline. On the original OP-1, press Shift + COM, then T3 for Disk.

- **Tape** plays the four tracks together. Mute or solo tracks, select a clip to preview it or drag it to Finder. Tape is read-only. Qennel loads waveforms progressively and caches peaks on your Mac.
- **Library** lists sounds from library.knl, including nested Files folders. Choose a destination folder to import WAV or AIFF files. Eject the volume before leaving Disk mode.
- Drag the dividers to resize the panels. Double-click a divider to reset it.

[![Qennel showing four tape tracks in demo mode](docs/audio.png)](https://nicolasfpauly.github.io/Qennel/#audio)

**Storage** reads the Hundekraft inventory, including memory reporting on HK 3.4 beta 32. Refresh to check free flash, tape and album sizes, samples, undo and estimated recording capacity across tapes. It does not erase data or change the six-minute tape length.

**Storage 2.0 · Qennel 2.5** (demo data). Compare flash usage, plugin RAM, declarations and cold memory alongside estimated recording time. The free space in the plugin pool is the unused part of its boot reservation.

[![Qennel Storage in light mode showing device storage, memory pools, recording capacity and plugin files by category](docs/storage.png)](docs/storage.png)

## Controls

Choose **demo** to explore without connecting. For a live session, connect one OP-1 over USB MIDI. Drop a plugin onto Qennel to review it.

<details>
<summary>Catalogue, setup and troubleshooting</summary>

### Oplug catalogue

Open **plugins → oplug** to browse the live [Oplug catalogue](https://oplug1.dev/). Switch between thumbnail cards and a list. Qennel remembers your view. Search with **⌘F**, filter by category or target firmware, and sort by latest update, name or downloads. The firmware filter follows the author's listing. It does not guarantee compatibility with your installed firmware.

Click a name or thumbnail for details. **+ queue** fetches the selected file into memory, checks the published size and SHA-256, then validates the plugin before adding it to the queue. For releases with several files, choose the format in the inspector. Qennel supports `.knl` and `.opmod` installation. OP-1r `.op1p` entries are browse-only.

Browsing requires internet access. Oplug counts file requests as downloads. Only install plugins from authors you trust. Queuing a file does not send it to your OP-1.

### Field guide and plugin inspector

Open **guide** to switch between **nfp’s knls** and the [Hundekraft Field Guide](https://hk-original-guide-nfp-34.nicolasfpauly.chatgpt.site/) inside Qennel. Press **⌘F** to search. Each guide keeps its own reading position while the app is open. The KNL guide is bundled with the app. The Field Guide needs an internet connection on the first visit. Qennel caches the last successful download for offline reading. The reader has no access to Qennel’s MIDI or firmware controls.

In **plugins**, click a plugin name to see its description and any available screenshot.

### Plugin queue

Choose **demo** to explore a simulated inventory without sending MIDI. For a live connection, plug in one original OP-1 over USB in normal mode and choose **connect op-1**.

- Double-click a trusted `.knl` file in Finder or drop it onto Qennel to add it to the queue. Review the queue before installing. Opening a file does not send it to the OP-1.
- Look for the two circles and blue **knl** label in Finder. If the icon still shows a question mark after updating Qennel, relaunch Finder.
- Choose **disable** to keep a plugin on disk. The setting is saved immediately and takes effect on restart, even if you cancel the restart.
- Tick individual files or select all visible files. Selections persist across searches. Review every path in **uninstall** before confirming the batch. Built-ins are protected.
- To uninstall and install in one operation, tick the files to remove and drop the new `.knl` into the window. The combined action shows the full plan and replaces a matching destination once. Remove the queued file to uninstall only. All changes are staged in one session.
- Press **T1** on the device to apply file changes and restart, or **T2** to cancel. Keep copies of files you may want to reinstall.

### Opus mods on Hundekraft

Double-click an `.opmod` in Finder, drag it into Qennel or use **+ install plugin**. Review it alongside `.knl` files. Connect in normal USB MIDI mode, review destinations and confirm on the OP-1 with T1. T2 cancels. Qennel checks the Workshop foreign plugin capability and uses opus/ for user files, updating a bundled copy in content/ in place. HK 3.4 beta 27 accepts up to Opus core 2.58. Check the load status after restart for unsupported features or missing libraries.

### Original Opus 2 firmware only

With no HK session active, queue only mods and choose **opus 2 disk…** for up to 16 trusted `.opmod` files (8 MiB total). Use an original OP-1 running Opus 2 in USB **DISK** mode. This is separate from Hundekraft MIDI installation. Exit demo and clear any KNL queue first.

Qennel checks the OPMD v1 header, length, CRC, manifest ID and requested core against the last Opus load report. A stale report cannot prove which firmware is currently running. Check the firmware before confirming the list of writes to `mods`. A matching ID keeps its existing filename. Replacements are backed up in `~/Library/Application Support/Qennel/Opus Backups/`. No firmware is flashed. Eject in Finder and restart after verification. If interrupted, check the files before retrying. Earlier writes may have completed. Experimental, pending hardware testing.

**Open guide** in the plugin inspector jumps to the matching entry in nfp’s knls when available.

### Import OP-1 presets

Choose **presets → + import .aif**, drop files onto Qennel or use Finder → Open With → Qennel. Synth, sampler and drum presets with OP-1 metadata are queued for this session. The engine and embedded name determine the destination. Review the list and choose **send to op-1**. Confirm additions and replacements after the inventory check. Existing sampler presets are protected. Plain audio files are not presets.

### Synth presets

Use the installed and not installed filters to narrow the engine list. Demo mode lets you try both filters offline.

Browse 500 Workshop presets and 28 Shanti presets, save favourites or select an engine and choose **generate** to create a local preset. Use the play icon or space to audition a sound. The up and down arrows play the previous or next preview in the filtered list. Previews run locally without FX or LFO and may differ from hardware.

1. Connect the OP-1 in normal USB mode with compatible Hundekraft firmware. Open **presets** and choose **refresh** to read the inventory.
2. **on op-1** matches the synth folder and preset name. Settings may differ. **missing** means the synth is installed and the name was not found. **no synth** and **conflict** are excluded from automatic selection.
3. **select ready** replaces the entire selection with missing presets in the filtered list. **select loaded** adds visible presets for installed synths, including existing names. Manual selections persist across filters.
4. Choose **send to op-1** and review additions and replacements. Qennel checks the inventory again before writing. Large transfers use batches of up to 64 presets. A failed batch can leave earlier presets installed. Refresh before retrying an unconfirmed transfer.

Demo mode uses a simulated inventory. Live transfer and inventory matching have been tested in simulation and still need hardware verification.

### MIDI connection troubleshooting

Qennel reads CoreMIDI endpoint, entity and device names/model, accepts common OP-1 port names, rejects OP-1 field and ambiguous port pairs, and reconnects the source after a restart. If discovery fails, the interface lists online MIDI input and output labels. If USB MIDI is detected but HELLO times out, check that the OP-1 is in normal mode with compatible Kennel firmware (not USB host or disk mode).

</details>

### Capture

Connect the original OP-1 in normal USB MIDI mode. Open **capture** and choose **queue capture.knl 0.2.0** if the plugin is missing or outdated. Review the queue in **plugins**, apply it and press **T1** on the OP-1. Once it restarts, check that Capture is loaded.

- Choose **capture screen** and **save png** for a still.
- Choose **live** for a rolling preview. Frame rate depends on the display content and available MIDI bandwidth.
- Choose **record gif**, stop recording and select **save gif**. Live view and GIF recording are experimental and require Capture 0.2.0.

<details>
<summary>Developer tools and firmware</summary>

### Profiles and updates · 3.2 dev

Open **plugins → profiles & updates** with an inventory or in demo. Choose enabled plugins, name the setup and save. Review the changes before applying. HK saves the switches immediately. T1 confirms the restart and T2 postpones it. Other plugins are left alone.

The panel checks current Hundekraft files on Oplug and the latest GitHub releases for Carlton, Qatsi, Shanti, Transfer, Jackpot and Ploc. Only numeric versions are ordered. Check the author, firmware and version before installing. The queue accepts verified Oplug files or missing KNL copies from a verified session’s plugins folder. A profile records versions but does not pin downloads or infer hidden dependencies.

### Local MCP server

In **developer**, choose **connect mcp** to register Qennel with the local Codex CLI. For another trusted MCP client, configure a stdio server using the executable inside the installed bundle.

```sh
/Applications/Qennel.app/Contents/MacOS/Qennel --mcp
```

Try asking Codex to list the loaded plugins or capture the current screen. The server runs locally and exposes no public endpoint.

| Task | Tools |
| --- | --- |
| Inspect the OP-1 | `get_device_status`, `get_firmware_version`, `list_plugins`, `get_device_logs` |
| Browse and verify sessions | `list_device_audio`, `backup_audio_session`, `list_audio_sessions`, `list_session_audio`, `verify_audio_session` |
| Export and analyse a session | `export_audio_stems`, `audit_audio_clips`, `make_audio_kit` |
| Review plugin options | `plan_plugin_ram`, `compile_local_plugin` |
| Get a PNG | `capture_screen` |
| Manage local builds | `list_firmware_builds`, `register_firmware_build`, `verify_firmware` |
| Review changes | `preview_migration`, `prepare_flash`, `get_flash_status`, `install_plugin` |

Use a session UUID as `id` for exports and clip checks. The audit compares exact mono PCM with indexed regions. Unmatched sounds may still be in use. For a drum kit, supply a lowercase `name` and up to 24 ordered 44.1 kHz library `paths` from `list_session_audio`. Optional `fit` shortens tails. For RAM estimates, give `kib` and an optional `keep` list. Estimates combine memory pools.

Only enable MCP builds in **developer** for a trusted local source, SDK and toolchain. This allows a connected client to run that compiler on the selected source, including later edits. Generated kits and builds stay in **developer → mcp inbox** until manually queued. No MCP tool sends them to the device.

A firmware version match uses the core CRC. Use `verify_firmware` to check the full local image. `prepare_flash` queues a review. Only the user can arm a flash in Qennel. `install_plugin` currently queues a Transfer 1.0.3 review for a compatible build. Use the Plugins tab for other KNL files.

### Firmware

- **Firmware Library** archives verified builds. Rebuilding requires the matching source, Python 3.14, Blackfin tools, R246 and HK 3.4 beta 25.
- **Flash Latest** opens a migration preview. A separate native confirmation arms a single attempt. USB bootloader identification, copying, ejection and reconnection are experimental and have not been validated on hardware. Use the read-only USB diagnostic first. Do not rename a drive to force detection. Back up your device independently.

</details>

## Install

Unzip Qennel and move the app to Applications. Back up your instrument before making changes.

## Credits

Qennel uses the Kennel USB MIDI SysEx protocol documented in [Hundekraft’s OP-1 Workshop](https://github.com/Hundekraft/op1-workshop/blob/main/op1push.js). This is an independent project. The app bundles [capture.knl](https://github.com/nicolasfpauly/hundekraft-mods/blob/main/dist/capture.knl). Supply your own firmware.

The preview engines include adapted Hundekraft sources. See [NOTICE](dsp/NOTICE) and [LICENSE](dsp/LICENSE). Reference images are listed in [WORKSHOP-SOURCES.txt](WORKSHOP-SOURCES.txt). Font licences are included in the fonts directory.

### Projects · development build 95

Choose **projects → + new project** in DISK mode to archive the original OP-1’s visible files on your Mac. Enter an optional BPM. Previous Qennel sessions appear automatically. Use **save new version** to capture the current device again. Each version reads the full device and verifies its contents. Identical local files can share APFS storage while remaining independent.

Select a version to see its four-track layout, preview up to 12 seconds or open it in Audio offline. **Restore to mac** verifies and exports to a new folder without writing to the OP-1. Plugin comparisons cover visible plugin files and require MIDI inventory. Demo projects and changes stay in memory until you quit.
