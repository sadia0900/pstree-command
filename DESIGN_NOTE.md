# CS333: Operating Systems — Assignment 2 Design Note
**National University of Sciences & Technology (NUST)**  
**School of Electrical Engineering and Computer Science (SEECS)**  
**Semester:** Fall 2026 | **Course:** CS333: Operating System (2+1)  
**Instructor:** Asst Prof Mobeena Shahzad, LE Yusra  
**Assigned Module:** Module 4 — `pstree` command  
**Team (Group 4):**  
- **Sadia Ahmad** (Reg No: 00000524254)  
- **Sadia Halima** (Reg No: 00000506955)  

---

## 1. Executive Summary & Objective

The objective of Module 4 is to implement a robust, safe `pstree` facility in the **xv6-riscv** operating system. The solution exposes a safe snapshot of process-table hierarchy through a new kernel system call (`getprocs`) and provides a user-space utility (`pstree`) that reconstructs and visualizes the process parent-child relationships as an indented tree with process states.

### Core & Extension Requirements Addressed:
1. **Parent-Child Hierarchy:** Reconstruct process relationships using Process IDs (PIDs), Parent Process IDs (PPIDs), and process names.
2. **Filtering Inactive Slots:** Ignore `UNUSED` process-table slots to prevent ghost processes.
3. **Consistent Root Policy:** Designate `init` (PID 1) / PPID 0 as the root of all user processes.
4. **Missing-Parent & Orphan Policy:** Correctly detect and visualize orphaned processes that are reparented to `init` by xv6 upon parent termination, ensuring no active process is dropped.
5. **Indentation & State Presentation:** Recursively indent descendants using tree-branch formatting (`  |-- `) and display each process's execution state (`SLEEPING`, `RUNNING`, `RUNNABLE`, `ZOMBIE`).
6. **Automated Verification:** Comprehensive test suite (`test_pstree`) verifying multi-level hierarchies, parent-before-child termination (orphans), and system call boundary error handling.

---

## 2. Architecture & How It Works

```
+-------------------------------------------------------------------+
|                           USER SPACE                              |
|                                                                   |
|   $ pstree                   $ test_pstree                        |
|      |                             |                              |
|      +-------------+---------------+                              |
|                    |                                              |
|                    v                                              |
|          getprocs(buf, max)                                       |
+--------------------|----------------------------------------------+
|                    | ecall (trap to supervisor mode)              |
|                    v                                              |
+-------------------------------------------------------------------+
|                          KERNEL SPACE                             |
|                                                                   |
|   sys_getprocs()  [kernel/sysproc.c]                              |
|      |                                                            |
|      v                                                            |
|   getprocs()      [kernel/proc.c]                                 |
|      |                                                            |
|      +--> kalloc() 1 page temporary buffer                        |
|      +--> acquire(&wait_lock)                                     |
|      |      \--> for each p in proc[NPROC]:                       |
|      |             acquire(&p->lock)                              |
|      |             if (p->state != UNUSED):                       |
|      |                 record pid, ppid, state, name              |
|      |             release(&p->lock)                              |
|      +--> release(&wait_lock)                                     |
|      +--> copyout(cur->pagetable, cur->sz, uaddr, kbuf, size)     |
|      +--> kfree(kbuf)                                             |
+-------------------------------------------------------------------+
```

### 2.1 Locking & Race-Free Snapshot Acquisition
In xv6, accessing process parent pointers (`p->parent`) and states (`p->state`) across the entire table could cause race conditions or deadlocks if lock acquisition ordering is violated.
* **Lock Hierarchy:** According to xv6 conventions, `wait_lock` must **always** be acquired before acquiring any individual process's `p->lock`.
* In `getprocs()`, the kernel first acquires `wait_lock`. This prevents other CPUs from calling `fork()`, `kexit()`, or `kwait()` while the parent-child relationships are being inspected.
* For each process entry, `acquire(&p->lock)` protects `p->state`, `p->pid`, and `p->name`.
* **Zero Locks During `copyout()`:** Spinlocks disable interrupts on the core. Holding spinlocks during user-space memory copies can lead to deadlocks if memory faults occur. Hence, `getprocs()` collects data into a temporary kernel page allocated via `kalloc()`, releases `wait_lock` and all process locks, and *then* executes `copyout()`, safely freeing the temporary buffer with `kfree()`.

