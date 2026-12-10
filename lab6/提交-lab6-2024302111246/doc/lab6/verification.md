# Lab6 验收结果

在 WSL 的 RISC-V 交叉工具链和 QEMU virt 单核环境执行。mkfs 报告 2000 块，总元数据 55 块，其中日志区 39 块。

| 验收项 | 实测结果 |
| --- | --- |
| 磁盘 ELF 启动 | `lab6: loaded /sh from disk`，进入 `sh>` |
| 块缓存自测 | `LAB6 BIO PASS: cache hit, CLOCK victim, dirty writeback` |
| 日志吸收自测 | `LAB6 WAL PASS: 5 writes absorbed into 1 block, installed` |
| 课程压力测试 | `T1 PASS: concurrent rw + link/unlink consistent` |
| 综合文件系统测试 | `FSTEST PASS`，宿主对比测试前后空闲块位图一致 |
| 断电矩阵 | 六个阶段全部符合预测，重启恢复完成后日志头均为零，见 crashmap.md |
| Lab5 回归 | `zerocopy`、`cowpair`、`echo hello world` 和 `cowtest` 通过 |
| Lab4 回归 | `bench` 正常回收 8 个并发子进程并打印 PASS |
| Lab3 回归 | `badaccess`、`memcap` 以及本工程补充的 `vmtest` 通过 |
| Lab2 回归 | 课程串口注入工具报告全部 EXPECT 通过，包括 `badecall`、`BUFSTORM lines=4 bytes=108` 和后续 `hi` |

为避免修改演示镜像，断电与压力回归在独立的临时镜像副本上执行。完整串口记录与验收脚本随工作区交付。
