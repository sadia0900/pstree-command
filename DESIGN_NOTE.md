# Assignment 2: Core Implementation — Design Note
**Course:** CS333: Operating System (2+1) — Fall 2026  
**Institution:** National University of Sciences & Technology (NUST), SEECS  
**Instructor:** Asst Prof Mobeena Shahzad, LE Yusra  
**Assigned Module:** Module 4 — `pstree` command  
**Team (Group 4):**  
- **Sadia Ahmad** (Reg No: 00000524254)  
- **Sadia Halima** (Reg No: 00000506955)  
**Submission Due Date:** 15th November, 2026  
**Target CLO:** CLO-3: Display the Use of OS services in programs and APIs (BT Level P-4)  

---

## 1. Module Overview & Core Requirements

As specified in the course document for **Module 4: pstree command (Assignment 2 — Core requirement)**:
1. **Parent-Child Relationships:** Display process hierarchy using **Process IDs (PIDs)**, **Parent Process IDs (PPIDs)**, and **process names**.
2. **Consistent Root Policy:** Establish a universal root node (`init`, PID 1, PPID 0) from which all active user processes descend.
3. **Missing-Parent Policy:** Detect and display any active process whose parent has terminated or cannot be traced to root.
4. **Filter Inactive Slots:** Scan the kernel process table (`proc[NPROC]`) and strictly omit `UNUSED` entries to prevent ghost/stale records.
5. **Testing Requirements:**
   - Multi-level hierarchy test (Parent with multiple children and at least one grandchild).
   - Behavior test when a parent exits before a child (orphaned process reparenting).
   - Boundary and failure test (invalid system call parameters).

---

## 2. Architecture & How It Works

The core functionality spans two layers: a kernel-space system call (`getprocs`) and a user-space utility (`pstree`).

```
+--------------------------------------------------------------------+
|                            USER SPACE                              |
|                                                                    |
|    $ pstree                     $ test_pstree                      |
|       |                               |                            |
|       +---------------+---------------+                            |
|                       |                                            |
|                       v                                            |
|              getprocs(buf, max)                                    |
+-----------------------|--------------------------------------------+
|                       | ecall (trap to kernel)                     |
|                       v                                            |
+--------------------------------------------------------------------+
|                           KERNEL SPACE                             |
|                                                                    |
|    sys_getprocs()   [kernel/sysproc.c]                             |
|       |                                                            |
|       v                                                            |
|    getprocs()       [kernel/proc.c]                                |
|       |                                                            |
|       +--> kalloc() 1 page temporary buffer                        |
|       +--> acquire(&wait_lock)                                     |
|       |      \--> for each p in proc[NPROC]:                       |
|       |             acquire(&p->lock)                              |
|       |             if (p->state != UNUSED):                       |
|       |                 record pid, ppid, state, name              |
|       |             release(&p->lock)                              |
|       +--> release(&wait_lock)                                     |
|       +--> copyout(cur->pagetable, cur->sz, uaddr, kbuf, len)      |
|       +--> kfree(kbuf)                                             |
+--------------------------------------------------------------------+
```

### 2.1 Locking & Race-Free Process Table Inspection
* **xv6 Lock Hierarchy:** Under xv6 conventions, `wait_lock` must **always** be acquired before acquiring any individual process's `p->lock`.
* In `getprocs()`, the kernel acquires `wait_lock` first. This locks the process tree structure against concurrent `fork()`, `kexit()`, or `kwait()` calls on other CPU cores while parent pointers are inspected.
* Each process's `p->lock` is held only while reading `p->pid`, `p->name`, and `p->state`.
* **Zero Spinlocks during `copyout()`:** Spinlocks disable CPU interrupts. Calling `copyout()` while holding spinlocks is dangerous and could trigger deadlocks on memory faults. Thus, data is gathered into a temporary page allocated with `kalloc()`, all locks are released, and `copyout()` is executed cleanly before `kfree()`.

