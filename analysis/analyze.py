#!/usr/bin/env python3
"""Aggregate raw benchmark CSVs into per-dataset folders under results/processed/<name>/."""

from __future__ import annotations

import argparse
import csv
import math
import statistics
from collections import defaultdict
from dataclasses import asdict, dataclass, fields
from pathlib import Path

Threads = int
Seconds = float
Speedup = float
GridKey = tuple[str, int, int, int]


@dataclass(frozen=True, slots=True)
class RunKey:
    config: str
    mode: str
    rows: int
    cols: int
    steps: int
    threads: Threads
    schedule: str
    chunk: int
    init: str


@dataclass(frozen=True, slots=True)
class ScalingPoint:
    threads: Threads
    speedup: Speedup


@dataclass(frozen=True, slots=True)
class SummaryRow:
    dataset: str
    config: str
    mode: str
    rows: int
    cols: int
    steps: int
    threads: Threads
    schedule: str
    chunk: int
    init: str
    runs: int
    mean_sec: Seconds
    std_sec: Seconds
    speedup: Speedup
    efficiency: float
    overhead_sec: Seconds
    fitted_f: float
    amdahl_sp: Speedup
    gustafson_sp: Speedup
    weak_efficiency: float


def fit_slope(xs: list[float], ys: list[float]) -> float:
    """Least-squares slope f for y = f * x, clamped to [0, 1]."""
    denom = sum(x * x for x in xs)
    if denom == 0.0:
        return 0.0
    numer = sum(x * y for x, y in zip(xs, ys))
    return max(0.0, min(1.0, numer / denom))


def fit_amdahl_f(points: list[ScalingPoint]) -> float:
    valid = [pt for pt in points if pt.threads > 1 and pt.speedup > 0.0]
    xs = [1.0 - 1.0 / pt.threads for pt in valid]
    ys = [1.0 / pt.speedup - 1.0 / pt.threads for pt in valid]
    return fit_slope(xs, ys)


def fit_gustafson_f(points: list[ScalingPoint]) -> float:
    valid = [pt for pt in points if pt.threads > 1 and pt.speedup > 0.0]
    xs = [float(pt.threads - 1) for pt in valid]
    ys = [pt.threads - pt.speedup for pt in valid]
    return fit_slope(xs, ys)


def load_runs(csv_path: Path) -> tuple[dict[RunKey, list[Seconds]], bool]:
    grouped: dict[RunKey, list[Seconds]] = defaultdict(list)
    csv_combine = False
    with csv_path.open("r", newline="", encoding="utf-8") as fh:
        for row in csv.DictReader(fh):
            if row.get("combine", "").lower() == "true":
                csv_combine = True
            key = RunKey(
                config=row["config"],
                mode=row["mode"],
                rows=int(row["rows"]),
                cols=int(row["cols"]),
                steps=int(row["steps"]),
                threads=int(row["threads"]),
                schedule=row["schedule"],
                chunk=int(row["chunk"]),
                init=row["init"],
            )
            grouped[key].append(float(row["elapsed_sec"]))
    return grouped, csv_combine


def resolve_baselines(means: dict[RunKey, Seconds]) -> dict[GridKey, Seconds]:
    """Use serial mean T_S if present; otherwise fall back to 1-thread parallel T_1."""
    baselines: dict[GridKey, Seconds] = {}
    for key, mean_time in means.items():
        if key.mode == "parallel" and key.threads == 1:
            baselines[(key.config, key.rows, key.cols, key.steps)] = mean_time
    for key, mean_time in means.items():
        if key.mode == "serial":
            baselines[(key.config, key.rows, key.cols, key.steps)] = mean_time
    return baselines


