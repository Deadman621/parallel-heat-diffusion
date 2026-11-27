#!/usr/bin/env python3
"""Generate per-dataset plots under results/plots/<name>/ from results/processed/<name>/summary.csv."""

from __future__ import annotations

import argparse
import csv
import math
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Callable

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt


@dataclass(frozen=True, slots=True)
class PlotRow:
    config: str
    mode: str
    rows: int
    cols: int
    threads: int
    mean_sec: float
    std_sec: float
    speedup: float
    efficiency: float
    overhead_sec: float
    fitted_f: float
    amdahl_sp: float
    gustafson_sp: float
    weak_efficiency: float


@dataclass(frozen=True, slots=True)
class PlotSpec:
    filename: str
    title_fmt: str
    ylabel: str
    y_fn: Callable[[PlotRow], float]
    marker: str = "o"
    yerr_fn: Callable[[PlotRow], float] | None = None
    hline: tuple[float, str] | None = None
    ideal_linear: bool = False
    amdahl_fit: bool = False
    ylim_zero: bool = False


STRONG_SPECS: tuple[PlotSpec, ...] = (
    PlotSpec("runtime_vs_threads.png", "Execution Time vs. Threads ({ds})", "Mean Execution Time (s)",
             lambda r: r.mean_sec, yerr_fn=lambda r: r.std_sec),
    PlotSpec("speedup.png", "Speedup vs. Threads ({ds})", "Speedup (S_P = T_S / T_P)",
             lambda r: r.speedup, ideal_linear=True, amdahl_fit=True),
    PlotSpec("efficiency.png", "Parallel Efficiency vs. Threads ({ds})", "Efficiency (E_P = S_P / P)",
             lambda r: r.efficiency, marker="s", hline=(1.0, "Ideal (E_P = 1.0)"), ylim_zero=True),
    PlotSpec("overhead.png", "Parallel Overhead (O_P = P*T_P - T_S) ({ds})", "Overhead (s)",
             lambda r: r.overhead_sec, marker="^", hline=(0.0, "Zero overhead")),
)


def load_summary(csv_path: Path) -> list[PlotRow]:
    rows: list[PlotRow] = []
    with csv_path.open("r", newline="", encoding="utf-8") as fh:
        for r in csv.DictReader(fh):
            rows.append(
                PlotRow(
                    config=r["config"],
                    mode=r["mode"],
                    rows=int(r["rows"]),
                    cols=int(r["cols"]),
                    threads=int(r["threads"]),
                    mean_sec=float(r["mean_sec"]),
                    std_sec=float(r["std_sec"]),
                    speedup=float(r["speedup"]),
                    efficiency=float(r["efficiency"]),
                    overhead_sec=float(r["overhead_sec"]),
                    fitted_f=float(r["fitted_f"]),
                    amdahl_sp=float(r["amdahl_sp"]),
                    gustafson_sp=float(r["gustafson_sp"]),
                    weak_efficiency=float(r["weak_efficiency"]) if r["weak_efficiency"] else math.nan,
                )
            )
    return rows


def group_parallel(rows: list[PlotRow]) -> dict[str, list[PlotRow]]:
    groups: dict[str, list[PlotRow]] = defaultdict(list)
    for r in rows:
        if r.mode == "parallel":
            groups[r.config].append(r)
    for items in groups.values():
        items.sort(key=lambda r: r.threads)
    return dict(groups)


def save_line_plot(groups: dict[str, list[PlotRow]], spec: PlotSpec, dataset: str, out_path: Path) -> None:
    fig, ax = plt.subplots(figsize=(7.5, 4.8))
    all_ps = sorted({r.threads for items in groups.values() for r in items})

    if spec.ideal_linear:
        ax.plot(all_ps, all_ps, "k--", linewidth=1.4, label="Ideal Linear (S_P = P)")
    if spec.hline is not None:
        ax.axhline(spec.hline[0], color="k", linestyle="--", linewidth=1.2, label=spec.hline[1])

    largest_cfg = max(groups, key=lambda c: groups[c][0].rows * groups[c][0].cols)

    for cfg, items in groups.items():
        ps = [r.threads for r in items]
        ys = [spec.y_fn(r) for r in items]
        label = f"{cfg} ({items[0].rows}x{items[0].cols})"
        if spec.yerr_fn is not None:
            ax.errorbar(ps, ys, yerr=[spec.yerr_fn(r) for r in items],
                        marker=spec.marker, capsize=4, linewidth=2, label=label)
        else:
            ax.plot(ps, ys, marker=spec.marker, linewidth=2, label=label)

        if spec.amdahl_fit and cfg == largest_cfg:
            ax.plot(ps, [r.amdahl_sp for r in items], linestyle=":", linewidth=2,
                    label=f"Amdahl Fit ({cfg}, f={items[0].fitted_f:.3f})")

    ax.set_title(spec.title_fmt.format(ds=dataset))
    ax.set_xlabel("Threads (P)")
    ax.set_ylabel(spec.ylabel)
    ax.set_xticks(all_ps)
    if spec.ylim_zero:
        ax.set_ylim(bottom=0.0)
    ax.grid(True, linestyle="--", alpha=0.5)
    ax.legend()
    fig.tight_layout()
    fig.savefig(out_path, dpi=200)
    plt.close(fig)