### 2.2 Root & Missing-Parent Policy
* **Universal Root:** In xv6, the first user process is `init` (PID 1). Its parent pointer is null (`ppid == 0`). `pstree` starts tree rendering at PID 1.
* **Orphan Handling:** When a process exits in xv6, `kexit()` invokes `reparent(p)`, which iterates over all active processes and re-assigns any abandoned children directly to `initproc` (`pp->parent = initproc`). Therefore, when a parent exits before its child, the orphan becomes a direct child of `init`.
* **Missing-Parent Catchment:** If any active process in the table has a parent PID that does not exist in the active process table and cannot be traced to `init`, `pstree` maintains a `visited[]` table and displays it under a dedicated `[Orphaned / Missing-Parent Processes]` section, preventing any silently lost processes.

---

## 3. Files and Functions Modified

| File | Location | Changes Made |
| :--- | :--- | :--- |
| `kernel/procinfo.h` | **New file** | Defined `struct proc_info` containing `pid`, `ppid`, `state`, and `name[16]`. Shared across kernel and user space. |
| `kernel/syscall.h` | Line 24 | Added `#define SYS_getprocs 23`. |
| `kernel/syscall.c` | Lines 106, 131 | Added `extern uint64 sys_getprocs(void);` and registered `[SYS_getprocs] = sys_getprocs` in the system call table. |
| `kernel/defs.h` | Line 107 | Added function prototype: `int getprocs(uint64, int);`. |
| `kernel/sysproc.c` | End of file | Implemented `sys_getprocs(void)` wrapper: extracts `uaddr` and `max` using `argaddr()` and `argint()`, validates bounds, and delegates to `getprocs()`. |
| `kernel/proc.c` | Top & End | Included `"procinfo.h"`. Implemented `getprocs(uint64 uaddr, int max)` with safe `wait_lock` and `p->lock` locking, `kalloc()` buffering, and `copyout()`. |
| `user/user.h` | Lines 4, 29 | Added forward declaration `struct proc_info;` and prototype `int getprocs(struct proc_info *, int);`. |
| `user/usys.pl` | End of file | Added `entry("getprocs");` to generate RISC-V assembly system call stub (`ecall`). |
| `user/pstree.c` | **New file** | Implemented the `pstree` utility: calls `getprocs()`, parses the process hierarchy, renders recursive indentation (`  \|-- `), formats states, and handles orphans. |
| `user/test_pstree.c` | **New file** | Implemented an automated test suite containing Test 1 (multi-level), Test 2 (orphan reparenting), and Test 3 (boundary conditions). |
| `Makefile` | Lines 153-154 | Added `$U/_pstree\` and `$U/_test_pstree\` to `UPROGS`. |

---

## 4. Key Code Snippets

### 4.1 System Call Implementation (`kernel/proc.c`)
```c
// Return process table entries for active processes.
int
getprocs(uint64 uaddr, int max)
{
  struct proc *p;
  struct proc *cur = myproc();
  struct proc_info *kbuf;
  int count = 0;

  if (max <= 0)
    return -1;
  if (max > NPROC)
    max = NPROC;

  kbuf = (struct proc_info *)kalloc();
  if (kbuf == 0)
    return -1;

  acquire(&wait_lock);
  for (p = proc; p < &proc[NPROC] && count < max; p++) {
    acquire(&p->lock);
    if (p->state != UNUSED) {
      kbuf[count].pid = p->pid;
      kbuf[count].state = (int)p->state;
      if (p->parent) {
        kbuf[count].ppid = p->parent->pid;
      } else {
        kbuf[count].ppid = 0;
      }
      safestrcpy(kbuf[count].name, p->name, sizeof(kbuf[count].name));
      count++;
    }
    release(&p->lock);
  }
  release(&wait_lock);

  if (copyout(cur->pagetable, cur->sz, uaddr, (char *)kbuf, 
              count * sizeof(struct proc_info)) < 0) {
    kfree((void *)kbuf);
    return -1;
  }

  kfree((void *)kbuf);
  return count;
}
```

### 4.2 Recursive Tree Formatter (`user/pstree.c`)
```c
static void
print_subtree(int idx, int depth)
{
  visited[idx] = 1;

  // Print indentation prefix with tree branch connectors
  for (int i = 0; i < depth; i++) {
    if (i == depth - 1)
      printf("  |-- ");
    else
      printf("  |   ");
  }

  printf("%s (PID: %d, State: %s)\n",
         ptable[idx].name,
         ptable[idx].pid,
         get_statename(ptable[idx].state));

  // Find and recursively print all children of this process
  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].ppid == ptable[idx].pid && !visited[i]) {
      print_subtree(i, depth + 1);
    }
  }
}
```

---

## 5. Verification & Test Execution Results

Build verification executed cleanly with:
```bash
make clean && make qemu
```

### 5.1 Standalone `pstree` Execution
Running `pstree` from the shell prompt:
```
$ pstree
=== xv6 Process Tree ===
init (PID: 1, State: SLEEPING)
  |-- sh (PID: 2, State: SLEEPING)
  |     |-- pstree (PID: 3, State: RUNNING)
