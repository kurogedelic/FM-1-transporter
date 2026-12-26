# FM-1 Transporter

[English](README.md)

### ▶ [ウェブアプリを開く](https://kurogedelic.github.io/FM-1-transporter/web/)（Chrome / Edge）

![接続](docs/images/connection.png)

FM-1 の USB 信号線につないだ小型ボード（RP2040 / RP2350）を使い、PC から **M-VAVE FM-1**（JieLi AC791N / WL82）の Flash を読み書きするツールです。

## ハードウェア

配線は 3 本だけです。**VBUS は接続しないでください。** FM-1 は内蔵バッテリーで動作します。

| ボード | D+ | D- | 状態 |
|---|---|---|---|
| Seeed XIAO RP2040 | D6 (GP0) | D7 (GP1) | ✅ 推奨 |
| Raspberry Pi Debug Probe（UART コネクタ） | TX (GP4) | RX (GP6) | ✅ 動作確認済み |
| Raspberry Pi Pico | GP0 | GP1 | ⚠️ ビルドのみ、未検証 |
| Raspberry Pi Pico 2 | GP0 | GP1 | ⚠️ ビルドのみ、未検証。D+/D- に外付け 15 kΩ プルダウンが必要な場合あり（RP2350 E9） |
| Waveshare RP2350-USB-A / USB-C / USB-CM | GP12 | GP13 | ⚠️ 実験的・非推奨。基板の改造（D+ の 1.5 kΩ プルアップを外す、FM-1 に VBUS を出さない）とファームの移植が必要 |

どのボードも GND 同士をつなぎます。

## 導入

1. [Releases](../../releases) から使うボードの UF2 をダウンロードします。
2. BOOTSEL を押しながらボードを接続し、[ウェブアプリ](https://kurogedelic.github.io/FM-1-transporter/web/)から UF2 を書き込みます（RP2040 ボード）。`RPI-RP2` ドライブへのコピーでも構いません。
3. [jl-uboot-tool](https://github.com/kagaimiq/jl-uboot-tool) から `wl82loader.bin` を入手します。このリポジトリには同梱していません。ツール使用時にボードの RAM へ送られます。

## 使い方

**ウェブアプリ**（Chrome / Edge）: **[https://kurogedelic.github.io/FM-1-transporter/web/](https://kurogedelic.github.io/FM-1-transporter/web/)** を開き、手順に従います。

**CLI**（pyserial が必要）:

```bash
python3 tools/fm1t.py --loader wl82loader.bin info
python3 tools/fm1t.py --loader wl82loader.bin dump backup.bin
python3 tools/fm1t.py --loader wl82loader.bin write --package FM-1_vNN.fwsc --ref backup.bin --write
```

`--write` なしの `write` は確認のみです。FM-1 のファームが壊れている場合は `fm1t.py rekey` を実行してから FM-1 の電源を入れます。その他は `fm1t.py --help` を参照してください。

## BG02 バッジ(JieLi BR35 / AC707N)

**実機では未確認です。** ビルドは通りますが、吸い出しと書き込みは実機で試していません。

同じ Transporter と UF2 で、丸型液晶バッジ **BG02** も読み書きできます。ウェブアプリの
**[BG02 ページ](https://kurogedelic.github.io/FM-1-transporter/web/bg02.html)** を開いてください。

- 配線: D+、D-、GND をバッジの D+/D- パッドへ(XIAO RP2040: D6 = D+、D7 = D-)。
- ローダー: BR35 対応の jl-uboot-tool(HeikkiRadu 版など、`data/loaderblobs/usb/`)の `br35loader.bin`。
  このリポジトリには同梱していません。使うときにボードの RAM へ送ります。
- ブートモード: カスタムファームのバッジはボタンを 8 秒押すと入ります。純正ファームのバッジは
  **Key mode** を押してからバッジの電源を入れます。
- 書き込むのは `0x1000`〜`0xF7000`(ファーム)と `0x126000`〜`0x1F7000`(データ)だけです。ヘッダセクタと
  機器データには書きません。ウェブページは `firmware-candidate.ufw`(`ufw[0x400:0x400+0xF7000]`)を書きます。

```bash
python3 tools/fm1t.py --chip br35 --loader br35loader.bin dump bg02-backup.bin
python3 tools/fm1t.py --chip br35 --loader br35loader.bin br35-write firmware-candidate.ufw          # 確認のみ
python3 tools/fm1t.py --chip br35 --loader br35loader.bin br35-write firmware-candidate.ufw --write --run
```

`br35-write` は書き込む前にフラッシュ全体を 2 回読み、バックアップとして保存します。

## ビルド

pico-sdk 2.2.0、ARM GCC、CMake が必要です。

```bash
git submodule update --init
cmake -S . -B build -DPICO_SDK_PATH=$HOME/pico-sdk -DPICO_BOARD=seeed_xiao_rp2040
make -C build -j8 fm1_transporter
```

Pico は `-DPICO_BOARD=pico`、Pico 2 は `-DPICO_BOARD=pico2`、Debug Probe は `-DFM1T_BOARD=debugprobe -DPICO_BOARD=pico` を指定します。

## 注意事項

- 自己責任で使用してください。書き込む前に必ずダンプを保存してください。
- FM-1 で書き込むのは `0x4000`–`0x93000` だけです(BG02 は上の節を参照)。
- 作業後は、USB で使う前に FM-1 の電源を入れ直してください。
- M-VAVE・JieLi とは無関係です。

[Architecture](docs/ARCHITECTURE.md) · [Protocol](docs/PROTOCOL.md) · [Dev log](docs/DEVLOG.md) · [AGENTS.md](AGENTS.md)

## ライセンス

MIT。[Pico-PIO-USB](https://github.com/sekigon-gonnoc/Pico-PIO-USB)（MIT）を含みます。一部のルーチンは jl-uboot-tool（MIT）から移植しています。
