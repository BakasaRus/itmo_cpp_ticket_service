#!/usr/bin/env python3
"""HTTP load test for the ITMO ticket service.

Scenario: 80% GET /v1/events/{id}/seats and 20% POST reservations. Reports
RPS and p50/p95/p99 latency.

    python3 scripts/load_test.py --url http://localhost:8080 \
        --duration 60s --concurrency 50
"""
from __future__ import annotations

import argparse
import asyncio
import json
import random
import re
import sys
import time
from pathlib import Path
from typing import Tuple

try:
    import aiohttp
except ImportError:
    print("aiohttp is required: pip install aiohttp", file=sys.stderr)
    sys.exit(1)


def parse_duration(s: str) -> float:
    m = re.fullmatch(r"(\d+(?:\.\d+)?)(s|m|h)?", s.strip())
    if not m:
        raise argparse.ArgumentTypeError(f"bad duration: {s}")
    v = float(m.group(1))
    return v * {"s": 1, "m": 60, "h": 3600, None: 1}[m.group(2)]


def percentile(values: list[float], p: float) -> float:
    if not values:
        return 0.0
    s = sorted(values)
    k = (len(s) - 1) * (p / 100.0)
    f = int(k)
    c = min(f + 1, len(s) - 1)
    if f == c:
        return s[f]
    return s[f] + (s[c] - s[f]) * (k - f)


class Stats:
    def __init__(self) -> None:
        self.latencies_seats: list[float] = []
        self.latencies_reserve: list[float] = []
        self.errors: int = 0

    def report(self, duration: float) -> str:
        def block(name: str, lats: list[float]) -> str:
            if not lats:
                return f"  {name:8s}: no samples"
            rps = len(lats) / duration
            return (f"  {name:8s}: n={len(lats):>7d}  rps={rps:>8.1f}  "
                    f"p50={percentile(lats,50)*1000:>7.2f}ms  "
                    f"p95={percentile(lats,95)*1000:>7.2f}ms  "
                    f"p99={percentile(lats,99)*1000:>7.2f}ms  "
                    f"max={max(lats)*1000:>7.2f}ms")

        total = len(self.latencies_seats) + len(self.latencies_reserve)
        return "\n".join([
            "=" * 72,
            f"Load test report  (duration={duration:.1f}s, "
            f"total={total}, errors={self.errors}, rps={total/duration:.1f})",
            "-" * 72,
            block("seats", self.latencies_seats),
            block("reserve", self.latencies_reserve),
            "=" * 72,
        ])


def seat_id(rng: random.Random) -> str:
    return f"r{rng.randint(1, 120)}-s{rng.randint(1, 80)}"


async def worker(session: aiohttp.ClientSession, url: str, deadline: float,
                 events: list[str], zones: list[str], read_ratio: float,
                 stats: Stats, rng: random.Random) -> None:
    while time.monotonic() < deadline:
        event_id = rng.choice(events)
        if rng.random() < read_ratio:
            params = {"limit": "20"}
            if rng.random() < 0.35:
                params["zone"] = rng.choice(zones)
            t0 = time.perf_counter()
            try:
                async with session.get(f"{url}/v1/events/{event_id}/seats",
                                       params=params) as r:
                    await r.read()
                    if r.status >= 400:
                        stats.errors += 1
                    else:
                        stats.latencies_seats.append(time.perf_counter() - t0)
            except Exception:
                stats.errors += 1
        else:
            body = {
                "seat_ids": [seat_id(rng)],
                "ttl_seconds": 15 * 60,
            }
            t0 = time.perf_counter()
            try:
                async with session.post(f"{url}/v1/events/{event_id}/reservations",
                                        json=body) as r:
                    await r.read()
                    if r.status >= 400:
                        stats.errors += 1
                    else:
                        stats.latencies_reserve.append(time.perf_counter() - t0)
            except Exception:
                stats.errors += 1


async def amain(args: argparse.Namespace) -> Tuple[Stats, float]:
    meta_path = Path(args.meta)
    if not meta_path.exists():
        print(f"meta file not found: {meta_path} — run gen_dataset.py first",
              file=sys.stderr)
        sys.exit(1)
    payload = json.loads(meta_path.read_text())
    events = payload["hot_events"]
    zones = payload["zones"]

    rng = random.Random(args.seed)
    stats = Stats()
    timeout = aiohttp.ClientTimeout(total=10)
    connector = aiohttp.TCPConnector(limit=args.concurrency)
    started = time.monotonic()
    deadline = started + args.duration

    async with aiohttp.ClientSession(timeout=timeout, connector=connector) as session:
        workers = [
            worker(session, args.url, deadline, events, zones, args.read_ratio,
                   stats, random.Random(rng.getrandbits(64)))
            for _ in range(args.concurrency)
        ]
        await asyncio.gather(*workers)
    return stats, time.monotonic() - started


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--url", default="http://localhost:8080")
    ap.add_argument("--duration", type=parse_duration, default=60.0)
    ap.add_argument("--concurrency", type=int, default=50)
    ap.add_argument("--read-ratio", type=float, default=0.8)
    ap.add_argument("--meta", default="data/meta.json")
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()

    stats, elapsed = asyncio.run(amain(args))
    print(stats.report(elapsed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
