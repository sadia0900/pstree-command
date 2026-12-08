#ifndef PROCINFO_H
#define PROCINFO_H

// Process states matching enum procstate in kernel/proc.h
#define PROC_UNUSED   0
#define PROC_USED     1
#define PROC_SLEEPING 2
#define PROC_RUNNABLE 3
#define PROC_RUNNING  4
#define PROC_ZOMBIE   5

struct proc_info {
  int pid;
  int ppid;
  int state;
  char name[16];
};

#endif