def analyze_csv(csv_path: Path, combine: bool = False) -> list[SummaryRow]:
    dataset = csv_path.stem
    grouped, csv_combine = load_runs(csv_path)
    combine = combine or csv_combine

    # 1. Compute mean and sample standard deviation once per run group
    means: dict[RunKey, Seconds] = {}
    stds: dict[RunKey, Seconds] = {}
    for key, times in grouped.items():
        means[key] = statistics.mean(times)
        stds[key] = statistics.stdev(times) if len(times) > 1 else 0.0

    # 2. Resolve baseline time per config (serial T_S, or parallel P=1 fallback)
    baselines = resolve_baselines(means)

    # 3. Fit serial fraction f:
    #    - combine=True  -> weak scaling: one Gustafson f across all parallel points
    #    - combine=False -> strong scaling: one Amdahl f per config name
    weak_base_sec: Seconds | None = None
    combined_serial_fraction = 0.0
    serial_fraction_by_config: dict[str, float] = {}

    if combine:
        parallel_keys = [k for k in means if k.mode == "parallel" and means[k] > 0.0]
        if parallel_keys:
            base_key = min(parallel_keys, key=lambda k: k.threads)
            weak_base_sec = means[base_key]
            scaled_points = [
                ScalingPoint(threads=k.threads, speedup=k.threads * (weak_base_sec / means[k]))
                for k in parallel_keys
            ]
            combined_serial_fraction = fit_gustafson_f(scaled_points)
    else:
        points_by_config: dict[str, list[ScalingPoint]] = defaultdict(list)
        for key, parallel_sec in means.items():
            if key.mode == "parallel" and parallel_sec > 0.0:
                baseline_sec = baselines.get((key.config, key.rows, key.cols, key.steps))
                if baseline_sec is not None:
                    points_by_config[key.config].append(
                        ScalingPoint(threads=key.threads, speedup=baseline_sec / parallel_sec)
                    )
        for config_name, points in points_by_config.items():
            serial_fraction_by_config[config_name] = fit_amdahl_f(points)

    # 4. Build sorted summary rows
    ordered_keys = sorted(
        means,
        key=lambda k: (k.rows * k.cols, k.config, 0 if k.mode == "serial" else 1, k.threads),
    )
    rows: list[SummaryRow] = []

    for key in ordered_keys:
        mean_sec = means[key]
        baseline_sec = baselines.get((key.config, key.rows, key.cols, key.steps), mean_sec)
        speedup = baseline_sec / mean_sec if mean_sec > 0.0 else 0.0
        efficiency = speedup / key.threads if key.threads > 0 else 0.0
        parallel_overhead = key.threads * mean_sec - baseline_sec
        serial_fraction = (
            combined_serial_fraction if combine else serial_fraction_by_config.get(key.config, 0.0)
        )
        amdahl_speedup = 1.0 / (serial_fraction + (1.0 - serial_fraction) / key.threads)
        gustafson_speedup = key.threads - serial_fraction * (key.threads - 1)
        weak_efficiency = (
            weak_base_sec / mean_sec
            if (combine and weak_base_sec is not None and key.mode == "parallel" and mean_sec > 0.0)
            else math.nan
        )

        rows.append(
            SummaryRow(
                dataset=dataset,
                config=key.config,
                mode=key.mode,
                rows=key.rows,
                cols=key.cols,
                steps=key.steps,
                threads=key.threads,
                schedule=key.schedule,
                chunk=key.chunk,
                init=key.init,
                runs=len(grouped[key]),
                mean_sec=mean_sec,
                std_sec=stds[key],
                speedup=speedup,
                efficiency=efficiency,
                overhead_sec=parallel_overhead,
                fitted_f=serial_fraction,
                amdahl_sp=amdahl_speedup,
                gustafson_sp=gustafson_speedup,
                weak_efficiency=weak_efficiency,
            )
        )
    return rows


