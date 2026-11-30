# GT-PSP-QoL

[![License: GPL-3.0](https://img.shields.io/badge/License-GPL--3.0-blue.svg)](LICENSE)
[![AI-assisted development](https://img.shields.io/badge/AI-assisted%20development-blueviolet.svg)](#credits)
[![Platform: PlayStation Portable](https://img.shields.io/badge/Platform-PlayStation%20Portable-2E6DB4)](#patch-options)

Choose small quality-of-life changes for Gran Turismo on PSP. The patches use the original cars, tracks, and events.

**[Open the web patcher](https://rlcodi.github.io/gt-psp-qol/)**

**Tested ISO: Gran Turismo PSP USA v2.00 only (CRC32 `1EADB6B4`).** All four options are available individually or together.

## Patch options

- **Auto Grid** uses eight total cars in Arcade Single Race with extended-grid support. Both directions of Città di Aria and systems without extended-grid support use four.
- **Garage Sorting** sorts manufacturer folders alphabetically by their displayed names in the garage and car collection.
- **Official DLC Colors** adds the five original US car pack colors and the white Corvette ZR1 from the limited-edition PSP bundle to regular dealerships at stock prices.
- **Rotating Dealers** expands the regular lineup to 6, 8, 10, or 12 dealers by filling extra slots from upcoming rotations.

## Using the browser patcher

Open the [web patcher](https://rlcodi.github.io/gt-psp-qol/) and choose your options. All four options are selected by default, with Rotating Dealers set to eight. Uncheck Rotating Dealers to keep the stock four-dealer rotation.

Choose your unmodified USA v2.00 ISO, select **Apply patch**, and download the patched ISO. The browser verifies and patches the ISO on your device. You can also [download the xdelta files](docs/patches) and apply a selected file with `xdelta3`.

## Auto Grid setup on PSP

Eight-car races need a PSP-2000 or later and custom firmware that makes extra memory available to the game. A PSP-1000 or a launch with high memory off uses four cars. Città di Aria uses four in both directions.

### Enable high memory from the ARK-4 menu

1. Exit the game and open **Custom Firmware Settings** from **Game** or **Extras** in the PSP menu, or from the Recovery Menu.
2. Set **Use Extra Memory** to **Forced**. The **Auto** setting normally leaves extra memory off for retail games.
3. Relaunch the patched ISO and check Trial Mountain in **Arcade → Single Race**.

**Forced** applies to other games too. Return it to your previous setting when you’re done, or use the game-specific rule below. [ARK-4 settings guide](https://github.com/PSP-Archive/ARK-4/wiki/Custom-Firmware-Settings)

### Enable high memory only for Gran Turismo USA

On ARK-4, this is the game-specific setup tested with GT-PSP-QoL:

1. Exit the game and back up `PSP/SAVEDATA/ARK_01234/SETTINGS.TXT` on the Memory Stick.
2. Set the Gran Turismo USA game ID’s high-memory rule to `UCUS98632, highmem, on`. Add that line if the file has no rule for the game. If it already has one, edit it in place. This game-specific rule can coexist with `always, highmem, off`.
3. Safely eject the Memory Stick and relaunch the patched ISO. Check the grid in **Arcade → Single Race**.

ARK applies the rule by game ID, so it also applies to the unmodified USA copy. To undo the change, remove the line you added or restore your backup.

## Testing status

- All 39 patch combinations were built and reapplied to the USA v2.00 ISO. The menus and purchases still need in-game testing.
- On a real PSP running ARK, Trial Mountain started with four cars when high memory was off and eight when it was on. Città di Aria started with four with high memory on. The eight-car Trial Mountain replay also worked on the PSP.

## Building from source

See [build and release instructions](BUILD.md) for local preview, source staging, ISO builds, and xdelta packaging.

## Credits

- Nenkai and contributors’ [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) provides the reconstructed game scripts.
- Memetrix’s [Gran Turismo PSP Career 1.1.1](https://github.com/Memetrix/gran-turismo-psp-career/releases/tag/v1.1.1) provides the upstream Auto Grid code.
- Marc Robledo’s [Rom Patcher JS](https://www.marcrobledo.com/RomPatcher.js/) provides the browser decoder. [MIT license](docs/vendor/rompatcher/LICENSE)
- The source patches are licensed under [GPL-3.0](LICENSE). Development and test tooling used AI assistance.
