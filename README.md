# Qennel 2.2.10 · Developer Preview

Manage plugins on the original Teenage Engineering OP-1 running compatible Hundekraft firmware. Qennel runs offline on Apple Silicon Macs with macOS 13 or later. The interface is in English.

[Download Qennel 2.2.10 for Apple Silicon](https://github.com/nicolasfpauly/Qennel/releases/tag/v2.2.10) · [Screenshots and quick start](https://nicolasfpauly.github.io/Qennel/)

Choose **Qennel → settings → appearance** to follow macOS or select light or dark. Use **demo** to browse plugins and audition presets without connecting an OP-1.

## Build and run

Install Apple's Command Line Tools and Python 3, then run these commands from the repository root.

```sh
./build.sh
open build/Qennel.zip
```

Unzip Qennel.zip and move Qennel.app to Applications. The build uses Swift, AppKit, WebKit and CoreMIDI. It signs the app locally and runs a SysEx parsing check. The app is not notarised.

## Try it

Choose **demo** to explore a simulated inventory without sending MIDI. For a live connection, plug in one original OP-1 over USB in normal mode and choose **connect op-1**.

- Double-click a trusted `.knl` file in Finder or drop it onto Qennel to add it to the queue. Review the queue before installing. Opening a file does not send it to the OP-1.
- Look for the two circles and blue **knl** label in Finder. If the icon still shows a question mark after updating Qennel, relaunch Finder.
- Choose **disable** to keep a plugin on disk. The setting is saved immediately and takes effect on restart, even if you cancel the restart.
- Tick individual files or select all visible files. Selections persist across searches. Review every path in **uninstall** before confirming the batch. Built-ins are protected.
- To uninstall and install in one operation, tick the files to remove and drop the new `.knl` into the window. The combined action shows the full plan; a matching destination is replaced rather than deleted twice. Remove the queued file to uninstall only. All changes are staged in one session.
- Press **T1** on the device to apply file changes and restart, or **T2** to cancel. Keep copies of files you may want to reinstall.

## Synth presets

Browse 500 bundled Workshop presets, save favourites or select an engine and choose **generate** to create a local preset. Use the play icon or space to audition a sound. The up and down arrows play the previous or next preview in the filtered list. Previews run locally without FX or LFO and may differ from hardware.

1. Connect the OP-1 in normal USB mode with compatible Hundekraft firmware. Open **presets** and choose **refresh** to read the inventory.
2. **on op-1** matches the synth folder and preset name. Settings may differ. **missing** means the synth is installed and the name was not found. **no synth** and **conflict** are excluded from automatic selection.
3. **select missing** replaces the entire selection with missing presets in the filtered list. **select installed** adds visible presets for installed synths, including existing names. Manual selections persist across filters.
4. Choose **send to op-1** and review additions and replacements. Qennel checks the inventory again before writing. Large transfers use batches of up to 64 presets. A failed batch can leave earlier presets installed. Refresh before retrying an unconfirmed transfer.

Demo mode uses a simulated inventory. Live transfer and inventory matching have been tested in simulation and still need hardware verification.

## MIDI connection troubleshooting

Qennel reads CoreMIDI endpoint, entity and device names/model, accepts common OP-1 port names, rejects OP-1 field and ambiguous port pairs, and reconnects the source after a restart. If discovery fails, the interface lists online MIDI input and output labels. If USB MIDI is detected but HELLO times out, check that the OP-1 is in normal mode with compatible Kennel firmware (not USB host or disk mode).

## Developer Mode

- **Capture** saves a PNG from a compatible OP-1 display via the Kennel SHOT command.
- **Firmware Library** monitors a selected folder and archives verified NFP 4.9.0 builds. The included profile is metadata only. The optional rebuild pipeline needs a separate trusted NFP source workspace, Python 3.14, the Blackfin toolchain and verified R246 and HK 3.4 beta 25 inputs.
- **Flash Latest** opens a migration preview. A separate native confirmation arms a single attempt. USB bootloader identification, copying, ejection and reconnection are experimental and have not been validated on hardware. Use the read-only USB diagnostic first. Do not rename a drive to force detection. Back up your device independently.
- **MCP** runs locally over stdio. Launch the executable inside the app bundle with `--mcp` from a trusted client. The optional **connect mcp** button registers the server with a local Codex CLI. Clients can read the inventory, screen and device logs. Firmware and plugin requests queue a review in the app. Neither request authorises a device write.

## Verification

Run `node presets.cjs` and `node preset-send.cjs` for generation, inventory and transfer checks. Run `node test.cjs` with Node.js 24 to simulate batch removal, filtering, combined replacement/removal, cancellation and an aborted transfer. Run `node capture.cjs`, `node migration.cjs` and `node interface.cjs` for additional simulated checks. `test_mcp.py` is an optional integration test requiring a separate local build fixture. Hardware verification is still pending. Back up your OP-1 before testing.

## Credits

Qennel uses the Kennel USB MIDI SysEx protocol documented in [Hundekraft’s OP-1 Workshop](https://github.com/Hundekraft/op1-workshop/blob/main/op1push.js). This is an independent project. No firmware or plugin binaries are included.

The preview engines include adapted Hundekraft sources. See [NOTICE](dsp/NOTICE) and [LICENSE](dsp/LICENSE). Reference images are listed in [WORKSHOP-SOURCES.txt](WORKSHOP-SOURCES.txt). Font licences are included in the fonts directory.
