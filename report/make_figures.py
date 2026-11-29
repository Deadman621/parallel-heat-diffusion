#!/usr/bin/env python3
"""Builds the report figures (report/figures/*.svg) from results/raw and results/processed.

Run after: make benchmark && make weak && make schedules && make analyze
Also reads results/raw/ablation.csv and results/raw/bandwidth.csv (Appendix A of the report).
"""

from __future__ import annotations

import csv
import statistics
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FormatStrFormatter, NullFormatter

ROOT = Path(__file__).resolve().parent.parent
RAW, PROC, OUT = ROOT / "results/raw", ROOT / "results/processed", ROOT / "report/figures"

# Black and white, same typefaces as the report body (P052 = Palatino design, as in TeX Gyre Pagella).
plt.rcParams.update({
    "font.family": "P052", "font.size": 9, "axes.titlesize": 9, "axes.labelsize": 9,
    "legend.fontsize": 8, "legend.frameon": False, "axes.spines.top": False,
    "axes.spines.right": False, "axes.grid": True, "grid.color": "#dddddd", "grid.linewidth": 0.5,
    "lines.linewidth": 1.1, "lines.markersize": 4, "svg.fonttype": "none",
    "axes.prop_cycle": matplotlib.cycler(color=["black"]),
})
STYLE = {"C1": ("o", "-"), "C2": ("s", "--"), "C3": ("^", ":")}
GRAYS = ["#222222", "#777777", "#bbbbbb"]
THREADS = [1, 2, 4, 8, 16]


def read(path: Path) -> list[dict[str, str]]:
    with path.open(newline="", encoding="utf-8") as fh:
        return list(csv.DictReader(fh))


def summary(name: str) -> list[dict[str, str]]:
    return read(PROC / name / "summary.csv")


def par(rows, config):
    pts = sorted((r for r in rows if r["config"] == config and r["mode"] == "parallel"), key=lambda r: int(r["threads"]))
    return [int(r["threads"]) for r in pts], pts


def plain_log(ax) -> None:
    ax.yaxis.set_major_formatter(FormatStrFormatter("%g"))
    ax.yaxis.set_minor_formatter(NullFormatter())


def save(fig, name: str) -> None:
    fig.tight_layout()
    fig.savefig(OUT / name, bbox_inches="tight")
    plt.close(fig)


def fig_ablation() -> None:
    groups = defaultdict(list)
    for r in read(RAW / "ablation.csv"):
        groups[(r["version"], int(r["size"]), r["mode"], int(r["threads"]))].append(float(r["elapsed_sec"]))
    versions = ["v0_baseline", "v1_rowblocks", "v2_pointers", "v3_onebarrier", "v4_final"]
    labels = ["Baseline", "+Row\nblocks", "+Direct\nindexing", "+One\nbarrier", "+Parallel\ninit"]
    series = [("Serial", "serial", 1), ("P = 4", "parallel", 4), ("P = 8", "parallel", 8)]
    fig, axes = plt.subplots(1, 2, figsize=(6.6, 2.6))
    for ax, (n, title) in zip(axes, [(1024, "1024 x 1024, 200 steps"), (4096, "4096 x 4096, 20 steps")]):
        w = 0.26
        for s, (lab, mode, p) in enumerate(series):
            ys = [statistics.mean(groups[(v, n, mode, p)]) for v in versions]
            ax.bar([i + (s - 1) * w for i in range(len(versions))], ys, w, label=lab, color=GRAYS[s], edgecolor="black", linewidth=0.4)
        ax.set_yscale("log")
        ax.set_yticks([0.1, 0.2, 0.5, 1, 2, 4])
        plain_log(ax)
        ax.set_xticks(range(len(versions)), labels)
        ax.set_ylabel("Mean time (s), log scale")
        ax.set_title(title)
        ax.grid(axis="x", visible=False)
    axes[0].legend(loc="upper right")
    save(fig, "ablation.svg")