### 2.2 Root and Orphan / Missing-Parent Policy
* **Universal Root:** The first process created in xv6 is `init` (PID 1), whose parent pointer is null (`ppid == 0`). `pstree` starts tree rendering at `init`.
* **Orphan Reparenting:** When a parent process terminates in xv6, `kexit()` invokes `reparent(p)`, which iterates through the process table and assigns any child processes to `initproc` (`pp->parent = initproc`). Therefore, when an intermediate parent exits before its child, the child is safely reparented to PID 1.
* **Missing-Parent Catchment:** If a process has a PPID that is not present in the active table and cannot be traced to `init`, `pstree` flags it under `[Missing-Parent / Disconnected Processes]` so no active process is ever omitted.

---

## 3. Files and Functions Changed

| File | Location | Changes & Functions Added |
| :--- | :--- | :--- |
| `kernel/procinfo.h` | **New file** | Defined `struct proc_info` containing `pid`, `ppid`, `state`, and `name[16]`. Shared across kernel and user space. |
| `kernel/syscall.h` | Line 24 | Added system call number `#define SYS_getprocs 23`. |
| `kernel/syscall.c` | Lines 106, 131 | Declared `extern uint64 sys_getprocs(void);` and registered `[SYS_getprocs] = sys_getprocs` in the syscall dispatch table. |
| `kernel/defs.h` | Line 107 | Added kernel function prototype: `int getprocs(uint64, int);`. |
| `kernel/sysproc.c` | End of file | Added `sys_getprocs(void)` wrapper to fetch and validate arguments via `argaddr()` and `argint()`. |
| `kernel/proc.c` | Top & End | Included `"procinfo.h"`. Implemented `getprocs(uint64 uaddr, int max)` with safe `wait_lock`/`p->lock` hierarchy, `kalloc()` buffering, and `copyout()`. |
| `user/user.h` | Lines 4, 29 | Added forward declaration `struct proc_info;` and user API prototype `int getprocs(struct proc_info *, int);`. |
| `user/usys.pl` | End of file | Added `entry("getprocs");` to auto-generate the user-space RISC-V assembly `ecall` stub. |
| `user/pstree.c` | **New file** | User command `pstree`: retrieves active processes, traverses parent-child relationships, implements root & missing-parent policies, and formats output with PIDs and names. |
| `user/test_pstree.c` | **New file** | Automated test program covering: (1) multi-level parent-children-grandchild hierarchy, (2) parent exiting before child (orphan reparenting), and (3) boundary/error cases. |
| `Makefile` | Lines 153-154 | Added `$U/_pstree\` and `$U/_test_pstree\` to `UPROGS`. |

---

## 4. Code Snippets

### 4.1 Safe Process Table Snapshot System Call (`kernel/proc.c`)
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

### 4.2 Core Hierarchy Traversal (`user/pstree.c`)
```c
static void
print_process_hierarchy(int idx, int depth)
{
  visited[idx] = 1;

  for (int i = 0; i < depth; i++)
    printf("  ");

  if (depth == 0) {
    printf("[Root] %s (PID: %d)\n", ptable[idx].name, ptable[idx].pid);
  } else {
    printf("-> %s (PID: %d, Parent PID: %d)\n",
           ptable[idx].name, ptable[idx].pid, ptable[idx].ppid);
  }

  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].ppid == ptable[idx].pid && !visited[i]) {
      print_process_hierarchy(i, depth + 1);
    }
  }
}
```

---

## 5. Test Suite & Verification Results

The implementation was built and tested in xv6 running under QEMU RISC-V (`make clean && make qemu`).

### 5.1 Standalone `pstree` Command Output
```text
$ pstree
=== xv6 Process Hierarchy (pstree) ===
[Root] init (PID: 1)
  -> sh (PID: 2, Parent PID: 1)
    -> pstree (PID: 3, Parent PID: 2)
