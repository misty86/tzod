"""Run a TZOD_ROYALE_TEST build in disposable working directories."""
import argparse
import csv
import shutil
import subprocess
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

GAME = Path(__file__).resolve().parents[1]


def run(exe, dest, seeds, workers, sounds, width=640, height=480):
    if not (sounds / "explosions/standard.ogg").is_file():
        raise FileNotFoundError("Pass the release data/sounds directory with converted OGG effects")
    if not seeds or min(seeds) < 1 or workers < 1:
        raise ValueError("Seeds, match count and workers must be positive")
    workers = min(workers, len(seeds))

    def worker(index):
        work = dest / f"worker{index}"
        data = work / "data"
        shutil.copytree(GAME / "data", data, ignore=shutil.ignore_patterns("music", "maps"))
        shutil.copytree(sounds, data / "sounds", dirs_exist_ok=True)
        (data / "maps").mkdir()
        shutil.copy(GAME / "data/maps/Королевская битва.map", data / "maps/check.map")
        shutil.copy(GAME / "balance.cfg", work)
        (data / "scripts/init.lua").write_text(
            'package.path="data/scripts/?.lua"\n'
            'require "autocomplete" require "func" require "vehicles" require "weapons" require "names"\n'
            'conf.sv_timelimit=0 conf.sv_fraglimit=0 conf.sv_speed=100\n'
        )
        (work / "config.cfg").write_text(
            f"r_askformode=false; r_fullscreen=false; r_width={width}; r_height={height}; "
            "sv_fps=60; s_musicvolume=-10000; s_volume=-10000;"
        )
        failed = []
        for seed in seeds[index::workers]:
            t = time.monotonic()
            result = work / "result.csv"
            try:
                subprocess.run([exe, str(seed)], cwd=work, check=True, timeout=240,
                               creationflags=subprocess.CREATE_NO_WINDOW)
                with result.open() as f:
                    rows = list(csv.DictReader(f))
                if ({int(r["seed"]) for r in rows} != {seed} or
                        {int(r["bot"]) for r in rows} != set(range(25))):
                    raise ValueError("Incomplete match")
            except (subprocess.SubprocessError, OSError, ValueError, KeyError) as error:
                failed.append(seed)
                print(seed, error, flush=True)
                if (work / "log.txt").exists():
                    shutil.copy(work / "log.txt", dest / f"{seed}.log")
                if result.exists():
                    result.rename(dest / f"{seed}.incomplete")
                continue
            result.rename(dest / f"{seed}.csv")
            print(seed, rows[0]["end"], round(time.monotonic()-t, 2), flush=True)
        return failed

    dest.mkdir(parents=True)
    shutil.copy(exe, dest / "test.exe")
    exe = dest / "test.exe"
    with ThreadPoolExecutor(workers) as pool:
        failures = [seed for group in pool.map(worker, range(workers)) for seed in group]
    if failures:
        raise SystemExit(f"Failed seeds: {sorted(failures)}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("dest", type=Path, help="New directory for workers and results")
    parser.add_argument("matches", type=int)
    parser.add_argument("workers", type=int)
    parser.add_argument("sounds", type=Path, help="Release data/sounds directory")
    parser.add_argument("--first", type=int, default=81001)
    parser.add_argument("--width", type=int, default=640)
    parser.add_argument("--height", type=int, default=480)
    args = parser.parse_args()
    run(args.exe.resolve(), args.dest.resolve(), range(args.first, args.first + args.matches),
        args.workers, args.sounds, args.width, args.height)
