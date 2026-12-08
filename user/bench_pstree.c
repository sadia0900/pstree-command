#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"
#include "kernel/param.h"
#include "kernel/procinfo.h"

static struct proc_info buf[NPROC];
static int vis[NPROC];

static void
sort_by_pid(int n)
{
  for (int i = 1; i < n; i++) {
    struct proc_info key = buf[i];
    int j = i - 1;
    while (j >= 0 && buf[j].pid > key.pid) {
      buf[j + 1] = buf[j];
      j--;
    }
    buf[j + 1] = key;
  }
}

static int
count_tree_dfs(int idx, int n)
{
  vis[idx] = 1;
  int total = 1;
  for (int i = 0; i < n; i++) {
    if (buf[i].ppid == buf[idx].pid && !vis[i]) {
      total += count_tree_dfs(i, n);
    }
  }
  return total;
}

// Measure both kernel getprocs() only and full (getprocs + sort + tree DFS)
static void
run_scaling_point(int extra, int iters)
{
  int pfd[2];
  if (extra > 0 && pipe(pfd) < 0) {
    printf("BENCH_ERR pipe\n");
    exit(1);
  }

  for (int i = 0; i < extra; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("BENCH_ERR fork at %d\n", i);
      exit(1);
    }
    if (pid == 0) {
      close(pfd[1]);
      char c;
      read(pfd[0], &c, 1);
      close(pfd[0]);
      exit(0);
    }
  }

  if (extra > 0)
    pause(2);

  int actual_n = getprocs(buf, NPROC);
  int sleep_cnt = 0, run_cnt = 0, runble_cnt = 0, zomb_cnt = 0;
  for (int i = 0; i < actual_n; i++) {
    if (buf[i].state == PROC_SLEEPING) sleep_cnt++;
    else if (buf[i].state == PROC_RUNNING) run_cnt++;
    else if (buf[i].state == PROC_RUNNABLE) runble_cnt++;
    else if (buf[i].state == PROC_ZOMBIE) zomb_cnt++;
  }

  // Phase 1: Kernel getprocs() only
  int t0 = uptime();
  int total_copied = 0;
  for (int k = 0; k < iters; k++) {
    int n = getprocs(buf, NPROC);
    if (n > 0)
      total_copied += n;
  }
  int t1 = uptime();
  int ticks_snap = t1 - t0;

  // Phase 2: Full pipeline (getprocs + PID sort + DFS tree reconstruction)
  int t2 = uptime();
  int total_nodes = 0;
  for (int k = 0; k < iters; k++) {
    int n = getprocs(buf, NPROC);
    if (n > 0) {
      sort_by_pid(n);
      for (int i = 0; i < n; i++)
        vis[i] = 0;
      for (int i = 0; i < n; i++) {
        if ((buf[i].pid == 1 || buf[i].ppid == 0) && !vis[i])
          total_nodes += count_tree_dfs(i, n);
      }
    }
  }
  int t3 = uptime();
  int ticks_full = t3 - t2;

  printf("SCALE_DATA,extra=%d,active=%d,iters=%d,ticks_snap=%d,ticks_full=%d,total_copied=%d,total_nodes=%d,sleep=%d,run=%d,runble=%d,zomb=%d\n",
         extra, actual_n, iters, ticks_snap, ticks_full, total_copied, total_nodes,
         sleep_cnt, run_cnt, runble_cnt, zomb_cnt);

  if (extra > 0) {
    for (int i = 0; i < extra; i++)
      write(pfd[1], "x", 1);
    close(pfd[0]);
    close(pfd[1]);
    for (int i = 0; i < extra; i++)
      wait(0);
  }
}

// Measure tree depth and state classification on controlled topologies
static void
run_topology_check(const char *label, int n_children, int chain_depth)
{
  int pfd[2];
  if (pipe(pfd) < 0)
    exit(1);

  int forked = 0;
  if (chain_depth > 1) {
    int pid = fork();
    if (pid == 0) {
      int cur_d = 1;
      while (cur_d < chain_depth) {
        int c = fork();
        if (c == 0) {
          cur_d++;
          continue;
        }
        char ch;
        read(pfd[0], &ch, 1);
        wait(0);
        exit(0);
      }
      char ch;
      read(pfd[0], &ch, 1);
      exit(0);
    }
    forked = 1;
  }

  for (int i = 0; i < n_children; i++) {
    int pid = fork();
    if (pid == 0) {
      char ch;
      read(pfd[0], &ch, 1);
      exit(0);
    }
    forked++;
  }

  pause(2);

  int t0 = uptime();
  int active = 0;
  for (int rep = 0; rep < 5000; rep++) {
    active = getprocs(buf, NPROC);
    sort_by_pid(active);
    for (int i = 0; i < active; i++)
      vis[i] = 0;
    for (int i = 0; i < active; i++) {
      if ((buf[i].pid == 1 || buf[i].ppid == 0) && !vis[i])
        count_tree_dfs(i, active);
    }
  }
  int t1 = uptime();

  int sleep_cnt = 0, run_cnt = 0;
  for (int i = 0; i < active; i++) {
    if (buf[i].state == PROC_SLEEPING) sleep_cnt++;
    else if (buf[i].state == PROC_RUNNING) run_cnt++;
  }

  int obs_max_depth = 0;
  for (int i = 0; i < active; i++) {
    int d = 0;
    int cur = buf[i].ppid;
    int steps = 0;
    while (cur > 0 && steps < NPROC) {
      d++;
      int next = 0;
      for (int j = 0; j < active; j++) {
        if (buf[j].pid == cur) {
          next = buf[j].ppid;
          break;
        }
      }
      cur = next;
      steps++;
    }
    if (d > obs_max_depth)
      obs_max_depth = d;
  }

  printf("TOPO_DATA,name=%s,active=%d,max_depth=%d,sleep=%d,run=%d,ticks_5k=%d\n",
         label, active, obs_max_depth, sleep_cnt, run_cnt, t1 - t0);

  int total_wait = forked;
  int release_count = n_children + (chain_depth > 1 ? chain_depth : 0);
  for (int i = 0; i < release_count; i++)
    write(pfd[1], "x", 1);
  close(pfd[0]);
  close(pfd[1]);
  for (int i = 0; i < total_wait; i++)
    wait(0);
}

int
main(int argc, char *argv[])
{
  int iters = 30000;
  if (argc >= 2)
    iters = atoi(argv[1]);
  if (iters <= 0)
    iters = 30000;

  printf("BENCH_START iters=%d\n", iters);

  int extras[] = { 0, 8, 16, 32, 48 };
  for (int i = 0; i < 5; i++) {
    run_scaling_point(extras[i], iters);
  }

  run_topology_check("Baseline", 0, 0);
  run_topology_check("DeepChain_6", 0, 5);
  run_topology_check("WideFan_24", 24, 0);
  run_topology_check("Mixed_32", 28, 4);

  printf("BENCH_DONE\n");
  exit(0);
}
