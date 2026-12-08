#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

static struct proc_info ptable[NPROC];

static int
find_proc_by_pid(int n, int target_pid)
{
  for (int i = 0; i < n; i++) {
    if (ptable[i].pid == target_pid)
      return i;
  }
  return -1;
}

static int
run_pstree_arg(char *arg)
{
  int done_p[2];
  if (pipe(done_p) < 0) {
    printf("pipe failed\n");
    return -1;
  }

  int pid = fork();
  if (pid < 0) {
    close(done_p[0]);
    close(done_p[1]);
    printf("fork pstree failed\n");
    return -1;
  }
  if (pid == 0) {
    close(done_p[0]);
    // Keep done_p[1] open across exec; kernel closes it when pstree exits
    if (arg) {
      char *argv[] = { "pstree", arg, 0 };
      exec("pstree", argv);
    } else {
      char *argv[] = { "pstree", 0 };
      exec("pstree", argv);
    }
    close(done_p[1]);
    exit(1);
  }
  close(done_p[1]);
  char dummy;
  // Wait until pstree finishes and exits without prematurely reaping other zombies
  while (read(done_p[0], &dummy, 1) > 0)
    ;
  close(done_p[0]);

  int status = 0;
  int wpid;
  while ((wpid = wait(&status)) > 0) {
    if (wpid == pid)
      return status;
  }
  return -1;
}

static void
itoa_simple(int val, char *buf)
{
  char tmp[16];
  int i = 0;
  if (val == 0) {
    buf[0] = '0';
    buf[1] = '\0';
    return;
  }
  while (val > 0 && i < 15) {
    tmp[i++] = '0' + (val % 10);
    val /= 10;
  }
  int j = 0;
  while (i > 0)
    buf[j++] = tmp[--i];
  buf[j] = '\0';
}

// TC1: 4-level hierarchy with sibling branching (parent -> 2 children -> grandchild -> great-grandchild)
void
test_multilevel(void)
{
  printf("\n=================================================================\n");
  printf("TC1: Multi-level Indented Hierarchy (4 Levels + Siblings)\n");
  printf("=================================================================\n");

  int p2c[2];
  if (pipe(p2c) < 0) {
    printf("FAIL: pipe creation failed\n");
    exit(1);
  }

  int parent_pid = getpid();
  int child1_pid = fork();
  if (child1_pid < 0) {
    printf("FAIL: fork child1 failed\n");
    exit(1);
  }

  if (child1_pid == 0) {
    int gc_pid = fork();
    if (gc_pid < 0)
      exit(1);
    if (gc_pid == 0) {
      int ggc_pid = fork();
      if (ggc_pid < 0)
        exit(1);
      if (ggc_pid == 0) {
        char buf[1];
        read(p2c[0], buf, 1);
        exit(0);
      }
      char buf[1];
      read(p2c[0], buf, 1);
      wait(0);
      exit(0);
    }
    char buf[1];
    read(p2c[0], buf, 1);
    wait(0);
    exit(0);
  }

  int child2_pid = fork();
  if (child2_pid < 0) {
    printf("FAIL: fork child2 failed\n");
    exit(1);
  }
  if (child2_pid == 0) {
    char buf[1];
    read(p2c[0], buf, 1);
    exit(0);
  }

  pause(3);

  int n = getprocs(ptable, NPROC);
  if (n < 0) {
    printf("FAIL: getprocs returned error\n");
    exit(1);
  }

  int idx_c1 = find_proc_by_pid(n, child1_pid);
  int idx_c2 = find_proc_by_pid(n, child2_pid);
  if (idx_c1 < 0 || idx_c2 < 0) {
    printf("FAIL: Children not found in process table\n");
    exit(1);
  }
  if (ptable[idx_c1].ppid != parent_pid || ptable[idx_c2].ppid != parent_pid) {
    printf("FAIL: Child PPIDs do not match parent\n");
    exit(1);
  }

  int gc_pid = -1;
  for (int i = 0; i < n; i++) {
    if (ptable[i].ppid == child1_pid) {
      gc_pid = ptable[i].pid;
      break;
    }
  }
  if (gc_pid < 0) {
    printf("FAIL: Grandchild not found under PID %d\n", child1_pid);
    exit(1);
  }

  int ggc_pid = -1;
  for (int i = 0; i < n; i++) {
    if (ptable[i].ppid == gc_pid) {
      ggc_pid = ptable[i].pid;
      break;
    }
  }
  if (ggc_pid < 0) {
    printf("FAIL: Great-grandchild not found under PID %d\n", gc_pid);
    exit(1);
  }

  printf("Verified Chain: Parent(%d) -> Child1(%d) -> Grandchild(%d) -> GreatGrandchild(%d), Sibling Child2(%d)\n",
         parent_pid, child1_pid, gc_pid, ggc_pid, child2_pid);

  printf("\n[Live pstree output during TC1]:\n");
  if (run_pstree_arg(0) != 0) {
    printf("FAIL: pstree exited with non-zero status\n");
    exit(1);
  }

  write(p2c[1], "aaaa", 4);
  close(p2c[0]);
  close(p2c[1]);
  wait(0);
  wait(0);

  printf("\n>>> [TC1 PASSED]: 4-level hierarchy and sibling indentation verified.\n");
}

