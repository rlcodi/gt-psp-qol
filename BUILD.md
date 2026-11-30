# Build and release GT-PSP-QoL

## Preview the web patcher

To preview the patcher locally, run this from the repository root:

```sh
python3 -m http.server --directory docs 8000
```

Then open <http://localhost:8000/>.

## Stage the source patches

Staging requires Python 3, Git, `tar`, `patch`, and an [OpenAdhoc](https://github.com/Nenkai/OpenAdhoc) checkout containing commit `212cac08c01b4832234a120abcb47b4e693870d1`. Run:

```sh
python3 stage.py /path/to/OpenAdhoc ./staged --dealer-count 6
python3 stage.py /path/to/OpenAdhoc ./staged-all --auto-grid --garage-sorting --dealer-count 12
```

Compile `src/projects/gt5m/arcade/arcade.yaml` with [GTAdhocToolchain](https://github.com/Nenkai/GTAdhocToolchain/tree/3fecc2ed58e5d46135b2f94d2ce5d3fa8fb7dba0), then replace `projects/gt5m/arcade/arcade.adc` in a compatible stock game volume.

## Build an ISO

Use [GTPSPVolTools](https://github.com/Nenkai/GTPSPVolTools/tree/6d7c74fe07b87bbd4e62fa81a316ab4bbfa4aba6) to unpack `GT.VOL` from the stock USA v2.00 ISO. With Python 3.11+ and `pycdlib` installed:

```sh
python3 build_dlc_colors.py stock.iso /path/to/unpacked-vol /path/to/GTPSPVolTools/GTPSPVolTools/VolumeCrypto.cs modified.iso
```

For a menu patch, pass the compiled project with `--arcade-adc /path/to/arcade.adc`. Add `--without-dlc` for a build without the DLC colors. For builds that include Auto Grid, follow the [native build instructions](native/auto_grid/README.md).

## Package a release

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
