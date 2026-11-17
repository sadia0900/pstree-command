#ifndef PROCINFO_H
#define PROCINFO_H

struct proc_info {
  int pid;
  int ppid;
  int state;
  char name[16];
};

#endif
