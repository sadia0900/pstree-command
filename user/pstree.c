#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

// State names matching procstate enum in proc.h:
// UNUSED(0), USED(1), SLEEPING(2), RUNNABLE(3), RUNNING(4), ZOMBIE(5)
static const char *statenames[] = {
  [0] = "UNUSED",
  [1] = "USED",
  [2] = "SLEEPING",
  [3] = "RUNNABLE",
  [4] = "RUNNING",
  [5] = "ZOMBIE"
};

static const char *
get_statename(int state)
{
  if (state >= 0 && state <= 5 && statenames[state])
    return statenames[state];
  return "UNKNOWN";
}

// Global buffer for processes
static struct proc_info ptable[NPROC];
static int nprocs;
static int visited[NPROC];

// Recursive print function:
// Prints node 'idx', then recursively finds and prints all its children.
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

  // Display Process Name, PID, and State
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

int
main(int argc, char *argv[])
{
  nprocs = getprocs(ptable, NPROC);
  if (nprocs < 0) {
    fprintf(2, "pstree: failed to retrieve process table\n");
    exit(1);
  }

  for (int i = 0; i < NPROC; i++)
    visited[i] = 0;

  printf("=== xv6 Process Tree ===\n");

  // Step 1: Find root processes.
  // In xv6, 'init' (PID 1) is the root user process (ppid == 0 or ppid == 1 with pid == 1).
  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].pid == 1 || ptable[i].ppid == 0) {
      print_subtree(i, 0);
    }
  }

  // Step 2: Handle any orphaned / missing-parent processes.
  // If a process was not reached from the main tree rooted at init/0,
  // its parent either exited without reparenting or has an untracked parent.
  int orphan_count = 0;
  for (int i = 0; i < nprocs; i++) {
    if (!visited[i]) {
      if (orphan_count == 0) {
        printf("\n[Orphaned / Missing-Parent Processes]\n");
      }
      orphan_count++;
      // Check if its parent exists in the active table
      int parent_exists = 0;
      for (int j = 0; j < nprocs; j++) {
        if (ptable[j].pid == ptable[i].ppid) {
          parent_exists = 1;
          break;
        }
      }
      if (!parent_exists) {
        printf("+-- %s (PID: %d, State: %s) [Missing Parent PID: %d]\n",
               ptable[i].name, ptable[i].pid,
               get_statename(ptable[i].state), ptable[i].ppid);
        visited[i] = 1;
      } else {
        // Parent exists but is disconnected from root
        print_subtree(i, 1);
      }
    }
  }

  exit(0);
}