def plot_weak_scaling(rows: list[PlotRow], out_path: Path, dataset: str) -> None:
    items = sorted((r for r in rows if r.mode == "parallel"), key=lambda r: r.threads)
    if not items:
        return
    ps = [r.threads for r in items]
    labels = [f"P={r.threads}\n({r.rows}x{r.cols})" for r in items]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(11, 4.5))
    ax1.errorbar(ps, [r.mean_sec for r in items], yerr=[r.std_sec for r in items],
                 marker="o", capsize=4, linewidth=2)
    ax1.set_title(f"Weak Scaling: Execution Time ({dataset})")
    ax1.set_xlabel("Threads (P)")
    ax1.set_ylabel("Mean Execution Time (s)")
    ax1.set_xticks(ps)
    ax1.set_xticklabels(labels)
    ax1.grid(True, linestyle="--", alpha=0.5)

    scaled_sp = [r.threads * r.weak_efficiency for r in items]
    ax2.plot(ps, ps, "k--", linewidth=1.3, label="Ideal Gustafson (f=0)")
    ax2.plot(ps, [r.gustafson_sp for r in items], linestyle=":", linewidth=2,
             label=f"Gustafson Fit (f={items[0].fitted_f:.3f})")
    ax2.plot(ps, scaled_sp, marker="s", linewidth=2, label="Measured Scaled Speedup")
    ax2.set_title(f"Weak Scaling: Scaled Speedup ({dataset})")
    ax2.set_xlabel("Threads (P)")
    ax2.set_ylabel("Scaled Speedup (P * T_1 / T_P)")
    ax2.set_xticks(ps)
    ax2.grid(True, linestyle="--", alpha=0.5)
    ax2.legend()

    fig.tight_layout()
    fig.savefig(out_path, dpi=200)
    plt.close(fig)


def plot_dataset(summary_path: Path, plots_base: Path) -> list[Path]:
    rows = load_summary(summary_path)
    if not rows:
        return []

    dataset = summary_path.parent.name
    out_dir = plots_base / dataset
    out_dir.mkdir(parents=True, exist_ok=True)

    has_weak = any(not math.isnan(r.weak_efficiency) for r in rows)
    if has_weak:
        p = out_dir / "weak_scaling.png"
        plot_weak_scaling(rows, p, dataset)
        return [p] if p.exists() else []

    groups = group_parallel(rows)
    if not groups:
        return []

    paths: list[Path] = []
    for spec in STRONG_SPECS:
        p = out_dir / spec.filename
        save_line_plot(groups, spec, dataset, p)
        paths.append(p)
    return paths


def resolve_summary(arg: str, processed_dir: Path) -> Path:
    p = Path(arg)
    stem = p.stem if p.suffix == ".csv" else p.name
    for cand in (processed_dir / stem / "summary.csv", p):
        if cand.is_file() and cand.name == "summary.csv":
            return cand
    raise FileNotFoundError(
        f"Summary not found for '{arg}' (expected '{processed_dir / stem / 'summary.csv'}' — run analyze.py first)"
    )


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate per-dataset plots under results/plots/<name>/.")
    parser.add_argument("csv", nargs="?", help="Optional raw CSV name/path (default: all datasets)")
    parser.add_argument("--processed-dir", default="results/processed", help="Base processed directory")
    parser.add_argument("--out-dir", default="results/plots", help="Base plots output directory")
    args = parser.parse_args()

    proc_dir = Path(args.processed_dir)
    if args.csv:
        try:
            summaries = [resolve_summary(args.csv, proc_dir)]
        except FileNotFoundError as exc:
            print(f"Error: {exc}")
            return 1
    else:
        summaries = sorted(proc_dir.glob("*/summary.csv"))
        if not summaries:
            print(f"No summary.csv files found under '{proc_dir}'. Run 'make analyze' first.")
            return 1

    out_base = Path(args.out_dir)
    for summary_path in summaries:
        for plot_path in plot_dataset(summary_path, out_base):
            print(f"Generated {plot_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