def write_summary_csv(out_path: Path, rows: list[SummaryRow]) -> None:
    fieldnames = [f.name for f in fields(SummaryRow)]
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with out_path.open("w", newline="", encoding="utf-8") as fh:
        writer = csv.DictWriter(fh, fieldnames=fieldnames)
        writer.writeheader()
        for row in rows:
            formatted = {
                k: ("" if math.isnan(v) else f"{v:.6f}") if isinstance(v, float) else v
                for k, v in asdict(row).items()
            }
            writer.writerow(formatted)


def write_summary_md(out_path: Path, dataset: str, rows: list[SummaryRow]) -> None:
    lines = [
        f"# Performance Summary: `{dataset}`",
        "",
        "| Config | Mode | Grid | Steps | P | Schedule | Mean (s) | Std (s) | Speedup $S_P$ | Efficiency $E_P$ | Overhead $O_P$ (s) | Amdahl $S(P)$ | Gustafson $S_G(P)$ |",
        "|---|---|---|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for row in rows:
        lines.append(
            f"| {row.config} | {row.mode} | {row.rows}x{row.cols} | {row.steps} | {row.threads} | "
            f"{row.schedule}({row.chunk}) | {row.mean_sec:.6f} | {row.std_sec:.6f} | {row.speedup:.3f} | "
            f"{row.efficiency:.3f} | {row.overhead_sec:.6f} | {row.amdahl_sp:.3f} | {row.gustafson_sp:.3f} |"
        )
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def print_table(dataset: str, rows: list[SummaryRow]) -> None:
    print(f"\n=== {dataset} ===")
    print(
        f"{'CONFIG':<18} {'MODE':<8} {'P':>3} {'MEAN(s)':>11} {'STD(s)':>10} "
        f"{'S_P':>8} {'E_P':>8} {'O_P(s)':>11} {'f_fit':>7}"
    )
    print("-" * 92)
    for row in rows:
        print(
            f"{row.config:<18} {row.mode:<8} {row.threads:>3d} {row.mean_sec:>11.6f} {row.std_sec:>10.6f} "
            f"{row.speedup:>8.3f} {row.efficiency:>8.3f} {row.overhead_sec:>11.6f} {row.fitted_f:>7.4f}"
        )


def resolve_raw_csv(arg: str, raw_dir: Path) -> Path:
    for candidate in (Path(arg), raw_dir / arg, raw_dir / f"{arg}.csv"):
        if candidate.is_file():
            return candidate
    raise FileNotFoundError(f"Raw CSV not found: '{arg}' (checked '{raw_dir}')")


def main() -> int:
    parser = argparse.ArgumentParser(description="Analyze raw CSV(s) into results/processed/<name>/.")
    parser.add_argument("csv", nargs="?", help="Optional raw CSV name/path (default: all in results/raw)")
    parser.add_argument("--raw-dir", default="results/raw", help="Directory containing raw CSVs")
    parser.add_argument("--out-dir", default="results/processed", help="Base output directory")
    parser.add_argument(
        "--combine",
        action="store_true",
        help="Combine all rows into one Gustafson fit (use for weak scaling; default: separate Amdahl fit per config)",
    )
    args = parser.parse_args()

    raw_dir = Path(args.raw_dir)
    if args.csv:
        try:
            raw_files = [resolve_raw_csv(args.csv, raw_dir)]
        except FileNotFoundError as exc:
            print(f"Error: {exc}")
            return 1
    else:
        raw_files = sorted(raw_dir.glob("*.csv"))
        if not raw_files:
            print(f"No raw CSV files found in '{raw_dir}'. Run a benchmark first.")
            return 1

    base_out = Path(args.out_dir)
    for csv_file in raw_files:
        rows = analyze_csv(csv_file, combine=args.combine)
        if not rows:
            continue
        dataset_dir = base_out / csv_file.stem
        write_summary_csv(dataset_dir / "summary.csv", rows)
        write_summary_md(dataset_dir / "summary.md", csv_file.stem, rows)
        print_table(csv_file.stem, rows)
        print(f"Saved: {dataset_dir}/summary.csv & summary.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
