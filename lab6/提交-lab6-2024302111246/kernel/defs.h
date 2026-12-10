#ifndef LAB4_DEFS_H /* 若本头文件尚未包含，则进入声明区域。 */
#define LAB4_DEFS_H /* 定义包含保护宏，防止函数声明被重复处理。 */

#include "types.h" /* 引入各函数原型使用的 uint64 等类型。 */
#include "riscv.h" /* 引入 pagetable_t 与 pte_t 页表接口类型。 */

struct context;                               /* swtch 只需要上下文指针声明。 */
struct spinlock;                              /* 锁函数原型使用不完整结构类型。 */

/* console.c */
void consoleinit(void);                         /* 初始化 16550 UART 和控制台输入状态。 */
void console_set_banner_mode(int enabled);      /* 打开或关闭 Lab1 个性化字符协议。 */
void console_putc(char c);                      /* 向 UART 输出一个逻辑字符。 */
int console_read(char *dst, int n);             /* 从输入环形缓冲区读取至多 n 字节。 */
int console_write(const char *src, int n);      /* 连续输出 src 中的 n 个字节。 */
void uartintr(void);                            /* 处理 UART 接收中断并生产输入字符。 */

/* printf.c */
void printf(const char *format, ...);           /* 按最小格式集合输出内核日志。 */
void panic(const char *message) __attribute__((noreturn)); /* 打印不可恢复错误后永久停机。 */

/* plic.c */
void plicinit(void);                            /* 设置 PLIC 中 UART 的全局优先级。 */
void plicinithart(void);                        /* 配置 hart 0 的 S 态中断使能与阈值。 */
int plic_claim(void);                           /* 从 PLIC 认领一个待处理外部中断。 */
void plic_complete(int irq);                    /* 通知 PLIC 指定 IRQ 已处理完成。 */

/* kalloc.c */
void kinit(void);                               /* 初始化按个人顺序分配的物理页位图。 */
void *kalloc(void);                             /* 分配并清零一个 4KB 物理页。 */
void kfree(void *page);                         /* 填充垃圾值并回收一个物理页。 */
uint64 kfree_count(void);                       /* 返回当前可分配物理页数。 */
void kref_inc(uint64 address);                  /* 为 COW 新映射增加物理页引用。 */
uint64 kref_get(uint64 address);                /* 读取指定物理页的引用数。 */
uint64 kshared_count(void);                     /* 统计引用数大于 1 的物理页。 */
void kcow_record_copy(void);                    /* 记录一次真正 COW 整页拷贝。 */
uint64 kcow_copy_count(void);                   /* 返回全局 COW 拷贝累计值。 */
void kref_selftest(void);                       /* 启动时验证引用计数生命周期。 */

/* vm.c */
void kvminit(void);                             /* 创建内核恒等映射页表。 */
void kvminithart(void);                         /* 在当前 hart 启用内核 SV39 页表。 */
uint64 kernel_satp(void);                       /* 返回内核页表的 satp 编码。 */
uint64 user_satp(pagetable_t pagetable);        /* 返回指定用户页表的 satp 编码。 */
pte_t *walk(pagetable_t pagetable, uint64 va, int alloc); /* 定位叶级 PTE。 */
int mappages(pagetable_t pagetable, uint64 va, uint64 size, uint64 pa, int perm); /* 建立区间映射。 */
void uvmunmap(pagetable_t pagetable, uint64 va, uint64 pages, int free_pages); /* 拆除映射。 */
pagetable_t uvmcreate(void);                    /* 创建含 trampoline 的用户根页表。 */
void uvmfree(pagetable_t pagetable, uint64 trapframe_pa); /* 释放完整用户地址空间。 */
int uvmalloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz, int perm); /* 分配用户区间。 */
uint64 uvmdealloc(pagetable_t pagetable, uint64 oldsz, uint64 newsz); /* 收缩用户区间。 */
int uvmcopy(pagetable_t old, pagetable_t newpt, uint64 sz); /* 以 COW 共享父子用户叶页。 */
int cow_alloc(pagetable_t pagetable, uint64 va); /* 处理一个用户 COW 写故障。 */
int uvmwrite(pagetable_t pagetable, uint64 dst, const void *src, uint64 len); /* 装载器写用户页。 */
int copyin(pagetable_t pagetable, void *dst, uint64 src, uint64 len); /* 安全读取用户缓冲区。 */
int copyout(pagetable_t pagetable, uint64 dst, const void *src, uint64 len); /* 安全写用户缓冲区。 */
int copyinstr(pagetable_t pagetable, char *dst, uint64 src, uint64 max); /* 安全复制用户字符串。 */
void dump_pagetable(pagetable_t pagetable);    /* 按课程 ABI 输出三级页表。 */

