// sysfile.c —— 文件描述符与目录系统调用脚手架（lab6 阶段四）
//
// 本文件已预置 fd 分配与基础包装（argfd/fdalloc/sys_dup/sys_read/sys_write/sys_close/
// sys_fstat/isdirempty/create/sys_mkdir/sys_mknod/sys_chdir）。
// 本实验实现的三个修改目录或 inode 的系统调用：
//   1. sys_open()   ：事务边界控制、O_CREATE 分支与普通打开分支、分配 struct file 与 fd、处理 O_TRUNC；
//   2. sys_link()   ：在单笔事务内递增目标 inode 的 nlink 并在新父目录写入目录项（失败时回滚 nlink）；
//   3. sys_unlink() ：禁止删除 "." 与 ".." 及非空目录，清空父目录项并递减目标 nlink。
#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fcntl.h"

static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd = argint(n);
  struct file *f;

  if (fd < 0 || fd >= NOFILE || (f = myproc()->ofile[fd]) == 0)
    return -1;
  if (pfd)
    *pfd = fd;
  if (pf)
    *pf = f;
  return 0;
}

static int
fdalloc(struct file *f)
{
  struct proc *p = myproc();

  for (int fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd] == 0) {
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if (argfd(0, 0, &f) < 0)
    return -1;
  if ((fd = fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

uint64
sys_read(void)
{
  struct file *f;
  int n = argint(2);
  uint64 p = argaddr(1);

  if (n < 0 || argfd(0, 0, &f) < 0)
    return -1;
  if (!uvm_check_range(myproc()->pagetable, p, (uint64)n, PTE_W))
    return -1;
  return fileread(f, p, n);
}

uint64
sys_write(void)
{
  struct file *f;
  int n = argint(2);
  uint64 p = argaddr(1);

  if (n < 0 || argfd(0, 0, &f) < 0)
    return -1;
  if (!uvm_check_range(myproc()->pagetable, p, (uint64)n, PTE_R))
    return -1;
  return filewrite(f, p, n);
}

uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if (argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st = argaddr(1);

  if (argfd(0, 0, &f) < 0)
    return -1;
  return filestat(f, st);
}

static int
isdirempty(struct inode *dp)
{
  struct dirent de;

  for (uint off = 2 * sizeof(de); off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("isdirempty: readi");
    if (de.inum != 0)
      return 0;
  }
  return 1;
}

/* 在事务内创建 inode 和父目录项，返回时持有新 inode 的睡眠锁。 */
static struct inode *
create(char *path, short type, short major, short minor)
{
  struct inode *ip, *dp;
  char name[DIRSIZ];

  if ((dp = nameiparent(path, name)) == 0)
    return 0;

  ilock(dp);
  if (!dp->nlink) {                    /* 已删除但仍打开的目录不能再创建子项。 */
    iunlockput(dp);
    return 0;
  }
  if ((ip = dirlookup(dp, name, 0)) != 0) {
    iunlockput(dp);
    ilock(ip);
    if (type == T_FILE && (ip->type == T_FILE || ip->type == T_DEVICE))
      return ip;
    iunlockput(ip);
    return 0;
  }

  if ((ip = ialloc(dp->dev, type)) == 0) {
    iunlockput(dp);
    return 0;
  }

  ilock(ip);
  ip->major = major;
  ip->minor = minor;
  ip->nlink = 1;
  iupdate(ip);

  if (type == T_DIR) {
    if (dirlink(ip, ".", ip->inum) < 0 || dirlink(ip, "..", dp->inum) < 0)
      goto fail;
  }

  if (dirlink(dp, name, ip->inum) < 0)
    goto fail;
  if (type == T_DIR) {
    dp->nlink++;                        /* 目录项写入成功后才计入 ".."。 */
    iupdate(dp);
  }
  iunlockput(dp);
  return ip;

fail:
  ip->nlink = 0;
  iupdate(ip);
  iunlockput(ip);
  iunlockput(dp);
  return 0;
}

/* 为已有非目录 inode 追加一个目录项。 */
uint64
sys_link(void)
{
  char old[MAXPATH], newpath[MAXPATH], name[DIRSIZ];
  if (argstr(0, old, sizeof(old)) < 0 || argstr(1, newpath, sizeof(newpath)) < 0)
    return -1;
  begin_op();
  struct inode *ip = namei(old);
  if (!ip) {
    end_op();
    return -1;
  }
  ilock(ip);
  if (ip->type == T_DIR || ip->nlink >= 32767) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  ip->nlink++;
  iupdate(ip);
  iunlock(ip);                          /* 找目标目录前释放源 inode 锁。 */
  struct inode *dp = nameiparent(newpath, name);
  if (dp) {
    ilock(dp);
    int linked = dp->dev == ip->dev && dp->nlink && dirlink(dp, name, ip->inum) == 0;
    iunlockput(dp);
    if (linked) {
      iput(ip);
      end_op();
      return 0;
    }
  }
  ilock(ip);
  ip->nlink--;                          /* 目录项建立失败，回滚链接计数。 */
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return -1;
}

/* 移除目录项。目标 inode 若仍打开，等待最后一个引用消失。 */
uint64
sys_unlink(void)
{
  char path[MAXPATH], name[DIRSIZ];
  struct dirent de;
  uint off;
  if (argstr(0, path, sizeof(path)) < 0)
    return -1;
  begin_op();
  struct inode *dp = nameiparent(path, name);
  if (!dp) {
    end_op();
    return -1;
  }
  ilock(dp);
  if (namecmp(name, ".") == 0 || namecmp(name, "..") == 0)
    goto bad;
  struct inode *ip = dirlookup(dp, name, &off);
  if (!ip)
    goto bad;
  ilock(ip);                            /* 固定父目录到子 inode 的加锁顺序。 */
  if (ip->nlink < 1)
    panic("unlink: nlink");
  if (ip->type == T_DIR && !isdirempty(ip)) {
    iunlockput(ip);
    goto bad;
  }
  memset(&de, 0, sizeof(de));           /* 全零目录项可被后续创建复用。 */
  if (writei(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
    panic("unlink: short dirent write");
  if (ip->type == T_DIR) {
    dp->nlink--;
    iupdate(dp);
  }
  iunlockput(dp);
  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);                       /* 打开的文件由最后一次关闭截断。 */
  end_op();
  return 0;
bad:
  iunlockput(dp);
  end_op();
  return -1;
}

/* 建立描述符与设备或磁盘 inode 的联系，按标志执行创建或截断。 */
uint64
sys_open(void)
{
  char path[MAXPATH];
  int mode = argint(1);
  int access = mode & 3;
  if (argstr(0, path, sizeof(path)) < 0 || access == 3 ||
      (mode & ~(3 | O_CREATE | O_TRUNC)) || ((mode & O_TRUNC) && access == O_RDONLY))
    return -1;
  begin_op();
  struct file *f = filealloc();         /* 先留文件表槽位和描述符，再修改目录。 */
  if (!f) {
    end_op();
    return -1;
  }
  int fd = fdalloc(f);
  if (fd < 0)
    goto fail_file;
  struct inode *ip = (mode & O_CREATE) ? create(path, T_FILE, 0, 0) : namei(path);
  if (!ip)
    goto fail_fd;
  if (!(mode & O_CREATE))
    ilock(ip);
  if ((ip->type == T_DIR && mode != O_RDONLY) ||
      (ip->type == T_DEVICE && (ip->major < 0 || ip->major >= NDEV))) {
    iunlockput(ip);
    goto fail_fd;
  }
  f->type = ip->type == T_DEVICE ? FD_DEVICE : FD_INODE;
  f->major = ip->major;
  f->ip = ip;                           /* inode 引用转交给文件表项。 */
  f->off = 0;
  f->readable = access != O_WRONLY;
  f->writable = access != O_RDONLY;
  if ((mode & O_TRUNC) && ip->type == T_FILE)
    itrunc(ip);
  iunlock(ip);
  end_op();
  return fd;
fail_fd:
  myproc()->ofile[fd] = 0;
fail_file:
  fileclose(f);                         /* FD_NONE 未持有 inode，无嵌套事务。 */
  end_op();
  return -1;
}

uint64
sys_mkdir(void)
{
  char path[MAXPATH];
  struct inode *ip;

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = create(path, T_DIR, 0, 0)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_mknod(void)
{
  struct inode *ip;
  char path[MAXPATH];
  int major = argint(1);
  int minor = argint(2);

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 ||
      (ip = create(path, T_DEVICE, major, minor)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_chdir(void)
{
  char path[MAXPATH];
  struct inode *ip;
  struct proc *p = myproc();

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);
  if (ip->type != T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlock(ip);
  if (p->cwd)
    iput(p->cwd);
  end_op();
  p->cwd = ip;
  return 0;
}