def fig_scaling(rows) -> None:
    fig, axes = plt.subplots(1, 3, figsize=(6.8, 2.5))
    # 512^2 (4 MiB, fits in L3) is shown next to C1-C3 for contrast
    for cfg, (m, ls) in {**STYLE, "cache_512": ("D", "-.")}.items():
        ps, pts = par(rows + summary("cache_512"), cfg)
        n = pts[0]["rows"]
        name = f"512² (in cache)" if cfg == "cache_512" else f"{cfg} ({n}²)"
        kw = dict(marker=m, linestyle=ls, label=name, markerfacecolor="white")
        axes[0].errorbar(ps, [float(r["mean_sec"]) for r in pts], yerr=[float(r["std_sec"]) for r in pts], capsize=2, **kw)
        axes[1].plot(ps, [float(r["speedup"]) for r in pts], **kw)
        axes[2].plot(ps, [float(r["efficiency"]) for r in pts], **kw)
    axes[1].plot(THREADS, THREADS, color="#999999", linewidth=0.8, label="Ideal")
    axes[1].set_ylim(0, 4.5)
    axes[2].axhline(1.0, color="#999999", linewidth=0.8)
    axes[0].set_yscale("log")
    axes[0].set_yticks([0.02, 0.1, 0.5, 2, 10, 40])
    plain_log(axes[0])
    for ax, yl in zip(axes, ["Mean time (s), log scale", "Speedup $S_P$", "Efficiency $E_P$"]):
        ax.set_xscale("log", base=2)
        ax.set_xticks(THREADS, [str(t) for t in THREADS])
        ax.set_xlabel("Threads P")
        ax.set_ylabel(yl)
    fig.legend(*axes[1].get_legend_handles_labels(), loc="lower center", bbox_to_anchor=(0.5, 1.0), ncols=5)
    save(fig, "scaling.svg")


def fig_strong(rows) -> None:
    ps, pts = par(rows, "C3")
    f = float(pts[0]["fitted_f"])
    fig, axes = plt.subplots(1, 2, figsize=(6.0, 2.4))
    axes[0].plot(ps, [float(r["speedup"]) for r in pts], marker="^", markerfacecolor="white", label="Measured (C3)")
    xs = [1 + i * 0.1 for i in range(151)]
    axes[0].plot(xs, [1 / (f + (1 - f) / p) for p in xs], linestyle="--", label=f"Amdahl fit, f = {f:.2f}")
    axes[0].plot(THREADS, THREADS, color="#999999", linewidth=0.8, label="Ideal")
    axes[0].set_ylim(0, 4.5)
    axes[0].set_ylabel("Speedup $S_P$")
    axes[0].legend(loc="upper left")
    axes[1].bar(range(len(ps)), [float(r["overhead_sec"]) for r in pts], color=GRAYS[1], edgecolor="black", linewidth=0.4)
    axes[1].set_xticks(range(len(ps)), [str(p) for p in ps])
    axes[1].set_ylabel("Overhead $O_P = P\\,T_P - T_S$ (s)")
    axes[1].grid(axis="x", visible=False)
    axes[0].set_xscale("log", base=2)
    axes[0].set_xticks(THREADS, [str(t) for t in THREADS])
    for ax in axes:
        ax.set_xlabel("Threads P")
    save(fig, "strong.svg")