/* trap.c */
void trapinit(void);                            /* 初始化 trap 入口和 tick 计数。 */
uint64 usertrap(void);                          /* 分发来自 U 态的异常和中断。 */
void usertrapret(void) __attribute__((noreturn)); /* 首次构造现场并进入用户态。 */
void kerneltrap(void);                          /* 分发内核处于 S 态时发生的中断。 */
uint64 ticks_read(void);                        /* 原子读取系统累计时钟 tick。 */
int ticks_pause(int count);                      /* 使用 sleep/wakeup 等待指定 tick。 */

/* syscall.c */
void syscall(void);                             /* 根据 a7 调用号分发系统调用。 */

/* spinlock.c */
void initlock(struct spinlock *lk, const char *name); /* 初始化自旋锁。 */
void acquire(struct spinlock *lk);              /* 关中断并原子取得锁。 */
void release(struct spinlock *lk);              /* 释放锁并恢复中断嵌套。 */
int holding(struct spinlock *lk);               /* 判断当前 CPU 是否持锁。 */
void push_off(void);                             /* 嵌套关闭中断。 */
void pop_off(void);                              /* 退出一层嵌套关中断。 */

/* swtch.S */
void swtch(struct context *old, struct context *new); /* 保存旧内核现场并恢复新现场。 */

/* string.c */
void *memset(void *dst, int value, uint64 count);                 /* 按字节填充内存区域。 */
void *memmove(void *dst, const void *src, uint64 count);          /* 安全复制可能重叠的内存区域。 */
int strcmp(const char *left, const char *right);                  /* 比较两个 NUL 结尾字符串。 */
uint64 strlen(const char *text);                                 /* 计算字符串字节长度。 */
char *strncpy(char *dst, const char *src, int count);             /* 有上限地复制并补零字符串。 */

/* Lab6 块设备、缓存与事务接口。 */
struct buf;
struct sleeplock;
struct superblock;
struct inode;
struct file;
struct stat;
void sleep(void *, struct spinlock *);   /* 释放条件锁并等待通道。 */
void wakeup(void *);                     /* 唤醒等待指定通道的进程。 */
void virtio_disk_init(void);
void virtio_disk_rw(struct buf *, int);
void virtio_disk_intr(void);
void initsleeplock(struct sleeplock *, char *);
void acquiresleep(struct sleeplock *);
void releasesleep(struct sleeplock *);
int holdingsleep(struct sleeplock *);
void binit(void);
struct buf *bread(uint, uint);
void bwrite(struct buf *);
void brelse(struct buf *);
void bpin(struct buf *);
void bunpin(struct buf *);
void bio_selftest(void);
void initlog(int, struct superblock *);
void begin_op(void);
void end_op(void);
void log_write(struct buf *);
void log_selftest(void);
int crash_should_fire(int);
void crash_at(int) __attribute__((noreturn));

/* Lab6 inode 与文件表接口。磁盘修改由调用者包在事务内。 */
void fsinit(int);
void iinit(void);
void iupdate(struct inode *);
struct inode *ialloc(uint, short);
struct inode *idup(struct inode *);
void ilock(struct inode *);
void iunlock(struct inode *);
void iunlockput(struct inode *);
void iput(struct inode *);
void itrunc(struct inode *);
void stati(struct inode *, struct stat *);
int readi(struct inode *, int, uint64, uint, uint);
int writei(struct inode *, int, uint64, uint, uint);
int namecmp(const char *, const char *);
struct inode *dirlookup(struct inode *, char *, uint *);
int dirlink(struct inode *, char *, uint);
struct inode *namei(char *);
struct inode *nameiparent(char *, char *);
void fileinit(void);
struct file *filealloc(void);
struct file *filedup(struct file *);
void fileclose(struct file *);
int filestat(struct file *, uint64);
int fileread(struct file *, uint64, int);
int filewrite(struct file *, uint64, int);

/* 文件系统调用的参数提取、用户区间检查及分发入口。 */
int argint(int);
uint64 argaddr(int);
int argstr(int, char *, int);
int uvm_check_range(pagetable_t, uint64, uint64, int);
uint64 sys_read(void);
uint64 sys_write(void);
uint64 sys_open(void);
uint64 sys_close(void);
uint64 sys_fstat(void);
uint64 sys_dup(void);
uint64 sys_link(void);
uint64 sys_unlink(void);
uint64 sys_mkdir(void);
uint64 sys_chdir(void);
uint64 sys_mknod(void);
uint64 sys_crash_at(void);

#endif /* 结束 LAB4_DEFS_H 包含保护范围。 */
