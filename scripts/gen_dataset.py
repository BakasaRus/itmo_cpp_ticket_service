#!/usr/bin/env python3
"""Generate a synthetic events dataset for benchmarking the ticket service.

Layout per line (JSONL):
    {"id": "...", "title": "...", "venue": "...", "starts_at": ...,
     "seats": [{"id": "r1-s1", "zone": "vip", "price": 5000,
                "row": 1, "number": 1}, ...]}

The dataset contains many small events and several hot large events. Large
events make naive full-seat scans and full reservation scans visible in
benchmarks and load tests.
"""
from __future__ import annotations

import argparse
import json
import random
import sys
import time
from pathlib import Path


ZONES = ["vip", "front", "middle", "balcony", "accessible"]
VENUES = [
    "Main Hall", "Ice Arena", "Open Air", "Black Box", "City Stadium",
    "New Stage", "Jazz Club", "Expo Center",
]
TITLES = [
    "Symphonic Night", "Indie Weekend", "C++ Conf", "Data Fest",
    "Basketball Finals", "Rock Session", "Summer Theatre", "Standup Show",
]


def make_event(event_id: str, rows: int, seats_per_row: int,
               rng: random.Random, hot: bool) -> dict:
    seats = []
    for row in range(1, rows + 1):
        if row <= max(1, rows // 20):
            zone = "vip"
            base_price = 9000
        elif row <= rows // 4:
            zone = "front"
            base_price = 5500
        elif row <= rows // 2:
            zone = "middle"
            base_price = 3200
        elif row == rows:
            zone = "accessible"
            base_price = 1800
        else:
            zone = "balcony"
            base_price = 1600
        for number in range(1, seats_per_row + 1):
            seats.append({
                "id": f"r{row}-s{number}",
                "zone": zone,
                "price": round(base_price + rng.uniform(-250, 250), 2),
                "row": row,
                "number": number,
            })
    return {
        "id": event_id,
        "title": rng.choice(TITLES) + (" Hot" if hot else ""),
        "venue": rng.choice(VENUES),
        "starts_at": 1_700_000_000 + rng.randint(0, 365 * 24 * 3600),
        "seats": seats,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="data/events.jsonl", type=Path)
    ap.add_argument("--count", type=int, default=1000)
    ap.add_argument("--hot-count", type=int, default=20)
    ap.add_argument("--seed", type=int, default=42)
    args = ap.parse_args()

    rng = random.Random(args.seed)
    args.out.parent.mkdir(parents=True, exist_ok=True)

    hot_events = [f"hot-{i}" for i in range(args.hot_count)]
    started = time.time()
    with args.out.open("w", encoding="utf-8") as f:
        for event_id in hot_events:
            event = make_event(event_id, rows=120, seats_per_row=80, rng=rng, hot=True)
            f.write(json.dumps(event, ensure_ascii=False))
            f.write("\n")

        for i in range(args.count - args.hot_count):
            rows = rng.randint(20, 60)
            seats_per_row = rng.randint(20, 50)
            event = make_event(f"event-{i}", rows, seats_per_row, rng, hot=False)
            f.write(json.dumps(event, ensure_ascii=False))
            f.write("\n")

    meta = {
        "hot_events": hot_events,
        "zones": ZONES,
    }
    meta_path = args.out.parent / "meta.json"
    meta_path.write_text(json.dumps(meta, ensure_ascii=False, indent=2))

    elapsed = time.time() - started
    size_mb = args.out.stat().st_size / (1024 * 1024)
    print(f"wrote {args.count} events -> {args.out} ({size_mb:.1f} MB, {elapsed:.1f}s)")
    print(f"wrote meta -> {meta_path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
