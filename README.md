# FM-1 Transporter

[日本語](README-ja.md)

### ▶ [Open the web app](https://kurogedelic.github.io/FM-1-transporter/web/) (Chrome / Edge)

![Connection](docs/images/connection.png)

Read and write the flash of the **M-VAVE FM-1** (JieLi AC791N / WL82) from a computer, through a small RP2040/RP2350 board wired to the FM-1's USB lines.

## Hardware

Three wires only. **Do not connect VBUS**; the FM-1 runs on its battery.

| Board | D+ | D- | Status |
|---|---|---|---|
| Seeed XIAO RP2040 | D6 (GP0) | D7 (GP1) | ✅ Recommended |
| Raspberry Pi Debug Probe (UART connector) | TX (GP4) | RX (GP6) | ✅ Tested |
| Raspberry Pi Pico | GP0 | GP1 | ⚠️ Builds, untested |
| Raspberry Pi Pico 2 | GP0 | GP1 | ⚠️ Builds, untested. May need external 15 kΩ pull-downs on D+/D- (RP2350 E9) |
| Waveshare RP2350-USB-A / USB-C / USB-CM | GP12 | GP13 | ⚠️ Experimental, not recommended. Needs board mods (remove the 1.5 kΩ D+ pull-up, keep VBUS off the FM-1) and a firmware port |

All boards: GND to GND.

## Install

1. Download the UF2 for your board from [Releases](../../releases).
2. Hold BOOTSEL and plug the board in. Install the UF2 from the [web app](https://kurogedelic.github.io/FM-1-transporter/web/) (RP2040 boards), or copy it to the `RPI-RP2` drive.
3. Get `wl82loader.bin` from [jl-uboot-tool](https://github.com/kagaimiq/jl-uboot-tool). It is not included here; it is sent to the board's RAM when you use the tool.

## Use

**Web app** (Chrome or Edge): open **[https://kurogedelic.github.io/FM-1-transporter/web/](https://kurogedelic.github.io/FM-1-transporter/web/)** and follow the steps.

**CLI** (needs pyserial):

```bash
python3 tools/fm1t.py --loader wl82loader.bin info
python3 tools/fm1t.py --loader wl82loader.bin dump backup.bin
python3 tools/fm1t.py --loader wl82loader.bin write --package FM-1_vNN.fwsc --ref backup.bin --write
```

Without `--write`, `write` only checks. If the FM-1 has no working firmware, run `fm1t.py rekey`, then power the FM-1 on. See `fm1t.py --help` for the rest.

## BG02 badge (JieLi BR35 / AC707N)

**Not tested on a badge yet.** It builds; reading and writing have not been run on hardware.

The same Transporter and UF2 also read and write the **BG02** round LCD badge. Open the
**[BG02 page](https://kurogedelic.github.io/FM-1-transporter/web/bg02.html)** of the web app.

- Wiring: D+, D-, GND to the badge's D+/D- pads (XIAO RP2040: D6 = D+, D7 = D-).
- Loader: `br35loader.bin` from a jl-uboot-tool with BR35 support (e.g. HeikkiRadu's fork,
  `data/loaderblobs/usb/`). Not included here; it is sent to the board's RAM at run time.
- Boot mode: a badge running the custom firmware enters it when you hold a button for 8 s. A
  badge on stock firmware: **Key mode**, then power the badge on.
- Writes cover `0x1000`–`0xF7000` (firmware) and `0x126000`–`0x1F7000` (data) only. The header
  sector and the device data are never written. The web page writes `firmware-candidate.ufw`
  (`ufw[0x400:0x400+0xF7000]`).

```bash
python3 tools/fm1t.py --chip br35 --loader br35loader.bin dump bg02-backup.bin
python3 tools/fm1t.py --chip br35 --loader br35loader.bin br35-write firmware-candidate.ufw          # dry run
python3 tools/fm1t.py --chip br35 --loader br35loader.bin br35-write firmware-candidate.ufw --write --run
```

`br35-write` reads the whole flash twice and saves it as a backup before it writes anything.

## Build

pico-sdk 2.2.0, ARM GCC and CMake.

```bash
git submodule update --init
cmake -S . -B build -DPICO_SDK_PATH=$HOME/pico-sdk -DPICO_BOARD=seeed_xiao_rp2040
make -C build -j8 fm1_transporter
```

Pico: `-DPICO_BOARD=pico`. Pico 2: `-DPICO_BOARD=pico2`. Debug Probe: `-DFM1T_BOARD=debugprobe -DPICO_BOARD=pico`.

## Cautions

- Use at your own risk. Always keep a dump before writing.
- FM-1: only `0x4000`–`0x93000` is ever written (BG02: see above).
- After a session, power-cycle the FM-1 before using it over USB.
- Not affiliated with M-VAVE or JieLi.

[Architecture](docs/ARCHITECTURE.md) · [Protocol](docs/PROTOCOL.md) · [Dev log](docs/DEVLOG.md) · [AGENTS.md](AGENTS.md)

## License

MIT. Includes [Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB) (MIT). Some routines are ported from jl-uboot-tool (MIT).
