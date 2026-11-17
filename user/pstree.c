#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

// Buffer for active process entries
static struct proc_info ptable[NPROC];
static int nprocs;
static int visited[NPROC];

// Recursive function to display parent-child relationships using PIDs and names
static void
print_process_hierarchy(int idx, int depth)
{
  visited[idx] = 1;

  // Indentation for parent-child relationship levels
  for (int i = 0; i < depth; i++)
    printf("  ");

  if (depth == 0) {
    printf("[Root] %s (PID: %d)\n", ptable[idx].name, ptable[idx].pid);
  } else {
    printf("-> %s (PID: %d, Parent PID: %d)\n",
           ptable[idx].name, ptable[idx].pid, ptable[idx].ppid);
  }

  // Recursively find and display all children of this process
  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].ppid == ptable[idx].pid && !visited[i]) {
      print_process_hierarchy(i, depth + 1);
    }
  }
}

int
main(int argc, char *argv[])
{
  // Retrieve active process table entries via kernel system call
  nprocs = getprocs(ptable, NPROC);
  if (nprocs < 0) {
    fprintf(2, "pstree: failed to retrieve process table\n");
    exit(1);
  }

  for (int i = 0; i < NPROC; i++)
    visited[i] = 0;

  printf("=== xv6 Process Hierarchy (pstree) ===\n");

  // Step 1: Universal Root Policy
  // In xv6, 'init' (PID 1) is the root ancestor of all user processes (PPID 0).
  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].pid == 1 || ptable[i].ppid == 0) {
      print_process_hierarchy(i, 0);
    }
  }

  // Step 2: Missing-Parent Policy
  // Detect any processes whose parent is missing or not reachable from init
  int orphan_header = 0;
  for (int i = 0; i < nprocs; i++) {
    if (!visited[i]) {
      if (!orphan_header) {
        printf("\n[Missing-Parent / Disconnected Processes]\n");
        orphan_header = 1;
      }
      printf("Process: %s (PID: %d) -> Missing Parent PID: %d\n",
             ptable[i].name, ptable[i].pid, ptable[i].ppid);
      visited[i] = 1;
    }
  }

  exit(0);
}
