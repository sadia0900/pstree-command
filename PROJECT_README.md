# CS333 Operating Systems (Fall 2026) — Project Submission
**Module 4: `pstree` Command (Core + Extension)**  
**Institution:** National University of Sciences & Technology (NUST), SEECS  
**Course / Section:** CS333: Operating System (2+1) — BSAI-1 (Fall 2026)  
**Instructors:** Asst Prof Mobeena Shahzad, LE Yusra  
**Group 4 Members:**
- **Sadia Ahmad** (Reg No: `00000524254`)
- **Sadia Halima** (Reg No: `00000506955`)

---

## 1. Build & Run Instructions (Reproducible)

From the root of the extracted `xv6-riscv` directory:

```bash
# 1. Clean build and boot xv6 with 1 CPU (recommended for reproducible scheduling/state output)
make clean && make qemu CPUS=1
```

Inside the xv6 shell (`$ `):

```bash
# Run extended pstree (indented hierarchy, process states, summary footer)
$ pstree

# Optional: inspect subtree rooted at a specific PID (e.g., PID 2 = sh)
$ pstree 2

# Run automated 5-case verification suite (multi-level, all 4 states, orphan, subtree/truncation, failures)
$ test_pstree

# Run quantitative scaling & topology benchmark (30,000 iterations/point)
$ bench_pstree 30000
```

Press `Ctrl-A` then `x` to exit QEMU.

---

## 2. Automated Evaluation & Plotting Scripts

Included under `scripts/`:
- `scripts/run_experiments.py` — Cleanly builds xv6, runs `pstree` and `test_pstree`, executes 3 independent QEMU (`CPUS=1`) runs of `bench_pstree 30000`, and records raw logs (`scripts/logs/`) plus parsed metrics (`scripts/results.json`, `scripts/results.csv`).
- `scripts/generate_plots.py` — Reads `scripts/results.json` and `scripts/logs/test_suite.log` to generate the report figures under `scripts/plots/`.

Run them from the `xv6-riscv` root:
```bash
python3 scripts/run_experiments.py
python3 scripts/generate_plots.py
```

---

## 3. Modified & Added Source Files

| File | Role |
|------|------|
| `kernel/procinfo.h` | Shared `struct proc_info` and symbolic `PROC_*` state constants (`UNUSED`..`ZOMBIE`) |
| `kernel/syscall.h`, `kernel/syscall.c` | Registered `SYS_getprocs` (`23`) -> `sys_getprocs` |
| `kernel/defs.h`, `kernel/sysproc.c`, `kernel/proc.c` | Argument validation and safe `getprocs()` kernel snapshot (`wait_lock` -> `p->lock` ordering, `kalloc()` staging buffer, `copyout()` after lock release) |
| `user/user.h`, `user/usys.pl` | User-space `getprocs()` declaration and RISC-V `ecall` stub |
| `user/pstree.c` | Extended `pstree`: PID-sorted deterministic tree, ASCII branch guides (`|-- `, `` `-- ``, `|   `), process states (`[SLEEPING]`, `[RUNNABLE]`, `[RUNNING]`, `[ZOMBIE]`, `[USED]`), consistent orphan presentation under `init`, missing-parent subtree fallback, summary footer, and `[pid]` subtree filter |
| `user/test_pstree.c` | 5-part automated verification suite covering normal, multi-level, multi-state, orphan, truncation, and failure cases |
| `user/bench_pstree.c` | Controlled scaling (`N = 3..51`) and topology benchmark program |
| `Makefile` | Added `_pstree`, `_test_pstree`, and `_bench_pstree` to `UPROGS` |

---

## 4. References & Tool Citations
1. MIT PDOS `xv6-riscv` source repository: https://github.com/mit-pdos/xv6-riscv
2. Russ Cox, Frans Kaashoek, and Robert Morris, *xv6: a simple, Unix-like teaching operating system* (RISC-V edition): https://github.com/mit-pdos/xv6-riscv-book
3. AI coding assistant (Google Antigravity / Gemini) was used to help draft boilerplate test scaffolding, benchmark parsing/plotting scripts, and Report PDF formatting; all kernel/user code and experimental logs were reviewed, compiled, executed in QEMU, and verified by Group 4 members.