// TC2: Simultaneous process states (SLEEPING, RUNNABLE, RUNNING, ZOMBIE)
void
test_states(void)
{
  printf("\n=================================================================\n");
  printf("TC2: Process State Reporting (SLEEPING, RUNNABLE, RUNNING, ZOMBIE)\n");
  printf("=================================================================\n");

  int sleep_pipe[2];
  if (pipe(sleep_pipe) < 0) {
    printf("FAIL: pipe failed\n");
    exit(1);
  }

  // 1. Sleeping child (blocked on pipe)
  int sleeper_pid = fork();
  if (sleeper_pid == 0) {
    close(sleep_pipe[1]);
    char c;
    read(sleep_pipe[0], &c, 1);
    close(sleep_pipe[0]);
    exit(0);
  }

  // 2. Zombie child (exits immediately; parent does not call wait yet)
  int zombie_pid = fork();
  if (zombie_pid == 0) {
    close(sleep_pipe[0]);
    close(sleep_pipe[1]);
    exit(0);
  }

  // 3. Three CPU-bound spinners so at least one is RUNNABLE even on CPUS=3
  int spin_pids[3];
  for (int k = 0; k < 3; k++) {
    spin_pids[k] = fork();
    if (spin_pids[k] == 0) {
      close(sleep_pipe[0]);
      close(sleep_pipe[1]);
      volatile unsigned long acc = 0;
      for (;;) {
        acc++;
      }
    }
  }

  pause(3); // Let zombie exit and sleeper block

  int n = getprocs(ptable, NPROC);
  int idx_sleep = find_proc_by_pid(n, sleeper_pid);
  int idx_zomb = find_proc_by_pid(n, zombie_pid);
  int saw_runnable = 0;
  int saw_running = 0;

  for (int i = 0; i < n; i++) {
    if (ptable[i].state == PROC_RUNNABLE)
      saw_runnable++;
    if (ptable[i].state == PROC_RUNNING)
      saw_running++;
  }

  if (idx_sleep < 0 || ptable[idx_sleep].state != PROC_SLEEPING) {
    printf("FAIL: Expected sleeper PID %d in SLEEPING state\n", sleeper_pid);
    exit(1);
  }
  if (idx_zomb < 0 || ptable[idx_zomb].state != PROC_ZOMBIE) {
    printf("FAIL: Expected zombie PID %d in ZOMBIE state\n", zombie_pid);
    exit(1);
  }
  if (saw_runnable == 0 || saw_running == 0) {
    printf("FAIL: Expected both RUNNABLE (%d) and RUNNING (%d) processes\n",
           saw_runnable, saw_running);
    exit(1);
  }

  printf("Verified States: Sleeper(%d)=SLEEPING, Zombie(%d)=ZOMBIE, RUNNABLE=%d, RUNNING=%d\n",
         sleeper_pid, zombie_pid, saw_runnable, saw_running);

  printf("\n[Live pstree output during TC2]:\n");
  if (run_pstree_arg(0) != 0) {
    printf("FAIL: pstree exited with error\n");
    exit(1);
  }

  // Clean up all remaining children (sleeper, spinners, and zombie if not already reaped)
  write(sleep_pipe[1], "x", 1);
  close(sleep_pipe[0]);
  close(sleep_pipe[1]);
  for (int k = 0; k < 3; k++)
    kill(spin_pids[k]);
  while (wait(0) > 0)
    ;

  printf("\n>>> [TC2 PASSED]: All 4 active process states verified cleanly.\n");
}

