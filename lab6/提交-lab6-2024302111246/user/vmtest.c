#include "kernel/types.h"
#include "user/user.h"

/* 补充前序 VM 回归入口：跨页堆增长、fork 隔离和收缩边界。 */
int
main(void)
{
  char *base = sbrk(8192);
  int status = -1;
  if (base == (char *)-1)
    goto fail;
  base[0] = 'A';
  base[4096] = 'B';
  int pid = fork();
  if (pid == 0) {
    base[0] = 'C';
    exit(base[4096] == 'B' ? 0 : 1);
  }
  if (pid < 0 || wait(&status) != pid || status != 0 ||
      base[0] != 'A' || base[4096] != 'B' ||
      sbrk(-8192) == (char *)-1 || sbrk(-1) != (char *)-1)
    goto fail;
  printf("VMTEST PASS: two-page heap, fork isolation, heap lower bound\n");
  exit(0);
fail:
  printf("VMTEST FAIL\n");
  exit(1);
}
