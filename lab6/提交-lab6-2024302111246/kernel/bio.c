#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "buf.h"
#include "course_sid.h"

static struct {
  struct spinlock lock;               /* 串行查重、选槽和发布缓存身份。 */
  struct buf slots[LAB6_BUF_SLOTS];     /* 实验个性化缓存容量。 */
  uint hand;                          /* CLOCK 下次检查的位置。 */
  uint64 clock;                       /* LRU、FIFO、LFU 使用的逻辑时间。 */
  uint64 reads;                       /* 自测观测真实磁盘读取次数。 */
} bcache;

/* 初始化缓存槽位。此处可以在没有当前进程的启动上下文调用。 */
void
binit(void)
{
  initlock(&bcache.lock, "bcache");
  for (int i = 0; i < LAB6_BUF_SLOTS; i++)
    initsleeplock(&bcache.slots[i].lock, "buffer");
}

/* 在全局锁覆盖下查找现有身份，包括正在装载或等待块锁的槽位。 */
static struct buf *
lookup(uint dev, uint blockno)
{
  for (struct buf *b = bcache.slots; b < bcache.slots + LAB6_BUF_SLOTS; b++)
    if (b->assigned && b->dev == dev && b->blockno == blockno)
      return b;
  return 0;
}

/* CLOCK 在第二轮最多再扫一圈。其他策略只在未借用槽位中比较元数据。 */
static struct buf *
victim(void)
{
  for (int i = 0; i < LAB6_BUF_SLOTS; i++)
    if (!bcache.slots[i].assigned)
      return &bcache.slots[i];
#if LAB6_REPLACE_POLICY == 2
  for (int i = 0; i < 2 * LAB6_BUF_SLOTS; i++) {
    struct buf *b = &bcache.slots[bcache.hand];
    bcache.hand = (bcache.hand + 1) % LAB6_BUF_SLOTS;
    if (b->refcnt != 0)
      continue;
    if (!b->ref_bit)
      return b;
    b->ref_bit = 0;                    /* 放过本轮，后续还需再次检查引用。 */
  }
  return 0;
#else
  struct buf *best = 0;
  for (int i = 0; i < LAB6_BUF_SLOTS; i++) {
    struct buf *b = &bcache.slots[i];
    if (b->refcnt != 0)
      continue;
#if LAB6_REPLACE_POLICY == 3
    if (!best || b->freq < best->freq ||
        (b->freq == best->freq && b->stamp < best->stamp))
#else
    if (!best || b->stamp < best->stamp)
#endif
      best = b;
  }
  return best;
#endif
}

/* 获取一个带独占块锁的引用。旧脏块回写完成前保留旧身份。 */
static struct buf *
bget(uint dev, uint blockno)
{
  struct buf *b;
  for (;;) {
    acquire(&bcache.lock);
    b = lookup(dev, blockno);
    if (b) {
      b->refcnt++;
      b->ref_bit = 1;
      b->freq++;
#if LAB6_REPLACE_POLICY == 0
      b->stamp = ++bcache.clock;
#endif
      release(&bcache.lock);
      acquiresleep(&b->lock);
      return b;
    }
    b = victim();
    if (!b)
      panic("bget: no buffers");
    b->refcnt = 1;                     /* 独占候选，其他请求仍可命中旧身份。 */
    if (b->valid && b->dirty) {
      release(&bcache.lock);
      acquiresleep(&b->lock);
      bwrite(b);                       /* DMA 使用原 dev/blockno 写盘。 */
      acquire(&bcache.lock);
      if (b->refcnt != 1 || lookup(dev, blockno)) {
        /* 窗口内发生旧块借用或新块安装，归还引用后重查。 */
        release(&bcache.lock);
        brelse(b);
        continue;
      }
      /* 自旋锁内切换身份，直到释放前其他查重者都看不到中间状态。 */
      b->dev = dev;
      b->blockno = blockno;
      b->valid = 0;
      b->stamp = ++bcache.clock;
      b->freq = b->ref_bit = 1;
      release(&bcache.lock);
      return b;
    }
    b->dev = dev;
    b->blockno = blockno;
    b->assigned = 1;
    b->valid = 0;
    b->stamp = ++bcache.clock;
    b->freq = b->ref_bit = 1;
    release(&bcache.lock);
    acquiresleep(&b->lock);
    return b;
  }
}

/* 读取缓存块，首次装入才发起磁盘读。 */
struct buf *
bread(uint dev, uint blockno)
{
  struct buf *b = bget(dev, blockno);
  if (!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
    acquire(&bcache.lock);
    bcache.reads++;
    release(&bcache.lock);
  }
  return b;
}

/* 同步写回当前块。日志层决定何时允许写回原位。 */
void
bwrite(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("bwrite: unlocked");
  virtio_disk_rw(b, 1);
  b->dirty = 0;
}

/* 日志固定引用和普通借用共享同一个引用计数。 */
void
bpin(struct buf *b)
{
  acquire(&bcache.lock);
  b->refcnt++;
  release(&bcache.lock);
}

void
bunpin(struct buf *b)
{
  acquire(&bcache.lock);
  if (b->refcnt == 0)
    panic("bunpin: no reference");
  b->refcnt--;
  release(&bcache.lock);
}

/* 先解块锁，再撤销引用，避免该槽位在持锁时被重新分配。 */
void
brelse(struct buf *b)
{
  if (!holdingsleep(&b->lock))
    panic("brelse: unlocked");
  releasesleep(&b->lock);
  bunpin(b);
}

#ifdef LAB6_SELFTEST
/* 只在自测构建与测试镜像上使用。最后恢复测试块的原内容。 */
void
bio_selftest(void)
{
  const uint first = FSSIZE - LAB6_BUF_SLOTS - 1;
  uchar saved[BSIZE];
  uint64 before = bcache.reads;
  struct buf *b = bread(ROOTDEV, first);
  memmove(saved, b->data, BSIZE);
  brelse(b);
  b = bread(ROOTDEV, first);
  if (bcache.reads != before + 1)
    panic("bio_selftest: cache miss");
  b->data[0] = saved[0] ^ 0xff;
  b->dirty = 1;                          /* 独立测试块不属于任何 WAL 事务。 */
  brelse(b);
  for (uint i = 1; i < LAB6_BUF_SLOTS; i++)
    brelse(bread(ROOTDEV, first + i));   /* 填满缓存，所有引用位为 1。 */
  brelse(bread(ROOTDEV, first + LAB6_BUF_SLOTS));
  acquire(&bcache.lock);
  if (lookup(ROOTDEV, first) || !lookup(ROOTDEV, first + 1))
    panic("bio_selftest: victim");
  release(&bcache.lock);
#if LAB6_REPLACE_POLICY == 2
  /* 第一轮扫描已清除余下旧块的引用位。命中次旧块再制造未命中。 */
  brelse(bread(ROOTDEV, first + 1));
  brelse(bread(ROOTDEV, first - 1));
  acquire(&bcache.lock);
  if (!lookup(ROOTDEV, first + 1) || lookup(ROOTDEV, first + 2))
    panic("bio_selftest: CLOCK second chance");
  release(&bcache.lock);
#endif
  b = bread(ROOTDEV, first);
  if (b->data[0] != (uchar)(saved[0] ^ 0xff))
    panic("bio_selftest: dirty writeback");
  memmove(b->data, saved, BSIZE);
  bwrite(b);
  brelse(b);
  printf("LAB6 BIO PASS: cache hit, CLOCK victim, dirty writeback\n");
}
#endif
