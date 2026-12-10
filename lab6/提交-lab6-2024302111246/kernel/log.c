#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "logbudget.h"
#include "fs.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "buf.h"

/* 持久化头块。只有 n 大于零时，后方日志数据才具有提交语义。 */
struct logheader {
  int n;
  int block[LAB6_LOG_BLOCKS];
};

static struct {
  struct spinlock lock;          /* 保护准入、当前登记头和提交状态。 */
  uint start, dev, fs_size, size;
  int outstanding, committing;
  struct logheader lh;
} log;

/* 写入日志头，非空头块写完是事务提交点，空头块表示安装结束。 */
static void
write_head(void)
{
  struct buf *b = bread(log.dev, log.start);
  memmove(b->data, &log.lh, sizeof(log.lh));
  bwrite(b);
  brelse(b);
}

/* 将日志块重放至原位。恢复时没有内存中的事务固定引用。 */
static void
install_trans(int recovering)
{
  for (int i = 0; i < log.lh.n; i++) {
    struct buf *src = bread(log.dev, log.start + 1 + i);
    struct buf *dst = bread(log.dev, log.lh.block[i]);
    memmove(dst->data, src->data, BSIZE);
    bwrite(dst);
    if (!recovering)
      bunpin(dst);
    brelse(dst);
    brelse(src);
    if (!recovering && i + 1 == (log.lh.n + 1) / 2 && crash_should_fire(4))
      crash_at(4);
  }
}

/* 校验日志头与原位块号后进行幂等重放，最后清除提交记录。 */
static void
recover_from_log(void)
{
  struct buf *b = bread(log.dev, log.start);
  memmove(&log.lh, b->data, sizeof(log.lh));
  brelse(b);
  if (log.lh.n < 0 || log.lh.n > LAB6_LOG_BLOCKS || (uint)log.lh.n >= log.size)
    panic("log: invalid header count");
  for (int i = 0; i < log.lh.n; i++) {
    uint target = (uint)log.lh.block[i];
    if (target < log.start + log.size || target >= log.fs_size)
      panic("log: invalid target");
  }
  printf("lab6: recovery header.n=%d\n", log.lh.n);
  if (log.lh.n != 0) {
    install_trans(1);
    log.lh.n = 0;
    write_head();
  }
}

/* 保存盘面布局，随后在当前进程上下文中恢复未安装完的事务。 */
void
initlog(int dev, struct superblock *sb)
{
  if (sizeof(struct logheader) > BSIZE || sb->nlog != LAB6_LOG_BLOCKS + 1 ||
      sb->logstart != 2 || sb->nlog > sb->size - 2)
    panic("log: bad layout");
  initlock(&log.lock, "log");
  log.start = sb->logstart;
  log.dev = dev;
  log.fs_size = sb->size;
  log.size = sb->nlog;
  recover_from_log();
}

/* 给每个活跃操作预留最坏情况的脏块数，提交阶段禁止新操作。 */
void
begin_op(void)
{
  acquire(&log.lock);
  while (log.committing || log.lh.n + (log.outstanding + 1) * OP_MAX_BLOCKS > LOG_PIN_CAP)
    sleep(&log, &log.lock);
  log.outstanding++;
  release(&log.lock);
}

/* 登记块号。相同块再次修改时复用同一条目和固定引用。 */
void
log_write(struct buf *b)
{
  if (!holdingsleep(&b->lock) || b->dev != log.dev)
    panic("log_write: invalid buffer");
  acquire(&log.lock);
  if (log.outstanding < 1 || log.committing)
    panic("log_write: outside transaction");
  int i;
  for (i = 0; i < log.lh.n; i++)
    if (log.lh.block[i] == (int)b->blockno)
      break;
  if (i == log.lh.n) {
    if (i >= LAB6_LOG_BLOCKS || i >= LOG_PIN_CAP)
      panic("too big a transaction");
    log.lh.block[log.lh.n++] = b->blockno;
    bpin(b);
  }
  b->dirty = 1;
  release(&log.lock);
}

/* 将脏块复制到连续的日志数据区，期间保留所有原位块的固定引用。 */
static void
write_log(void)
{
  for (int i = 0; i < log.lh.n; i++) {
    struct buf *dst = bread(log.dev, log.start + 1 + i);
    struct buf *src = bread(log.dev, log.lh.block[i]);
    memmove(dst->data, src->data, BSIZE);
    bwrite(dst);
    brelse(src);
    brelse(dst);
    if (i + 1 == (log.lh.n + 1) / 2 && crash_should_fire(1))
      crash_at(1);
  }
}

/* 四步落盘。磁盘写同步完成后才检查各阶段复位钩子。 */
static void
commit(void)
{
  if (!log.lh.n)
    return;
  write_log();
  if (crash_should_fire(2))
    crash_at(2);
  write_head();                   /* 原子提交点，之后的重启必须重放。 */
  if (crash_should_fire(3))
    crash_at(3);
  install_trans(0);
  if (crash_should_fire(5))
    crash_at(5);
  log.lh.n = 0;
  write_head();
}

/* 最后一个操作负责提交。磁盘 I/O 期间不持有日志自旋锁。 */
void
end_op(void)
{
  acquire(&log.lock);
  if (log.outstanding < 1 || log.committing)
    panic("end_op: unbalanced");
  if (--log.outstanding == 0) {
    log.committing = 1;
    release(&log.lock);
    commit();
    acquire(&log.lock);
    log.committing = 0;
  }
  wakeup(&log);
  release(&log.lock);
}

#ifdef LAB6_SELFTEST
/* 在首进程验证同块吸收，并直接重读原位磁盘块确认最终值。 */
void
log_selftest(void)
{
  uint blockno = log.fs_size - 1;   /* 测试镜像高端空闲块。 */
  begin_op();
  struct buf *b = bread(log.dev, blockno);
  uchar saved = b->data[0];
  for (int i = 1; i <= 5; i++) {
    b->data[0] = (uchar)i;
    log_write(b);
  }
  if (log.lh.n != 1)
    panic("log_selftest: absorption");
  brelse(b);
  end_op();
  b = bread(log.dev, blockno);
  virtio_disk_rw(b, 0);                /* 绕过缓存命中，确认原位盘块已落盘。 */
  if (b->data[0] != 5 || b->dirty)
    panic("log_selftest: install");
  brelse(b);
  begin_op();
  b = bread(log.dev, blockno);
  b->data[0] = saved;
  log_write(b);
  brelse(b);
  end_op();
  printf("LAB6 WAL PASS: 5 writes absorbed into 1 block, installed\n");
}
#endif
