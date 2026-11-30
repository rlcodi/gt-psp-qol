# Auto Grid build

The standalone PRX adapts the eight-car engine tables and hooks from [Gran Turismo PSP Career 1.1.1](https://github.com/Memetrix/gran-turismo-psp-career/releases/tag/v1.1.1). The C sources are MIT-licensed. The loader and Adhoc changes are under the repository’s GPL-3.0 license.

This build targets the original USA v2.00 ISO with CRC32 `1EADB6B4`. The native module checks the game’s executable and memory before installing the eight-car hooks. The Arcade script follows Career 1.1.1’s grid rule. Both directions of Città di Aria always use four. Other layouts use eight when the extended-grid engine is available.

## Build components

- Build the PRX with `make -C native/auto_grid` using a PSP SDK on your PATH.
- Stage OpenAdhoc using `stage.py --auto-grid`. Use `--validated-course LABEL` to restrict a test build to specific layouts. Without an override, staging uses Career’s default rule.
- Compile the staged Arcade, Race, and RaceBoard8 projects plus `scripts/gt5m/bootstrap_phase2.ad` and `projects/gt5m/race/QuickArcadeRootImpl.ad`. Install their ADC outputs at the corresponding paths in the unpacked stock volume.
- Use the Career 1.1.1 source archive’s `build_race_board_layout.write` and `build_race_position_glyphs.generate` functions to create the race board and position graphics from the extracted retail files. Pass the retail and output paths explicitly, and set `gpb_texture.ORIG` to the retail extraction folder before generating glyphs.
- Repack with the pinned GTPSPVolTools source after applying [stock-volume-packer.patch](stock-volume-packer.patch). Set `GTQOL_STOCK_VOLUME` to the original GT.VOL, `GTQOL_STOCK_ENTRIES` to the original unpacker’s `files.txt`, and `GTQOL_CHANGED_FILES` to a newline-separated list of modified retail paths relative to the unpacked volume. New paths are handled automatically. Keep tool-generated listings outside the tree being packed.

The following commands wrap the decrypted retail executable and assemble a **private test ISO**. The packager needs Python 3.11+ and `pycdlib`.

```sh
python3 native/auto_grid/inject_loader.py retail.elf --out wrapped.elf
python3 native/auto_grid/package_test_iso.py stock.iso GT.VOL wrapped.elf \
  native/auto_grid/gtpspqol_grid.prx auto-grid-test.iso
```

Use `--keep-title` to retain the retail title when building a release ISO.

## Testing status

The PRX and Adhoc projects compile, the loader passes its exact retail ELF and rollback checks, and the host starting-position test passes. The assembled ISO and its repacked volume were reopened and the changed components verified.

On a real PSP running ARK, Trial Mountain started with four cars with high memory off and eight cars with it on. Città di Aria started with four even with high memory on. The eight-car Trial Mountain replay also worked on the PSP. See [Auto Grid setup on PSP](../../README.md#auto-grid-setup-on-psp) for the ARK-4 high-memory rule. The copied course cap is the rule used by Career 1.1.1. See [release packaging](../../BUILD.md#package-a-release) to register the delta with the web patcher.
