# Qennel

Manage plugins on the original Teenage Engineering OP-1 running compatible Hundekraft firmware. Qennel runs offline on Apple Silicon Macs with macOS 13 or later. The interface is in French.

## Build and run

Install Apple's Command Line Tools, then run these commands from the repository root.

```sh
./build.sh
open build/Qennel.zip
```

Unzip Qennel.zip and move Qennel.app to Applications. The build uses Swift, AppKit, WebKit and CoreMIDI. It signs the app locally and runs a SysEx parsing check. The app is not notarised.

## Try it

Choose **Démo** to explore a simulated inventory without sending MIDI. For a live connection, plug in one original OP-1 over USB in normal mode and choose **Connecter l’OP-1**.

- Drop a trusted `.knl` file onto the window to inspect it before installing or replacing it.
- Choose **Désactiver** to keep a plugin on disk. The setting is saved immediately and takes effect on restart, even if you cancel the restart.
- Tick individual files or select all visible files. Selections persist across searches. Review every path in **Désinstaller** before confirming the batch. Built-ins are protected.
- To uninstall and install in one operation, tick the files to remove and drop the new `.knl` into the window. The combined action shows the full plan; a matching destination is replaced rather than deleted twice. Remove the queued file to uninstall only. All changes are staged in one session.
- Press **T1** on the device to apply file changes and restart, or **T2** to cancel. Keep copies of files you may want to reinstall.

## Verification

Run `node test.cjs` with Node.js 18+ to simulate batch removal, filtering, combined replacement/removal, cancellation and an aborted transfer. Hardware verification is still pending. Back up your OP-1 before testing.

## Credits

Qennel uses the Kennel USB MIDI SysEx protocol documented in [Hundekraft’s OP-1 Workshop](https://github.com/Hundekraft/op1-workshop/blob/main/op1push.js). This is an independent project. No firmware or plugin binaries are included.
