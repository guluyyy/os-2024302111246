#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

/* 失败时给出精确检查点，退出码可由父进程回收。 */
static void
check(int ok, const char *step)
{
  if (!ok) {
    printf("FSTEST FAIL: %s\n", step);
    exit(1);
  }
}

/* 验证创建、描述符共享、硬链接与 unlink 后的延迟回收。 */
static void
links(void)
{
  struct stat st;
  char buf[8];
  unlink("fstfile");
  unlink("fstlink");
  int fd = open("fstfile", O_CREATE | O_RDWR);
  check(fd >= 0 && write(fd, "abc", 3) == 3, "create/write");
  check(fstat(fd, &st) == 0 && st.type == T_FILE && st.size == 3 && st.nlink == 1,
        "fstat");
  check(link("fstfile", "fstlink") == 0, "hard link");
  check(link("fstfile", "fstlink") < 0 && fstat(fd, &st) == 0 && st.nlink == 2,
        "link rollback");
  int reader = open("fstlink", O_RDONLY);
  check(reader >= 0 && unlink("fstfile") == 0 && unlink("fstlink") == 0, "unlink");
  check(open("fstlink", O_RDONLY) < 0 && fstat(reader, &st) == 0 && st.nlink == 0,
        "unlinked inode held");
  check(write(fd, "def", 3) == 3, "write after unlink");
  int duplicate = dup(reader);
  check(duplicate >= 0 && read(reader, buf, 3) == 3 &&
        read(duplicate, buf + 3, 3) == 3 && memcmp(buf, "abcdef", 6) == 0,
        "read after unlink and shared offset");
  check(close(fd) == 0 && close(reader) == 0 && close(duplicate) == 0, "final close");
}

/* 使用不同块序号的字节模式，跨 12 KiB 校验顺序和完整性。 */
static void
indirect(void)
{
  static char buf[1024];
  struct stat st;
  unlink("fstbig");
  /* 重复写入和删除以覆盖一级间接映射的分配与回收。 */
  for (int cycle = 0; cycle < 10; cycle++) {
    int fd = open("fstbig", O_CREATE | O_RDWR);
    check(fd >= 0, "large create");
    for (int i = 0; i < 16; i++) {
      memset(buf, i + 1, sizeof(buf));
      check(write(fd, buf, sizeof(buf)) == sizeof(buf), "large write");
    }
    check(fstat(fd, &st) == 0 && st.size == 16 * sizeof(buf), "large size");
    close(fd);
    fd = open("fstbig", O_RDONLY);
    check(fd >= 0, "large reopen");
    for (int i = 0; i < 16; i++) {
      check(read(fd, buf, sizeof(buf)) == sizeof(buf), "large read");
      for (uint j = 0; j < sizeof(buf); j++)
        check(buf[j] == i + 1, "large content");
    }
    check(read(fd, buf, 1) == 0 && close(fd) == 0 && unlink("fstbig") == 0, "large cleanup");
  }
}

/* 覆盖绝对/相对路径和目录删除约束。 */
static void
directories(void)
{
  unlink("/fstroot/sub/note");
  unlink("/fstroot/sub");
  unlink("/fstroot");
  check(mkdir("/fstroot") == 0 && mkdir("/fstroot/sub") == 0, "mkdir");
  check(chdir("/fstroot") == 0 && chdir("sub") == 0, "chdir relative");
  int fd = open("note", O_CREATE | O_WRONLY);
  check(fd >= 0 && write(fd, "x", 1) == 1 && close(fd) == 0, "relative create");
  check(unlink(".") < 0 && unlink("..") < 0 && unlink("/fstroot/sub") < 0,
        "reject dot and non-empty rmdir");
  check(unlink("/fstroot/sub/note") == 0 && chdir("/") == 0 &&
        unlink("fstroot/sub") == 0 && unlink("fstroot") == 0, "directory cleanup");
}

int
main(void)
{
  links();
  indirect();
  directories();
  printf("FSTEST PASS: metadata, links, 16 KiB indirect file, nested paths\n");
  exit(0);
}
