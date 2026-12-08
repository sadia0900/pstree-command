#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

static struct proc_info ptable[NPROC];
static int nprocs;
static int visited[NPROC];
static int branch_active[NPROC + 1];

// Summary counters populated during tree traversal
static int printed_count;
static int max_depth;
static int state_counts[6];

static const char *
state_name(int state)
{
  switch (state) {
    case PROC_UNUSED:   return "UNUSED";
    case PROC_USED:     return "USED";
    case PROC_SLEEPING: return "SLEEPING";
    case PROC_RUNNABLE: return "RUNNABLE";
    case PROC_RUNNING:  return "RUNNING";
    case PROC_ZOMBIE:   return "ZOMBIE";
    default:            return "UNKNOWN";
  }
}

// Insertion sort by ascending PID for deterministic sibling order
static void
sort_procs_by_pid(void)
{
  for (int i = 1; i < nprocs; i++) {
    struct proc_info key = ptable[i];
    int j = i - 1;
    while (j >= 0 && ptable[j].pid > key.pid) {
      ptable[j + 1] = ptable[j];
      j--;
    }
    ptable[j + 1] = key;
  }
}

// Strict positive integer parser; returns -1 on non-numeric or <= 0
static int
parse_positive_int(const char *s)
{
  if (s == 0 || s[0] == '\0')
    return -1;
  int val = 0;
  for (int i = 0; s[i] != '\0'; i++) {
    if (s[i] < '0' || s[i] > '9')
      return -1;
    val = val * 10 + (s[i] - '0');
  }
  return (val > 0) ? val : -1;
}

static int
has_pid(int pid)
{
  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].pid == pid)
      return 1;
  }
  return 0;
}

// Recursively print indented process subtree with states
static void
print_subtree(int idx, int depth, int is_last)
{
  visited[idx] = 1;
  printed_count++;
  if (depth > max_depth)
    max_depth = depth;
  if (ptable[idx].state >= 0 && ptable[idx].state <= PROC_ZOMBIE)
    state_counts[ptable[idx].state]++;

  if (depth == 0) {
    printf("%s (PID: %d) [%s]\n",
           ptable[idx].name, ptable[idx].pid, state_name(ptable[idx].state));
  } else {
    for (int d = 1; d < depth; d++) {
      if (branch_active[d])
        printf("|   ");
      else
        printf("    ");
    }
    printf("%s%s (PID: %d, PPID: %d) [%s]\n",
           is_last ? "`-- " : "|-- ",
           ptable[idx].name,
           ptable[idx].pid,
           ptable[idx].ppid,
           state_name(ptable[idx].state));
  }

  for (int i = 0; i < nprocs; i++) {
    if (ptable[i].ppid == ptable[idx].pid && !visited[i]) {
      int remaining = 0;
      for (int j = i + 1; j < nprocs; j++) {
        if (ptable[j].ppid == ptable[idx].pid && !visited[j])
          remaining++;
      }
      if (depth + 1 <= NPROC)
        branch_active[depth + 1] = (remaining > 0);
      print_subtree(i, depth + 1, remaining == 0);
    }
  }
}

static void
print_summary(void)
{
  printf("-----------------------------------------------------------------\n");
  printf("Summary: %d active | SLEEPING: %d | RUNNABLE: %d | RUNNING: %d | ZOMBIE: %d | USED: %d | MaxDepth: %d\n",
         printed_count,
         state_counts[PROC_SLEEPING],
         state_counts[PROC_RUNNABLE],
         state_counts[PROC_RUNNING],
         state_counts[PROC_ZOMBIE],
         state_counts[PROC_USED],
         max_depth);
}

int
main(int argc, char *argv[])
{
  int target_pid = -1;

  if (argc > 2) {
    fprintf(2, "Usage: pstree [pid]\n");
    exit(1);
  }
  if (argc == 2) {
    target_pid = parse_positive_int(argv[1]);
    if (target_pid < 0) {
      fprintf(2, "pstree: invalid pid '%s'\n", argv[1]);
      fprintf(2, "Usage: pstree [pid]\n");
      exit(1);
    }
  }

  nprocs = getprocs(ptable, NPROC);
  if (nprocs < 0) {
    fprintf(2, "pstree: failed to retrieve process table\n");
    exit(1);
  }

  sort_procs_by_pid();

  for (int i = 0; i < NPROC; i++) {
    visited[i] = 0;
    branch_active[i] = 0;
  }
  branch_active[NPROC] = 0;
  printed_count = 0;
  max_depth = 0;
  for (int i = 0; i < 6; i++)
    state_counts[i] = 0;

  if (target_pid > 0) {
    int found = -1;
    for (int i = 0; i < nprocs; i++) {
      if (ptable[i].pid == target_pid) {
        found = i;
        break;
      }
    }
    if (found < 0) {
      fprintf(2, "pstree: pid %d not found\n", target_pid);
      exit(1);
    }
    printf("=== xv6 Process Subtree (Root PID: %d) ===\n", target_pid);
    print_subtree(found, 0, 1);
    print_summary();
    exit(0);
  }

  printf("=== xv6 Process Hierarchy (pstree) ===\n");

  // Step 1: Universal Root Policy (init PID 1 or PPID 0).
  // In xv6, kexit() reparents orphans to init (PID 1), so reparented
  // orphans consistently appear directly under init.
  for (int i = 0; i < nprocs; i++) {
    if ((ptable[i].pid == 1 || ptable[i].ppid == 0) && !visited[i]) {
      print_subtree(i, 0, 1);
    }
  }

  // Step 2: Missing-Parent / Disconnected Subtree Fallback Policy.
  // First traverse unvisited nodes whose parent PID is absent from snapshot.
  int missing_header = 0;
  for (int i = 0; i < nprocs; i++) {
    if (!visited[i] && !has_pid(ptable[i].ppid)) {
      if (!missing_header) {
        printf("\n[Missing-Parent / Disconnected Subtrees]\n");
        missing_header = 1;
      }
      print_subtree(i, 0, 1);
    }
  }

  // Break any remaining unreachable cycle deterministically.
  for (int i = 0; i < nprocs; i++) {
    if (!visited[i]) {
      if (!missing_header) {
        printf("\n[Missing-Parent / Disconnected Subtrees]\n");
        missing_header = 1;
      }
      print_subtree(i, 0, 1);
    }
  }

  print_summary();
  exit(0);
}
