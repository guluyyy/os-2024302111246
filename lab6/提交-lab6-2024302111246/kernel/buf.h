#ifndef LAB6_BUF_H
#define LAB6_BUF_H

/* 槽位身份和引用计数由 bcache.lock 保护，块内容和有效/脏标志由 lock 保护。 */
struct buf {
  int assigned;            /* 区分从未使用的槽位与真正的 (dev, blockno) 映射。 */
  int valid;               /* 当前身份的数据是否已读入。 */
  int disk;                /* VirtIO 驱动在自己的锁下维护 DMA 完成状态。 */
  int dirty;               /* 数据已改变但尚未写回原位。 */
  uint dev, blockno;       /* 缓存键，必须在全局缓存锁内变更。 */
  uint refcnt;             /* 活跃借用、等待者及日志固定引用之和。 */
  uint64 stamp, freq;      /* LRU/FIFO/LFU 使用的时间戳及频次。 */
  int ref_bit;             /* CLOCK 的二次机会位。 */
  struct sleeplock lock;   /* 可跨磁盘睡眠等待持有的块独占锁。 */
  uchar data[BSIZE];       /* 整个磁盘块的数据。 */
};
#endif
