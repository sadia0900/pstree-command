#!/usr/bin/env python3
"""
Automated QEMU Experiment & Test Runner for CS333 Module 4 (pstree Extension).
Runs inside the xv6-riscv root directory in Linux/WSL:
  1. Verifies clean build (`make clean && make fs.img kernel/kernel`).
  2. Executes `pstree`, `test_pstree`, and `pstree <bad_args>` under QEMU (CPUS=1).
  3. Executes 3 independent repeated runs of `bench_pstree` under QEMU (CPUS=1).
  4. Saves raw transcripts and structured JSON/CSV metrics for plotting & reporting.
"""

import csv
import json
import os
import re
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SCRIPTS_DIR = os.path.join(ROOT, "scripts")
LOGS_DIR = os.path.join(SCRIPTS_DIR, "logs")


def run_qemu_commands(commands, cpus=1, timeout=60):
    """Launch xv6 in QEMU, feed shell commands after prompt, return full output."""
    cmd = [
        "qemu-system-riscv64",
        "-machine", "virt",
        "-bios", "none",
        "-kernel", os.path.join(ROOT, "kernel", "kernel"),
        "-m", "128M",
        "-smp", str(cpus),
        "-nographic",
        "-global", "virtio-mmio.force-legacy=false",
        "-drive", f"file={os.path.join(ROOT, 'fs.img')},if=none,format=raw,id=x0",
        "-device", "virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0",
    ]
    proc = subprocess.Popen(
        cmd,
        cwd=ROOT,
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        bufsize=1,
    )

    output_chunks = []
    booted = False
    start = time.time()

    # Read until initial shell prompt "$ "
    buf = ""
    while time.time() - start < timeout:
        ch = proc.stdout.read(1)
        if not ch:
            break
        buf += ch
        output_chunks.append(ch)
        if buf.endswith("$ "):
            booted = True
            break

    if not booted:
        proc.kill()
        raise RuntimeError("QEMU failed to reach initial shell prompt.\n" + "".join(output_chunks))

    for shell_cmd, done_marker in commands:
        proc.stdin.write(shell_cmd + "\n")
        proc.stdin.flush()
        buf = ""
        cmd_start = time.time()
        while time.time() - cmd_start < timeout:
            ch = proc.stdout.read(1)
            if not ch:
                break
            buf += ch
            output_chunks.append(ch)
            if done_marker:
                if done_marker in buf and buf.endswith("$ "):
                    break
            elif buf.endswith("$ "):
                break

    # Terminate QEMU cleanly (Ctrl-A x)
    try:
        proc.stdin.write("\x01x")
        proc.stdin.flush()
        proc.wait(timeout=5)
    except Exception:
        proc.kill()
        proc.wait()

    return "".join(output_chunks)


def parse_bench_output(text):
    scale_rows = []
    topo_rows = []
    for line in text.splitlines():
        line = line.strip()
        if line.startswith("SCALE_DATA,"):
            kv = {}
            for part in line.split(",")[1:]:
                k, v = part.split("=", 1)
                kv[k] = int(v)
            scale_rows.append(kv)
        elif line.startswith("TOPO_DATA,"):
            kv = {}
            for part in line.split(",")[1:]:
                k, v = part.split("=", 1)
                kv[k] = v if k == "name" else int(v)
            topo_rows.append(kv)
    return scale_rows, topo_rows


def main():
    os.makedirs(LOGS_DIR, exist_ok=True)

    print("[1/4] Running clean build (make clean && make fs.img kernel/kernel)...")
    subprocess.run(["make", "clean"], cwd=ROOT, check=True)
    subprocess.run(["make", "fs.img", "kernel/kernel"], cwd=ROOT, check=True)

    print("[2/4] Running pstree and test_pstree verification suite (CPUS=1)...")
    test_log = run_qemu_commands(
        [
            ("pstree", "Summary:"),
            ("test_pstree", "ALL 5 PROJECT EXTENSION TEST CASES PASSED!"),
        ],
        cpus=1,
        timeout=90,
    )
    with open(os.path.join(LOGS_DIR, "test_suite.log"), "w", encoding="utf-8") as f:
        f.write(test_log)

    if "ALL 5 PROJECT EXTENSION TEST CASES PASSED!" not in test_log:
        print("ERROR: test_pstree did not pass! Check scripts/logs/test_suite.log")
        sys.exit(1)
    print("    -> All 5 test cases passed!")

    print("[3/4] Running 3 independent benchmark runs (CPUS=1)...")
    all_runs = []
    for run_idx in range(1, 4):
        print(f"    -> Run {run_idx}/3...")
        raw = run_qemu_commands([("bench_pstree 30000", "BENCH_DONE")], cpus=1, timeout=240)
        with open(os.path.join(LOGS_DIR, f"bench_run{run_idx}.log"), "w", encoding="utf-8") as f:
            f.write(raw)
        scale_rows, topo_rows = parse_bench_output(raw)
        all_runs.append({"run": run_idx, "scaling": scale_rows, "topology": topo_rows})

    print("[4/4] Saving aggregated results to scripts/results.json and scripts/results.csv...")
    results_json = os.path.join(SCRIPTS_DIR, "results.json")
    with open(results_json, "w", encoding="utf-8") as f:
        json.dump(all_runs, f, indent=2)

    results_csv = os.path.join(SCRIPTS_DIR, "results.csv")
    with open(results_csv, "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f)
        writer.writerow(["run", "extra", "active", "iters", "ticks_snap", "ticks_full", "us_snap_per_call", "us_full_per_call", "sleep", "run_cnt", "runble", "zomb"])
        for r in all_runs:
            for row in r["scaling"]:
                # xv6 QEMU timer tick = 100 ms (1,000,000 cycles @ 10 MHz)
                us_snap = (row["ticks_snap"] * 100000.0) / row["iters"]
                us_full = (row["ticks_full"] * 100000.0) / row["iters"]
                writer.writerow([
                    r["run"], row["extra"], row["active"], row["iters"],
                    row["ticks_snap"], row["ticks_full"],
                    f"{us_snap:.2f}", f"{us_full:.2f}",
                    row["sleep"], row["run"], row["runble"], row["zomb"],
                ])

    print("Experiments complete! Logs and data saved under scripts/.")


if __name__ == "__main__":
    main()