def fig_weak() -> None:
    rows = [r for r in summary("weak_scaling") if r["mode"] == "parallel"]
    rows.sort(key=lambda r: int(r["threads"]))
    ps = [int(r["threads"]) for r in rows]
    fig, axes = plt.subplots(1, 2, figsize=(6.0, 2.4))
    axes[0].errorbar(ps, [float(r["mean_sec"]) for r in rows], yerr=[float(r["std_sec"]) for r in rows],
                     marker="o", markerfacecolor="white", capsize=2, label="Measured $T_P$")
    axes[0].axhline(float(rows[0]["mean_sec"]), color="#999999", linewidth=0.8, label="Ideal (constant)")
    axes[0].set_ylabel("Mean time (s)")
    axes[0].set_ylim(bottom=0)
    axes[0].legend(loc="upper left")
    for r in rows:
        axes[0].annotate(f'{r["rows"]}²', (int(r["threads"]), float(r["mean_sec"])), textcoords="offset points", xytext=(5, 3), fontsize=7)
    axes[1].plot(ps, [float(r["weak_efficiency"]) for r in rows], marker="s", markerfacecolor="white")
    axes[1].axhline(1.0, color="#999999", linewidth=0.8)
    axes[1].set_ylim(0, 1.1)
    axes[1].set_ylabel("Weak efficiency $T_1 / T_P$")
    for ax in axes:
        ax.set_xscale("log", base=2)
        ax.set_xticks(ps, [str(p) for p in ps])
        ax.set_xlabel("Threads P")
    save(fig, "weak.svg")


def fig_schedules() -> None:
    rows = summary("schedules")
    configs = list(dict.fromkeys(r["config"] for r in rows))
    by = {(r["config"], int(r["threads"])): float(r["mean_sec"]) for r in rows if r["mode"] == "parallel"}
    fig, ax = plt.subplots(figsize=(6.4, 2.3))
    w = 0.26
    for s, p in enumerate([2, 4, 8]):
        ax.bar([i + (s - 1) * w for i in range(len(configs))], [by[(c, p)] for c in configs], w,
               label=f"P = {p}", color=GRAYS[s], edgecolor="black", linewidth=0.4)
    ax.set_xticks(range(len(configs)), [c.replace("_", "\n") for c in configs])
    serial = statistics.mean(float(r["mean_sec"]) for r in rows if r["mode"] == "serial")
    ax.axhline(serial, color="black", linestyle="--", linewidth=0.8, label=f"Serial, mean {serial:.2f} s")
    ax.set_ylabel("Mean time (s)")
    ax.set_ylim(0, 0.75)
    ax.grid(axis="x", visible=False)
    ax.legend(loc="lower center", bbox_to_anchor=(0.5, 1.0), ncols=4)
    save(fig, "schedules.svg")


def fig_bandwidth(rows) -> None:
    bw = read(RAW / "bandwidth.csv")
    fig, ax = plt.subplots(figsize=(4.2, 2.5))
    for cfg, (m, ls) in STYLE.items():
        ps, pts = par(rows, cfg)
        # compulsory traffic: one 8-byte read and one 8-byte write per interior cell (STREAM convention)
        gbs = [(int(r["rows"]) - 2) * (int(r["cols"]) - 2) * int(r["steps"]) * 16 / float(r["mean_sec"]) / 1e9 for r in pts]
        ax.plot(ps, gbs, marker=m, linestyle=ls, markerfacecolor="white", label=f'{cfg} ({pts[0]["rows"]}²)')
    bps = [int(r["threads"]) for r in bw]
    ax.plot(bps, [float(r["triad_GBs"]) for r in bw], color="#999999", linewidth=2.5, alpha=0.6, label="STREAM triad (DRAM)")
    ax.set_xscale("log", base=2)
    ax.set_xticks(THREADS, [str(t) for t in THREADS])
    ax.set_xlabel("Threads P")
    ax.set_ylabel("Effective bandwidth (GB/s)")
    ax.set_ylim(bottom=0)
    ax.legend(loc="upper left", bbox_to_anchor=(1.02, 1.0))
    save(fig, "bandwidth.svg")


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    bench = summary("benchmark")
    fig_ablation()
    fig_scaling(bench)
    fig_strong(bench)
    fig_weak()
    fig_schedules()
    fig_bandwidth(bench)
    print(f"Figures written to {OUT}")


if __name__ == "__main__":
    main()
