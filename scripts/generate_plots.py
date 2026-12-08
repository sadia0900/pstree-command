#!/usr/bin/env python3
"""
Plot generator for CS333 Project (Module 4: pstree Extension).
Reads scripts/results.json and scripts/logs/test_suite.log and produces
high-resolution figures in scripts/plots/.
"""

import json
import math
import os
import re
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS_DIR = os.path.join(ROOT, "scripts")
PLOTS_DIR = os.path.join(SCRIPTS_DIR, "plots")


def load_results():
    with open(os.path.join(SCRIPTS_DIR, "results.json"), "r", encoding="utf-8") as f:
        return json.load(f)


def parse_test_summaries():
    log_path = os.path.join(SCRIPTS_DIR, "logs", "test_suite.log")
    with open(log_path, "r", encoding="utf-8") as f:
        text = f.read()
    pattern = re.compile(
        r"Summary:\s+(\d+)\s+active\s+\|\s+SLEEPING:\s+(\d+)\s+\|\s+RUNNABLE:\s+(\d+)\s+\|\s+RUNNING:\s+(\d+)\s+\|\s+ZOMBIE:\s+(\d+)\s+\|\s+USED:\s+(\d+)\s+\|\s+MaxDepth:\s+(\d+)"
    )
    matches = []
    for m in pattern.finditer(text):
        matches.append({
            "active": int(m.group(1)),
            "SLEEPING": int(m.group(2)),
            "RUNNABLE": int(m.group(3)),
            "RUNNING": int(m.group(4)),
            "ZOMBIE": int(m.group(5)),
            "USED": int(m.group(6)),
            "max_depth": int(m.group(7)),
        })
    return matches


def make_latency_plot(all_runs):
    by_active = {}
    for run in all_runs:
        for row in run["scaling"]:
            n = row["active"]
            us_snap = (row["ticks_snap"] * 100000.0) / row["iters"]
            us_full = (row["ticks_full"] * 100000.0) / row["iters"]
            by_active.setdefault(n, []).append((row["ticks_snap"], row["ticks_full"], us_snap, us_full))

    actives = sorted(by_active.keys())
    mean_snap_t = [np.mean([x[0] for x in by_active[n]]) for n in actives]
    std_snap_t = [np.std([x[0] for x in by_active[n]], ddof=1) if len(by_active[n]) > 1 else 0.0 for n in actives]
    mean_full_t = [np.mean([x[1] for x in by_active[n]]) for n in actives]
    std_full_t = [np.std([x[1] for x in by_active[n]], ddof=1) if len(by_active[n]) > 1 else 0.0 for n in actives]

    mean_snap_us = [np.mean([x[2] for x in by_active[n]]) for n in actives]
    mean_full_us = [np.mean([x[3] for x in by_active[n]]) for n in actives]
    std_full_us = [np.std([x[3] for x in by_active[n]], ddof=1) if len(by_active[n]) > 1 else 0.0 for n in actives]

    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(10.8, 4.3), dpi=300)
    fig.patch.set_facecolor("white")

    # Left: Mean +- SD ticks for Kernel Snapshot vs Full Tree Reconstruction (30,000 iterations)
    ax1.errorbar(actives, mean_snap_t, yerr=std_snap_t, fmt="-o", color="#1b4f72",
                 ecolor="#5dade2", elinewidth=1.8, capsize=4, linewidth=2.2,
                 markersize=6, label="Kernel getprocs() only")
    ax1.errorbar(actives, mean_full_t, yerr=std_full_t, fmt="-s", color="#b03a2e",
                 ecolor="#f1948a", elinewidth=1.8, capsize=4, linewidth=2.2,
                 markersize=6, label="Full pipeline (getprocs + sort + DFS)")
    ax1.set_title("Execution Time vs. Active Process Count\n(Mean +/- SD across 3 runs, 30,000 iters, CPUS=1)",
                  fontsize=10.2, fontweight="bold", color="#1b2631")
    ax1.set_xlabel("Active Processes in Table (N)", fontsize=9.5)
    ax1.set_ylabel("Elapsed Timer Ticks (100 ms/tick)", fontsize=9.5)
    ax1.set_ylim(0, max(mean_full_t) * 1.45 + 4)
    ax1.grid(True, linestyle="--", alpha=0.4)
    ax1.legend(fontsize=8, loc="upper left", framealpha=0.95)

    # Right: Grouped bar of us/call (Kernel vs Full Pipeline)
    x = np.arange(len(actives))
    w = 0.36
    std_snap_us = [np.std([x[2] for x in by_active[n]], ddof=1) if len(by_active[n]) > 1 else 0.0 for n in actives]
    b1 = ax2.bar(x - w / 2, mean_snap_us, w, yerr=std_snap_us, capsize=3,
                 color="#2874a6", edgecolor="#154360", label="Kernel getprocs()")
    b2 = ax2.bar(x + w / 2, mean_full_us, w, yerr=std_full_us, capsize=3,
                 color="#c0392b", edgecolor="#78281f", label="Full Tree Pipeline")
    for bar, val, err in zip(b1, mean_snap_us, std_snap_us):
        ax2.text(bar.get_x() + bar.get_width() / 2.0, bar.get_height() + err + 3.5,
                 f"{val:.0f}", ha="center", va="bottom", fontsize=7.5, fontweight="bold", color="#1b4f72")
    for bar, val, err in zip(b2, mean_full_us, std_full_us):
        ax2.text(bar.get_x() + bar.get_width() / 2.0, bar.get_height() + err + 3.5,
                 f"{val:.0f}", ha="center", va="bottom", fontsize=7.5, fontweight="bold", color="#922b21")

    ax2.set_title("Per-Operation Latency Breakdown (us/call)\n(O(NPROC) Kernel Scan vs. O(N^2) Tree Build)",
                  fontsize=10.2, fontweight="bold", color="#1b2631")
    ax2.set_xticks(x)
    ax2.set_xticklabels([str(n) for n in actives], fontsize=9)
    ax2.set_xlabel("Active Processes in Table (N)", fontsize=9.5)
    ax2.set_ylabel("Latency per Operation (microseconds)", fontsize=9.5)
    ax2.set_ylim(0, max(mean_full_us) * 1.48)
    ax2.legend(fontsize=8, loc="upper left", framealpha=0.95)
    ax2.grid(True, axis="y", linestyle="--", alpha=0.4)

    plt.tight_layout()
    out_path = os.path.join(PLOTS_DIR, "plot1_latency_scaling.png")
    plt.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Saved {out_path}")


