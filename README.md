# MAJEL OS

A voice computer on a 2016 Samsung Galaxy S7 Edge. No app store, no apps: you say what you need, and it writes a small program for it. When you are done, the program is gone.

![Home screen, stopwatch, changed layout](shell/preview.png)

Named after Majel Barrett-Roddenberry, the voice of the ship's computer in Star Trek. Unofficial hobby project, not affiliated with Samsung, OpenAI or the owners of Star Trek.

> **Experimental, and built for exactly one phone.** Hashes, keys and partitions are pinned to a single SM-G935F (hero2lte). Do not flash this on your own device. You could make it unusable or lose your data.

## How it works

- The phone boots a Linux kernel with its own initramfs. There is no Android underneath while it runs.
- One service written in C reads touch and microphone and draws straight to the framebuffer (`boot/`).
- Speech becomes text on the phone (Whisper, Parakeet or tinyasr) or, if you choose so, at OpenAI.
- For "make me a stopwatch", a model writes a short Lua program. It is tried out unseen first, then runs in a separate, restricted process.
- "Make the numbers green, and bigger" replaces the program while its state, such as the running time, is kept.

## Security, honestly

There is no PIN. Anyone holding the phone can read the stored Wi-Fi password, the API key and the logbook. Use a separate API key with a low spending limit. Generating programs sends your text, and for changes also the current program, to OpenAI and costs money.

## Folders

| Folder | Content |
| --- | --- |
| `boot/` | Startup, service, display, touch, camera, image build |
| `engine/` | Lua runtime for the generated programs |
| `audio/` `stt/` `wifi/` | Sound and wake word, local transcription, network and API |
| `host/` | The computer's side: build, install and restore, USB link, setup |
| `apps/` | Small sample programs in C |
| `shell/` | The interface in the browser. Open `shell/MAJEL.html`, no phone needed. |
| `design/` | Start animation |
| `tests/` | Tests with synthetic data, most of them run the ARM64 code in QEMU |
| `tools/` | Probes for the hardware, preparation of libraries, the drawing of the ship |
| `third_party/` | quirc, QR code recognition |

`lab.py` talks to the running phone, `lab.py live` shows its display in a window on the computer (needs mpv). For Windows 10/11, `host/build-live-windows.py` puts together a folder that needs no installation. Phone backups, the signing key, build output and device reports stay on the development computer, see `.gitignore`.

## Building

```sh
python3 tests/lab_views.py   # sample programs in QEMU, needs clang, lld and qemu-user
bash shell/test.sh           # interface in WebAssembly and ARM64, pixel by pixel
bash engine/fetch.sh         # once, with network and podman
bash engine/build.sh         # Lua runtime for ARM64
```

A complete image cannot be built from this repository alone. It also needs a backup of the original phone partitions with their firmware, a signing key and the libraries prepared by `tools/prepare-*.sh`. The script messages and some notes are in German.

## License

[MIT](LICENSE) for the code in this repository. `third_party/quirc` keeps its own [ISC license](third_party/quirc/LICENSE).
