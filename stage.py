#!/usr/bin/env python3
"""Stage selected QoL patches on the pinned OpenAdhoc source."""
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

OPENADHOC_REV = "212cac08c01b4832234a120abcb47b4e693870d1"
PATCHES = Path(__file__).resolve().parent / "patches"
ARCADE = Path("src/projects/gt5m/arcade")
DEALER_DEFAULT = "/* QOL_DEALER_COUNT */ 6"
GRID_DEFAULT = "/* QOL_VALIDATED_COURSES */ nil"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("openadhoc", type=Path, help="OpenAdhoc Git checkout")
    parser.add_argument("output", type=Path, help="new directory for staged source")
    dealers = parser.add_mutually_exclusive_group()
    dealers.add_argument("--dealer-count", type=int, choices=(6, 8, 10, 12))
    dealers.add_argument("--six-dealers", dest="dealer_count", action="store_const", const=6,
                         help="alias for --dealer-count 6")
    parser.add_argument("--auto-grid", action="store_true")
    parser.add_argument("--garage-sorting", action="store_true")
    parser.add_argument("--validated-course", action="append", default=[], metavar="LABEL",
                        help="restrict eight cars to these layouts for a test build")
    args = parser.parse_args()

    features = [
        name for enabled, name in (
            (args.dealer_count, "six-dealers"), (args.auto_grid, "auto-grid"),
            (args.garage_sorting, "garage-sorting"),
        ) if enabled
    ]
    if args.auto_grid:
        features.extend(("auto-grid-boot", "auto-grid-display"))
    if not features:
        parser.error("select --dealer-count, --auto-grid, or --garage-sorting")
    courses = sorted(set(args.validated_course))
    if courses and not args.auto_grid:
        parser.error("--validated-course requires --auto-grid")
    for course in courses:
        if not re.fullmatch(r"[a-z0-9_]+", course):
            parser.error(f"invalid course label: {course!r}")
        if course in {"assisi_ps2", "r_assisi_ps2"}:
            parser.error("Città di Aria is capped at four cars in both directions")

    output = args.output.resolve()
    if output.exists() or args.output.is_symlink():
        parser.error(f"output already exists: {args.output}")
    if not output.parent.is_dir():
        parser.error(f"output parent does not exist: {output.parent}")

    try:
        with tempfile.TemporaryDirectory(dir=output.parent) as temp:
            tree = Path(temp) / "openadhoc"
            tree.mkdir()
            archive = Path(temp) / "src.tar"
            subprocess.run(
                ["git", "-C", str(args.openadhoc.resolve()), "archive",
                 "--format=tar", "-o", str(archive), OPENADHOC_REV, "src", "LICENSE"],
                check=True,
            )
            subprocess.run(["tar", "-xf", str(archive), "-C", str(tree)], check=True)
            for feature in features:
                subprocess.run(
                    ["patch", "-f", "-F", "0", "-p1", "-i", str(PATCHES / f"{feature}.patch")],
                    cwd=tree, check=True,
                )
            if args.dealer_count:
                dealer_root = tree / ARCADE / "DealerRoot.ad"
                source = dealer_root.read_text(encoding="utf-8")
                if source.count(DEALER_DEFAULT) != 1:
                    raise ValueError("the rotating dealer count marker is missing or repeated")
                dealer_root.write_text(
                    source.replace(DEALER_DEFAULT, str(args.dealer_count)), encoding="utf-8",
                )
            if args.auto_grid:
                board = PATCHES.parent / "native/auto_grid/raceboard8"
                shutil.copytree(board, tree / "src/projects/gt5m/raceboard8")
                top_root = tree / ARCADE / "TopRoot.ad"
                source = top_root.read_text(encoding="utf-8")
                if source.count(GRID_DEFAULT) != 1:
                    raise ValueError("the Auto Grid course marker is missing or repeated")
                restriction = json.dumps(courses) if courses else "nil"
                top_root.write_text(source.replace(GRID_DEFAULT, restriction), encoding="utf-8")
            output.mkdir()
            try:
                for child in tree.iterdir():
                    child.rename(output / child.name)
            except OSError:
                shutil.rmtree(output)
                raise
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"staging failed: {error}\n")

    staged = [f"dealers-{args.dealer_count}" if name == "six-dealers" else name for name in features if name not in {"auto-grid-boot", "auto-grid-display"}]
    print(f"Staged {', '.join(staged)} in {output}")


if __name__ == "__main__":
    main()