```

### 5.2 Automated Test Suite (`test_pstree`) Output
```
$ test_pstree
=================================================================
      CS333 OS PROJECT - MODULE 4 (PSTREE) AUTOMATED TESTS       
=================================================================

=================================================================
Test 1: Multi-level Hierarchy (Parent -> 2 Children -> 1 Grandchild)
=================================================================
-> Verified: Grandchild (PID 6) has Parent PID 4
-> Verified: Parent (PID 3) has Children (PID 4 and PID 5)

[Live pstree output during multi-level hierarchy test]:
=== xv6 Process Tree ===
init (PID: 1, State: SLEEPING)
  |-- sh (PID: 2, State: SLEEPING)
  |     |-- test_pstree (PID: 3, State: SLEEPING)
  |     |     |-- test_pstree (PID: 4, State: SLEEPING)
  |     |     |     |-- test_pstree (PID: 6, State: SLEEPING)
  |     |     |-- test_pstree (PID: 5, State: SLEEPING)
  |     |     |-- pstree (PID: 7, State: RUNNING)

>>> [TEST 1 PASSED]: Multi-level hierarchy verified successfully.

=================================================================
Test 2: Orphan Process Handling (Parent Exits Before Child)
=================================================================
-> Verified: Orphan process (PID 9) reparented to init (PPID 1)

[Live pstree output during orphan test]:
=== xv6 Process Tree ===
init (PID: 1, State: SLEEPING)
  |-- sh (PID: 2, State: SLEEPING)
  |     |-- test_pstree (PID: 3, State: SLEEPING)
  |     |     |-- pstree (PID: 10, State: RUNNING)
  |-- test_pstree (PID: 9, State: SLEEPING)

>>> [TEST 2 PASSED]: Orphan reparenting to init (PID 1) verified.

=================================================================
Test 3: System Call Boundary & Failure Cases (Invalid Inputs)
=================================================================
-> Verified: getprocs(NULL, 64) gracefully returned -1.
-> Verified: getprocs(ptable, -1) gracefully returned -1.
-> Verified: getprocs(ptable, 0) gracefully returned -1.

>>> [TEST 3 PASSED]: System call boundary and error handling verified.

=================================================================
      ALL MODULE 4 (PSTREE) TEST CASES COMPLETED & PASSED!       
=================================================================
```

---

## 6. Known Limitations

1. **Snapshot Nature:** The process tree reflects an instantaneous snapshot captured at the moment `getprocs` was executed. High-frequency short-lived processes might exit between system call return and user-space formatting.
2. **Fixed Table Capacity (`NPROC = 64`):** xv6 configures a maximum of 64 processes. The user-space buffer accommodates up to 64 items (fitting comfortably within a single 4096-byte page). If `NPROC` is increased in the future, dynamic sizing or multi-page buffers would be required.
3. **Deep Recursion Limit:** In extreme, synthetic cases with dozens of nested child processes, stack depth in user space is bounded by the xv6 user stack page limit (1 page = 4 KB). Given `NPROC = 64`, maximum recursion depth is 64, requiring well under 2 KB of stack space.

---

## 7. Submission Instructions for NUST LMS

1. **Run Clean & Create Source Archive:**
   ```bash
   cd ~/xv6-riscv
   make clean
   cd ..
   zip -r xv6_Group4_Module4_Assignment2.zip xv6-riscv/ -x "*.git*"
   ```
2. **Export this Design Note as PDF:**
   Convert this document into `Design_Note_Group4.pdf`.
3. **Upload both files to NUST LMS** prior to the deadline.

---

## 8. Contribution Statement

| Team Member | Registration No | Responsibilities & Contribution |
| :--- | :--- | :--- |
| **Sadia Ahmad** | 00000524254 | Designed the `struct proc_info` interface, implemented kernel system call `getprocs` and `sys_getprocs`, implemented synchronization with `wait_lock` and process spinlocks, wrote the `pstree` recursive tree formatting and missing-parent detection logic. |
| **Sadia Halima** | 00000506955 | Designed and implemented the automated test suite `user/test_pstree.c` (multi-level hierarchy, intermediate parent exit reparenting, and boundary/failure checks), validated QEMU test outputs, and co-authored the Design Note and documentation. |