```

### 5.2 Automated Test Program (`test_pstree`) Output
```text
$ test_pstree
=================================================================
   CS333 ASSIGNMENT 2: MODULE 4 (PSTREE CORE) AUTOMATED TESTS    
=================================================================

=================================================================
Test 1: Multi-level Hierarchy (Parent -> 2 Children -> 1 Grandchild)
=================================================================
-> Verified: Grandchild (PID 6) has Parent PID 4
-> Verified: Parent (PID 3) has Children (PID 4 and PID 5)

[Live pstree output during multi-level hierarchy test]:
=== xv6 Process Hierarchy (pstree) ===
[Root] init (PID: 1)
  -> sh (PID: 2, Parent PID: 1)
    -> test_pstree (PID: 3, Parent PID: 2)
      -> test_pstree (PID: 4, Parent PID: 3)
        -> test_pstree (PID: 6, Parent PID: 4)
      -> test_pstree (PID: 5, Parent PID: 3)
      -> pstree (PID: 7, Parent PID: 3)

>>> [TEST 1 PASSED]: Multi-level hierarchy verified successfully.

=================================================================
Test 2: Orphan Process Handling (Parent Exits Before Child)
=================================================================
-> Verified: Orphan process (PID 9) safely reparented to init (PPID 1)

[Live pstree output during orphan test]:
=== xv6 Process Hierarchy (pstree) ===
[Root] init (PID: 1)
  -> sh (PID: 2, Parent PID: 1)
    -> test_pstree (PID: 3, Parent PID: 2)
      -> pstree (PID: 10, Parent PID: 3)
  -> test_pstree (PID: 9, Parent PID: 1)

>>> [TEST 2 PASSED]: Orphan reparenting to init (PID 1) verified.

=================================================================
Test 3: System Call Boundary & Failure Cases (Invalid Inputs)
=================================================================
-> Verified: getprocs(NULL, 64) gracefully returned -1.
-> Verified: getprocs(ptable, -1) gracefully returned -1.
-> Verified: getprocs(ptable, 0) gracefully returned -1.

>>> [TEST 3 PASSED]: System call boundary and error handling verified.

=================================================================
   ALL ASSIGNMENT 2 CORE TEST CASES COMPLETED & PASSED!          
=================================================================
```

---

## 6. Known Limitations

1. **Snapshot Timing:** `getprocs` captures an instantaneous snapshot of the process table. If a short-lived process terminates between the time `getprocs` returns and the time `pstree` prints, it will reflect the state at snapshot time.
2. **Fixed Capacity:** The buffer size is bounded by xv6's `NPROC` constant (64 processes), which easily fits in a single 4096-byte page. Systems with larger process limits would require dynamic paging.
3. **User Stack Depth:** Recursive traversal consumes stack frames. Since `NPROC = 64`, maximum recursion depth is 64, consuming well under 1.5 KB of the 4 KB user stack page.

---

## 7. Submission Checklist & Run Instructions

### 7.1 How to Build & Run
1. Unzip `xv6_Group4_Module4.zip`.
2. In the extracted directory, build and launch xv6:
   ```bash
   make clean
   make qemu
   ```
3. Run the core user command:
   ```bash
   $ pstree
   ```
4. Run the automated test suite:
   ```bash
   $ test_pstree
   ```
5. Exit QEMU by pressing `Ctrl-A` then `x`.

---

## 8. Contribution Statement

| Team Member | Registration No | Specific Tasks & Contribution |
| :--- | :--- | :--- |
| **Sadia Ahmad** | 00000524254 | Designed `struct proc_info`, implemented the kernel system call `getprocs` and `sys_getprocs`, implemented spinlock and wait lock hierarchy in `proc.c`, authored user-space `pstree.c` core hierarchy traversal and missing-parent detection. |
| **Sadia Halima** | 00000506955 | Designed and implemented `user/test_pstree.c` covering multi-level processes, intermediate parent termination (orphan reparenting), and boundary/failure cases; verified QEMU build and co-authored this Design Note. |
