#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

static struct proc_info ptable[NPROC];

// Helper to look up a PID's index in the returned process table
static int
find_proc_by_pid(int n, int target_pid)
{
  for (int i = 0; i < n; i++) {
    if (ptable[i].pid == target_pid)
      return i;
  }
  return -1;
}

// Helper to run pstree utility and display the current live tree
static void
display_pstree(void)
{
  int pid = fork();
  if (pid < 0) {
    printf("fork pstree failed\n");
    return;
  }
  if (pid == 0) {
    char *argv[] = { "pstree", 0 };
    exec("pstree", argv);
    exit(1);
  }
  wait(0);
}

// Test 1: Parent with multiple children and at least one grandchild
void
test_multilevel(void)
{
  printf("\n=================================================================\n");
  printf("Test 1: Multi-level Hierarchy (Parent -> 2 Children -> 1 Grandchild)\n");
  printf("=================================================================\n");

  int p2c[2]; // Pipe from parent to children to keep them alive
  if (pipe(p2c) < 0) {
    printf("Pipe creation failed\n");
    exit(1);
  }

  int parent_pid = getpid();
  int child1_pid = fork();

  if (child1_pid < 0) {
    printf("fork child1 failed\n");
    exit(1);
  }

  if (child1_pid == 0) {
    // Inside Child 1: fork grandchild
    int gc_pid = fork();
    if (gc_pid < 0) {
      printf("fork grandchild failed\n");
      exit(1);
    }
    if (gc_pid == 0) {
      // Grandchild: wait until signaled by parent
      char buf[1];
      read(p2c[0], buf, 1);
      exit(0);
    }
    // Child 1: wait until signaled by parent
    char buf[1];
    read(p2c[0], buf, 1);
    wait(0); // reap grandchild
    exit(0);
  }

  // Inside Parent: fork Child 2
  int child2_pid = fork();
  if (child2_pid < 0) {
    printf("fork child2 failed\n");
    exit(1);
  }
  if (child2_pid == 0) {
    // Child 2: wait until signaled by parent
    char buf[1];
    read(p2c[0], buf, 1);
    exit(0);
  }

  // Allow children and grandchild to settle into sleep
  pause(2);

  // Inspect the process table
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

  // Verify Child 1 and Child 2 have parent_pid
  if (ptable[idx_c1].ppid != parent_pid || ptable[idx_c2].ppid != parent_pid) {
    printf("FAIL: Child parent pointers do not match (c1 ppid: %d, c2 ppid: %d, expected: %d)\n",
           ptable[idx_c1].ppid, ptable[idx_c2].ppid, parent_pid);
    exit(1);
  }

  // Find grandchild (child of child1_pid)
  int gc_found = 0;
  for (int i = 0; i < n; i++) {
    if (ptable[i].ppid == child1_pid) {
      gc_found = 1;
      printf("-> Verified: Grandchild (PID %d) has Parent PID %d\n", ptable[i].pid, child1_pid);
      break;
    }
  }

  if (!gc_found) {
    printf("FAIL: Grandchild not found with PPID %d\n", child1_pid);
    exit(1);
  }

  printf("-> Verified: Parent (PID %d) has Children (PID %d and PID %d)\n",
         parent_pid, child1_pid, child2_pid);

  printf("\n[Live pstree output during multi-level hierarchy test]:\n");
  display_pstree();

  // Release all children and grandchild
  write(p2c[1], "xxx", 3);
  close(p2c[0]);
  close(p2c[1]);

  wait(0);
  wait(0);

  printf("\n>>> [TEST 1 PASSED]: Multi-level hierarchy verified successfully.\n");
}

// Test 2: Orphan handling when parent exits before child
void
test_orphan(void)
{
  printf("\n=================================================================\n");
  printf("Test 2: Orphan Process Handling (Parent Exits Before Child)\n");
  printf("=================================================================\n");

  int sync_pipe[2];
  if (pipe(sync_pipe) < 0) {
    printf("Pipe creation failed\n");
    exit(1);
  }

  int intermediate_pid = fork();
  if (intermediate_pid < 0) {
    printf("fork intermediate failed\n");
    exit(1);
  }

  if (intermediate_pid == 0) {
    // Intermediate parent creates orphan child
    int orphan_pid = fork();
    if (orphan_pid < 0) {
      exit(1);
    }
    if (orphan_pid == 0) {
      // Orphan child: block on pipe until main test signals
      char buf[1];
      read(sync_pipe[0], buf, 1);
      exit(0);
    }
    // Intermediate parent exits immediately so orphan_pid loses its parent
    exit(0);
  }

  // Main test process: reap intermediate parent
  wait(0);

  // Give kernel scheduler a moment to reparent the orphan to initproc (PID 1)
  pause(2);

  int n = getprocs(ptable, NPROC);
  if (n < 0) {
    printf("FAIL: getprocs failed\n");
    exit(1);
  }

  // Look for any active process whose original parent was intermediate_pid
  // In xv6, reparent(p) must have reparented it to init (PID 1).
  int orphan_found = 0;
  for (int i = 0; i < n; i++) {
    // If it was reparented to 1 and is named after the test executable
    if (ptable[i].ppid == 1 && strcmp(ptable[i].name, "test_pstree") == 0 && ptable[i].pid != getpid()) {
      printf("-> Verified: Orphan process (PID %d) reparented to init (PPID %d)\n",
             ptable[i].pid, ptable[i].ppid);
      orphan_found = 1;
      break;
    }
  }

  printf("\n[Live pstree output during orphan test]:\n");
  display_pstree();

  // Release the orphan process
  write(sync_pipe[1], "k", 1);
  close(sync_pipe[0]);
  close(sync_pipe[1]);

  if (!orphan_found) {
    printf("FAIL: Orphan process was not found or not reparented to init (PID 1)\n");
    exit(1);
  }

  printf("\n>>> [TEST 2 PASSED]: Orphan reparenting to init (PID 1) verified.\n");
}

// Test 3: Boundary and failure cases for getprocs system call
void
test_boundary(void)
{
  printf("\n=================================================================\n");
  printf("Test 3: System Call Boundary & Failure Cases (Invalid Inputs)\n");
  printf("=================================================================\n");

  // Invalid buffer pointer (NULL)
  int r = getprocs(0, 64);
  if (r != -1) {
    printf("FAIL: getprocs(0, 64) should return -1, got %d\n", r);
    exit(1);
  }
  printf("-> Verified: getprocs(NULL, 64) gracefully returned -1.\n");

  // Invalid max count (-1)
  r = getprocs(ptable, -1);
  if (r != -1) {
    printf("FAIL: getprocs(ptable, -1) should return -1, got %d\n", r);
    exit(1);
  }
  printf("-> Verified: getprocs(ptable, -1) gracefully returned -1.\n");

  // Zero max count (0)
  r = getprocs(ptable, 0);
  if (r != -1) {
    printf("FAIL: getprocs(ptable, 0) should return -1, got %d\n", r);
    exit(1);
  }
  printf("-> Verified: getprocs(ptable, 0) gracefully returned -1.\n");

  printf("\n>>> [TEST 3 PASSED]: System call boundary and error handling verified.\n");
}

int
main(int argc, char *argv[])
{
  printf("=================================================================\n");
  printf("      CS333 OS PROJECT - MODULE 4 (PSTREE) AUTOMATED TESTS       \n");
  printf("=================================================================\n");

  test_multilevel();
  test_orphan();
  test_boundary();

  printf("\n=================================================================\n");
  printf("      ALL MODULE 4 (PSTREE) TEST CASES COMPLETED & PASSED!       \n");
  printf("=================================================================\n");
  exit(0);
}