def make_state_topology_plot(all_runs, test_summaries):
    # Test summaries order from test_suite.log:
    # 0: standalone pstree (Baseline)
    # 1: TC1 Multi-level
    # 2: TC2 Mixed States (SLEEPING, RUNNABLE, RUNNING, ZOMBIE)
    # 3: TC3 Orphan Case
    # 4: TC4 Subtree
    labels = ["Baseline\n(pstree)", "TC1\nMulti-Level", "TC2\nMixed States", "TC3\nOrphan Case"]
    selected = test_summaries[:4]

    # Also add WideFan_24 and Mixed_32 from Run 1 topology data
    if all_runs and all_runs[0]["topology"]:
        for topo in all_runs[0]["topology"]:
            if topo["name"] in ("WideFan_24", "Mixed_32"):
                labels.append(topo["name"].replace("_", "\n"))
                selected.append({
                    "active": topo["active"],
                    "SLEEPING": topo["sleep"],
                    "RUNNABLE": 0,
                    "RUNNING": topo["run"],
                    "ZOMBIE": 0,
                    "max_depth": topo["max_depth"],
                })

    sleep_vals = [s["SLEEPING"] for s in selected]
    runble_vals = [s["RUNNABLE"] for s in selected]
    run_vals = [s["RUNNING"] for s in selected]
    zomb_vals = [s["ZOMBIE"] for s in selected]
    depths = [s["max_depth"] for s in selected]

    x = np.arange(len(labels))
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(10.8, 4.3), dpi=300)
    fig.patch.set_facecolor("white")

    w = 0.55
    p1 = ax1.bar(x, sleep_vals, w, label="SLEEPING", color="#2e86c1")
    p2 = ax1.bar(x, runble_vals, w, bottom=sleep_vals, label="RUNNABLE", color="#f39c12")
    bot2 = np.array(sleep_vals) + np.array(runble_vals)
    p3 = ax1.bar(x, run_vals, w, bottom=bot2, label="RUNNING", color="#27ae60")
    bot3 = bot2 + np.array(run_vals)
    p4 = ax1.bar(x, zomb_vals, w, bottom=bot3, label="ZOMBIE", color="#c0392b")

    for i, total in enumerate(bot3 + np.array(zomb_vals)):
        ax1.text(x[i], total + 0.5, str(int(total)), ha="center", va="bottom",
                 fontsize=8.5, fontweight="bold")

    ax1.set_title("Process State Breakdown Across Scenarios", fontsize=10.5, fontweight="bold", color="#1b2631")
    ax1.set_xticks(x)
    ax1.set_xticklabels(labels, fontsize=8.5)
    ax1.set_ylabel("Process Count", fontsize=9.5)
    ax1.set_ylim(0, max(bot3 + np.array(zomb_vals)) * 1.18 + 1)
    ax1.legend(fontsize=8, loc="upper left")
    ax1.grid(True, axis="y", linestyle="--", alpha=0.4)

    # Right: Max observed tree depth across scenarios
    bars = ax2.bar(x, depths, w, color="#7d3c98", edgecolor="#4a235a", alpha=0.88)
    for b, d in zip(bars, depths):
        ax2.text(b.get_x() + b.get_width() / 2.0, b.get_height() + 0.12, f"Depth {d}",
                 ha="center", va="bottom", fontsize=8.5, fontweight="bold")
    ax2.set_title("Maximum Observed Hierarchy Depth\n(Root init = Depth 0)", fontsize=10.5, fontweight="bold", color="#1b2631")
    ax2.set_xticks(x)
    ax2.set_xticklabels(labels, fontsize=8.5)
    ax2.set_ylabel("Tree Depth (levels)", fontsize=9.5)
    ax2.set_ylim(0, max(depths) + 1.5)
    ax2.grid(True, axis="y", linestyle="--", alpha=0.4)

    plt.tight_layout()
    out_path = os.path.join(PLOTS_DIR, "plot2_state_and_topology.png")
    plt.savefig(out_path, dpi=300, bbox_inches="tight")
    plt.close(fig)
    print(f"Saved {out_path}")


def main():
    os.makedirs(PLOTS_DIR, exist_ok=True)
    all_runs = load_results()
    test_summaries = parse_test_summaries()
    make_latency_plot(all_runs)
    make_state_topology_plot(all_runs, test_summaries)


if __name__ == "__main__":
    main()
