/*
 * Lab3 的 S 态主函数：保留前序回归输出，启用内核 SV39，建立首个
 * 独立用户地址空间并打印页表，最后通过 sret 进入 Shell。
 */

#include "types.h"       /* 引入 uint 等 Banner 格式参数类型。 */
#include "course_sid.h"  /* 引入学号与 Lab1/Lab2 个性化参数。 */
#include "defs.h"        /* 引入控制台、trap、PLIC、页表等初始化原型。 */
#include "proc.h"        /* 引入进程初始化和内嵌程序装载接口。 */

/* 两级宏展开：先展开 COURSE_SID，再把最终数字转换成字符串常量。 */
#define STRINGIFY_INNER(value) #value           /* 用 # 把已经传入的宏值转成字符串。 */
#define STRINGIFY(value) STRINGIFY_INNER(value) /* 先展开 COURSE_SID，再调用内层字符串化。 */

/*
 * 连续超长字符串跨过多个节流周期，用于确认 printf 不依赖短缓冲区，
 * console.c 的计数和 UART 忙等也能在长输出过程中保持稳定。
 */
static const char long_test_text[] =             /* 定义只读长字符串用于 printf 边界回归。 */
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ"                  /* 放入第一组大写英文字母。 */
  "abcdefghijklmnopqrstuvwxyz"                  /* 紧接第一组小写英文字母。 */
  "0123456789"                                  /* 紧接第一组十进制数字。 */
  "ABCDEFGHIJKLMNOPQRSTUVWXYZ"                  /* 放入第二组大写英文字母。 */
  "abcdefghijklmnopqrstuvwxyz"                  /* 紧接第二组小写英文字母。 */
  "0123456789";                                 /* 以第二组数字和编译器自动 NUL 结束。 */

/* 函数作用：组织 S 态各模块初始化、装载 Shell 并首次进入用户态。 */
void                                             /* 裸机内核主函数不向调用者返回值。 */
main(void)                                       /* 组织 S 态初始化并首次进入用户 Shell。 */
{                                                /* 开始 Lab2 的 S 态主流程。 */
  /* 先把 UART 配置为确定的 8N1 状态，并打开接收中断源。 */
  consoleinit();                                 /* 配置 UART 8N1、FIFO 和接收中断源。 */

  /*
   * 个性化 Banner。学号来自 course_sid.h；mod97 由编译期公式得到。
   * 仅这三行启用 lab1 个人行协议，Shell 与用户程序输出保持普通文本。
   */
  console_set_banner_mode(1);                    /* 临时开启个人协议，只包围 Lab1 三行输出。 */
  printf("OSLAB1 sid=%s mod97=0x%x\n",          /* 按课程规定的首行格式组织 Banner。 */
         STRINGIFY(COURSE_SID), (uint)(COURSE_SID % 97U)); /* 输出学号和模 97 个性值。 */

  /* printf 边界自检：0、负数、最大 32 位正整数、十六进制和空字符串。 */
  printf("SELFTEST zero=%d neg=%d max=%d hex=0x%x empty=[%s]\n", /* 组织五类 printf 边界字段。 */
         0, -12345, 2147483647, (uint)(COURSE_SID % 97U), ""); /* 覆盖格式化边界组合。 */

  /* 长字符串自检：输出长度超过常见的 32/64 字节临时缓冲区。 */
  printf("SELFTEST long=%s\n", long_test_text); /* 验证长字符串无需固定小缓冲区。 */
  console_set_banner_mode(0);                   /* 后续 Shell 与用户程序恢复普通明文。 */

  /* 先接管物理页并建立内核页表；启用分页后 UART 仍由恒等映射访问。 */
  kinit();                                      /* 应用降序分配与扣除 14 页个人配额。 */
  kref_selftest();                              /* 在建页表前验证 Lab5 引用数 1→2→1→0 语义。 */
  kvminit();                                    /* 映射 UART、PLIC、全部 RAM 与跳板。 */
  kvminithart();                                /* 写 satp 启用 SV39 并刷新本核 TLB。 */

  /* 再装陷阱入口，并打开 PLIC 的 hart 0 UART 通道。 */
  trapinit();                                   /* 初始化 stvec 与 tick 计数。 */
  plicinit();                                   /* 设置 UART 外部中断优先级。 */
  plicinithart();                               /* 允许 UART IRQ 投递到 hart 0 S 态。 */
  procinit();                                   /* 初始化进程锁、wait锁和调度器上下文。 */
  binit();                                      /* 建立缓存池，此时尚未发起磁盘请求。 */
  iinit();                                      /* 初始化 inode 缓存的睡眠锁。 */
  fileinit();                                   /* 注册控制台设备及打开文件表。 */
  virtio_disk_init();                            /* 初始化 virtqueue，挂载留给 forkret。 */
  struct proc *first = proc_userinit("sh");      /* 发布 PID 1，由调度器启动磁盘加载。 */
  printf("lab4: policy=stride id=%d default_tickets=%d\n", /* 显示个人策略选择结果。 */
         LAB4_POLICY_ID, first->tickets);        /* 本学号策略ID=6、默认票数=19。 */
  printf("lab4: entering scheduler\n");         /* 首次用户返回现在由调度器触发。 */
  scheduler();                                  /* 永久执行Stride选择和真实swtch。 */
}                                                /* 正常情况下 usertrapret 永不返回到这里。 */

