"""Summarise the CSV files produced by royale.py. One observation per map for resampling."""
import argparse
import csv
import json
import random
import re
from pathlib import Path

GUNS = ("rockets", "autocannon", "cannon", "plazma", "gauss",
        "ram", "bfg", "ripper", "minigun", "zippo")
GAME = Path(__file__).resolve().parents[1]


def read_match(path):
    seen = set()
    totals = [[0, 0.0, 0, 0] for _ in GUNS]
    with path.open(newline="") as stream:
        for row in csv.DictReader(stream):
            slot, bot = int(row["gun"]), int(row["bot"])
            if row["seed"] != path.stem or (slot, bot) in seen or not 0 <= slot <= len(GUNS):
                raise ValueError(f"Bad match record in {path}")
            seen.add((slot, bot))
            if slot == len(GUNS):  # unarmed
                continue
            rec = totals[slot]
            rec[0] += int(row["frames"])
            rec[1] += float(row["damage"])
            rec[2] += int(row["kills"])
            rec[3] += int(row["dry"])
    if {bot for _, bot in seen} != set(range(32)):
        raise ValueError(f"Incomplete match in {path}")
    return totals


def aggregate(matches):
    return [[sum(column) for column in zip(*records)] for records in zip(*matches)]


def power(totals, damage_weight):
    time, damage, kills, _ = map(sum, zip(*totals))
    if not damage or not kills:
        raise ValueError("Need both damage and kills to define a baseline")
    return [100 * time / t * (damage_weight * d / damage + (1 - damage_weight) * k / kills)
            if t else None for t, d, k, _ in totals]


def report(folder, weight, iterations):
    lua = (GAME / "data/scripts/battle_royale.lua").read_text(encoding="utf-8")
    stock = {gun: [int(start), int(rest)] for gun, start, rest in re.findall(
        r'stock\("weap_(\w+)",\s*(\d+),\s*(\d+)\)', lua)}
    if set(stock) != set(GUNS) or list(map(sum, zip(*stock.values()))) != [32, 72]:
        raise ValueError("Check weapon slots and map stock")
    maps = {p.stem: read_match(p) for p in sorted(folder.glob("*.csv")) if p.stem.isdigit()}
    if not maps:
        raise ValueError("No match CSV files")
    data = list(maps.values())
    totals = aggregate(data)
    ratings = power(totals, weight)
    rng = random.Random(412)
    samples = [[] for _ in GUNS]
    for _ in range(iterations):
        trial = aggregate(rng.choices(data, k=len(data)))
        for bucket, score in zip(samples, power(trial, weight)):
            if score is not None:
                bucket.append(score)
    guns = []
    for gun, values, score, bucket in zip(GUNS, totals, ratings, samples):
        if score is None:
            raise ValueError(f"No exposure for {gun}")
        bucket.sort()
        interval = [bucket[int(q * (len(bucket)-1))] for q in (0.025, 0.975)]
        guns.append(dict(gun=gun, stock=stock[gun], totals=values, score=score, interval=interval))
    return dict(maps=maps, damage_weight=weight, iterations=iterations, guns=guns)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--damage-weight", type=float, default=0.6)
    parser.add_argument("--iterations", type=int, default=5000)
    args = parser.parse_args()
    if not 0 <= args.damage_weight <= 1 or args.iterations < 1:
        parser.error("Use a weight between 0 and 1 and at least one resample")
    print(json.dumps(report(args.folder, args.damage_weight, args.iterations)))
