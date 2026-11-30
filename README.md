# GT-PSP-QoL

[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)
[![AI-assisted development](https://img.shields.io/badge/AI-assisted%20development-blueviolet.svg)](#credits)
[![Platform: PlayStation Portable](https://img.shields.io/badge/Platform-PlayStation%20Portable-2E6DB4)](#patch-options)

Choose small quality-of-life changes for Gran Turismo on PSP. The patches use the original cars, tracks, and events.

**[Open the web patcher](https://rlcodi.github.io/gt-psp-qol/)**

**In development.** The standalone Official DLC Colors patch is available for USA v2.00 (CRC32 `1EADB6B4`). Other options and combinations are pending.

## Patch options

- **Auto Grid** uses eight total cars in Arcade Single Race on tested layouts with extended-grid support. All other layouts, including both directions of Città di Aria, use four.
- **Garage Sorting** sorts manufacturer folders alphabetically by their displayed names in the garage and car collection.
- **Official DLC Colors** adds the five original US car pack colors for existing cars to regular dealerships at stock prices. The European pack is pending.
- **Rotating Dealers** expands the regular lineup to 6, 8, 10, or 12 dealers by filling extra slots from upcoming rotations.

## Using the browser patcher

Open the [web patcher](https://rlcodi.github.io/gt-psp-qol/) and choose your options. All four options are selected by default, with Rotating Dealers set to eight. Uncheck Rotating Dealers to keep the stock four-dealer rotation.

To use the current patch, leave only **Official DLC Colors** checked. Choose your unmodified USA v2.00 ISO, select **Apply patch**, and download the patched ISO. The browser verifies and patches the ISO on your device. You can also [download the xdelta](docs/patches/gt-psp-qol-dlc-colors-usa-v2.xdelta) and apply it with `xdelta3`. The delta has been reapplied and the dealer lists re-extracted and checked. In-game purchase and hardware testing are pending.

## Building from source

To preview the patcher locally, run this from the repository root:

```sh
python3 -m http.server --directory docs 8000
```

Then open <http://localhost:8000/>.

Staging requires Python 3, Git, `tar`, `patch`, and an [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) checkout containing commit `212cac08c01b4832234a120abcb47b4e693870d1`. Run:

```sh
python3 stage.py /path/to/OpenAdhoc ./staged --dealer-count 6
python3 stage.py /path/to/OpenAdhoc ./staged-all --auto-grid --garage-sorting --dealer-count 12
```

Compile `src/projects/gt5m/arcade/arcade.yaml` with [GTAdhocToolchain](https://github.com/Nenkai/GTAdhocToolchain/tree/3fecc2ed58e5d46135b2f94d2ce5d3fa8fb7dba0), then replace `projects/gt5m/arcade/arcade.adc` in a compatible stock game volume.

### Building Official DLC Colors

Use [GTPSPVolTools](https://github.com/Nenkai/GTPSPVolTools/tree/6d7c74fe07b87bbd4e62fa81a316ab4bbfa4aba6) to unpack `GT.VOL` from the stock USA v2.00 ISO. With Python 3.11+ and `pycdlib` installed:

```sh
python3 build_dlc_colors.py stock.iso /path/to/unpacked-vol /path/to/GTPSPVolTools/GTPSPVolTools/VolumeCrypto.cs modified.iso
```

### Build status

- Rotating Dealers and Garage Sorting have been staged successfully. The menus still need in-game testing.
- Auto Grid still needs the standalone native grid code, boot memory setup, and race and replay display support. A stock engine falls back to four cars.
- The tested layout list starts empty. Use `--validated-course LABEL` for each stock layout that passes a four-versus-eight comparison on the same PSP at the same clock. Check each direction independently, including crowded starts, dirt effects where applicable, and consecutive race loads.

<details>
<summary>Packaging a release</summary>

Create a delta directly from the stock ISO for each supported combination and revision:

```sh
xdelta3 -e -S none -A -s stock.iso modified.iso output.xdelta
```

Place the delta in `docs/patches/` and register it in [docs/releases.js](docs/releases.js). Use `auto-grid`, `dlc-colors`, `garage-sorting`, or a dealer key (`dealers-6`, `dealers-8`, `dealers-10`, `dealers-12`). Join selected keys alphabetically with `+`.

| Field | Value |
| --- | --- |
| `features` | Selection key |
| `inputBytes`, `outputBytes` | Exact ISO sizes in bytes |
| `inputCrc32`, `outputCrc32` | Uppercase eight-digit ISO CRC32 values |
| `patchPath`, `patchBytes`, `patchSha256` | Relative delta path, exact byte size, and lowercase SHA-256 |
| `outputName` | Suggested patched ISO filename |

</details>

## Credits

- Nenkai and contributors’ [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) provides the reconstructed game scripts.
- Memetrix’s [Gran Turismo PSP Career 1.1.1](https://github.com/Memetrix/gran-turismo-psp-career/releases/tag/v1.1.1) is the basis for the Auto Grid reservation check and race setup.
- Marc Robledo’s [Rom Patcher JS](https://www.marcrobledo.com/RomPatcher.js/) provides the browser decoder. [MIT license](docs/vendor/rompatcher/LICENSE)
- The source patches are licensed under [GPL-3.0](LICENSE). Development and test tooling used AI assistance.