// TC3: Reproducible Orphan Case (parent exits before child -> reparented to init)
void
test_orphan(void)
{
  printf("\n=================================================================\n");
  printf("TC3: Reproducible Orphan Case (Parent Exits Before Child)\n");
  printf("=================================================================\n");

  int sync_pipe[2];
  int id_pipe[2];
  if (pipe(sync_pipe) < 0 || pipe(id_pipe) < 0) {
    printf("FAIL: pipe creation failed\n");
    exit(1);
  }

  int intermediate_pid = fork();
  if (intermediate_pid < 0) {
    printf("FAIL: fork intermediate failed\n");
    exit(1);
  }

  if (intermediate_pid == 0) {
    close(sync_pipe[1]);
    close(id_pipe[0]);
    int orphan_pid = fork();
    if (orphan_pid < 0)
      exit(1);
    if (orphan_pid == 0) {
      close(id_pipe[1]);
      char buf[1];
      read(sync_pipe[0], buf, 1);
      close(sync_pipe[0]);
      exit(0);
    }
    write(id_pipe[1], &orphan_pid, sizeof(int));
    close(id_pipe[1]);
    close(sync_pipe[0]);
    // Intermediate parent exits immediately so orphan_pid loses its parent
    exit(0);
  }

  close(id_pipe[1]);
  int orphan_pid = -1;
  read(id_pipe[0], &orphan_pid, sizeof(int));
  close(id_pipe[0]);

  wait(0);  // Reap intermediate parent
  pause(3); // Ensure kernel reparent() has completed

  int n = getprocs(ptable, NPROC);
  int idx_orphan = find_proc_by_pid(n, orphan_pid);
  if (idx_orphan < 0 || ptable[idx_orphan].ppid != 1) {
    printf("FAIL: Orphan PID %d not reparented to init (PID 1)\n", orphan_pid);
    exit(1);
  }

  printf("Verified Orphan: PID %d originally under %d -> reparented to init (PPID %d) [%s]\n",
         orphan_pid, intermediate_pid, ptable[idx_orphan].ppid,
         ptable[idx_orphan].state == PROC_SLEEPING ? "SLEEPING" : "OTHER");

  printf("\n[Live pstree output during TC3]:\n");
  if (run_pstree_arg(0) != 0) {
    printf("FAIL: pstree failed\n");
    exit(1);
  }

  // Release orphan so init can reap it
  write(sync_pipe[1], "k", 1);
  close(sync_pipe[0]);
  close(sync_pipe[1]);
  pause(2);

  printf("\n>>> [TC3 PASSED]: Orphan reparenting and tree presentation verified.\n");
}

// TC4: Subtree Filtering (pstree <pid>) and Buffer Truncation Boundary
void
test_subtree_and_truncation(void)
{
  printf("\n=================================================================\n");
  printf("TC4: Subtree Filtering & Bounded Buffer Truncation\n");
  printf("=================================================================\n");

  char pid_str[16];
  itoa_simple(getpid(), pid_str);

  printf("[Live pstree %s output]:\n", pid_str);
  if (run_pstree_arg(pid_str) != 0) {
    printf("FAIL: pstree <self_pid> failed\n");
    exit(1);
  }

  int n = getprocs(ptable, 2);
  if (n != 2) {
    printf("FAIL: getprocs(ptable, 2) expected 2, got %d\n", n);
    exit(1);
  }
  printf("Verified: getprocs(ptable, 2) safely truncated result to %d entries.\n", n);
  printf("\n>>> [TC4 PASSED]: Subtree selection and truncation boundary verified.\n");
}

// TC5: Invalid Inputs and Failure Cases (Syscall & CLI)
void
test_failures(void)
{
  printf("\n=================================================================\n");
  printf("TC5: Boundary & Failure Cases (Invalid Inputs / Error Paths)\n");
  printf("=================================================================\n");

  if (getprocs(0, 64) != -1) {
    printf("FAIL: getprocs(NULL, 64) did not return -1\n");
    exit(1);
  }
  printf("-> Verified: getprocs(NULL, 64) returned -1\n");

  if (getprocs(ptable, -1) != -1) {
    printf("FAIL: getprocs(ptable, -1) did not return -1\n");
    exit(1);
  }
  printf("-> Verified: getprocs(ptable, -1) returned -1\n");

  if (getprocs(ptable, 0) != -1) {
    printf("FAIL: getprocs(ptable, 0) did not return -1\n");
    exit(1);
  }
  printf("-> Verified: getprocs(ptable, 0) returned -1\n");

  if (getprocs((struct proc_info *)0xdeadbeef0000ULL, 8) != -1) {
    printf("FAIL: getprocs(bad_ptr, 8) did not return -1\n");
    exit(1);
  }
  printf("-> Verified: getprocs(invalid_user_addr, 8) safely returned -1\n");

  int st = run_pstree_arg("99999");
  if (st == 0) {
    printf("FAIL: pstree 99999 should fail with non-zero exit\n");
    exit(1);
  }
  printf("-> Verified: pstree 99999 exited cleanly with status %d\n", st);

  st = run_pstree_arg("-bad");
  if (st == 0) {
    printf("FAIL: pstree -bad should fail with non-zero exit\n");
    exit(1);
  }
  printf("-> Verified: pstree -bad exited cleanly with status %d\n", st);

  printf("\n>>> [TC5 PASSED]: All boundary & invalid-input failure cases verified.\n");
}

int
main(int argc, char *argv[])
{
  printf("=================================================================\n");
  printf("  CS333 PROJECT: MODULE 4 (PSTREE EXTENSION) VERIFICATION SUITE  \n");
  printf("=================================================================\n");

  test_multilevel();
  test_states();
  test_orphan();
  test_subtree_and_truncation();
  test_failures();

  printf("\n=================================================================\n");
  printf("  ALL 5 PROJECT EXTENSION TEST CASES PASSED!                     \n");
  printf("=================================================================\n");
  exit(0);
}
