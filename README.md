# Gran Turismo PSP QoL

Source patches for the stock Gran Turismo PSP Arcade project. Select any combination when staging the build.

- **Rotating Dealers** keeps the scheduled dealers and fills the lineup to the selected count (6, 8, 10, or 12) from upcoming rotation groups, skipping repeated display makers. The stock dealer notice uses the same rotation loader. The dealer screen uses two rows with horizontal scrolling for larger lineups.
- **Auto Grid** selects eight total cars in Arcade Single Race when the exact layout is in the validated list, the boot reports enough grid memory, and the engine accepts a fifth reservation. All other layouts use four. Both directions of Città di Aria always use four.

- **Garage Sorting** alphabetizes the manufacturer folders in the garage and car collection by displayed manufacturer name.

## Stage the source

With Python 3, Git, tar, patch, and a local [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) checkout containing commit `212cac08c01b4832234a120abcb47b4e693870d1`:

```sh
python3 stage.py /path/to/OpenAdhoc ./staged --dealer-count 6
python3 stage.py /path/to/OpenAdhoc ./staged-both --dealer-count 12 --auto-grid --garage-sorting
```

Supply `--validated-course LABEL` once per tested stock layout. Forward and reverse labels are independent. The list defaults to empty. Benchmark against a four-car baseline on the same PSP and clock before adding a label. Include starts, crowded views, dirt effects where applicable, and consecutive race loads.

## Build status

The staging tool produces source only. The next packaging step is to compile `src/projects/gt5m/arcade/arcade.yaml` with [GTAdhocToolchain](https://github.com/Nenkai/GTAdhocToolchain/tree/3fecc2ed58e5d46135b2f94d2ce5d3fa8fb7dba0) and replace `projects/gt5m/arcade/arcade.adc` in a compatible stock volume. Dealer layout and navigation still need an in-game check.

Auto Grid also needs a standalone port of the 1.1.1 native grid support, the boot memory setup that publishes `race_grid`, and the corresponding race and replay display support. The current source stays at four with a stock engine. No track has been qualified for eight cars, and there is no installable ISO patch yet.

## Credits

The patches target [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) by Nenkai and contributors. Auto Grid adapts the Arcade reservation check and race setup from [Memetrix's Gran Turismo PSP Career 1.1.1 source](https://github.com/Memetrix/gran-turismo-psp-career/releases/tag/v1.1.1). The source patches are distributed under [GPL-3.0](LICENSE).

## Browser patcher

Serve the repository's `docs/` directory with a static server, for example
`python3 -m http.server --directory docs 8000`, and open
[localhost:8000](http://localhost:8000/). This directory also works as a GitHub Pages source.

Publish a direct xdelta from the stock ISO for each supported revision and selection. The selection keys are
`dealers-6`, `dealers-8`, `dealers-10`, and `dealers-12`. Include `auto-grid` and `garage-sorting` for those options. Join all selected keys in alphabetical order with `+`. The dropdown defaults to 6. Uncheck Rotating Dealers to keep the stock four-dealer rotation. Generate browser-compatible deltas without secondary
compression or an application header using `xdelta3 -e -S none -A -s stock.iso modified.iso output.xdelta`.
Put each delta under `docs/patches/` and add an entry to `docs/releases.js` with these fields:

| Field | Value |
| --- | --- |
| `features` | Selection key |
| `inputBytes`, `outputBytes` | Exact ISO sizes in bytes |
| `inputCrc32`, `outputCrc32` | Uppercase, eight-digit ISO CRC32 values |
| `patchPath`, `patchBytes`, `patchSha256` | Relative xdelta URL, exact size, and lowercase SHA-256 |
| `outputName` | Suggested patched ISO filename |

The catalog is empty until playable standalone deltas are built. The worker verifies the input, delta, and output locally.
The [Rom Patcher JS decoder](https://www.marcrobledo.com/RomPatcher.js/) is bundled under its MIT license in
`docs/vendor/rompatcher/`.
