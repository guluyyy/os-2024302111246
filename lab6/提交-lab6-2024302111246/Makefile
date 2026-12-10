# Lab6 在本目录构建内核、磁盘 ELF 和 fs.img。
CC      = riscv64-unknown-elf-gcc
LD      = riscv64-unknown-elf-ld
OBJCOPY = riscv64-unknown-elf-objcopy
QEMU    = qemu-system-riscv64
HOSTCC ?= cc
SELFTEST ?= 0

CFLAGS = -Wall -Werror -O -std=gnu99 -mcmodel=medany -ffreestanding \
         -nostdlib -fno-common -ggdb -march=rv64gc -fno-stack-protector \
         -fno-pie -fno-builtin -I.
UFLAGS = $(CFLAGS) -DSID=2024302111246
ifeq ($(SELFTEST),1)
KFLAGS = -DLAB6_SELFTEST
endif

# 普通验收和内核自测使用不同的目标目录，避免复用错误的宏配置。
KBUILD = build/kernel-$(SELFTEST)
KMODS = entry start timervec kernelvec trampoline kalloc string console printf \
        plic vm spinlock proc swtch syscall trap main sleeplock bio log fs file sysfile \
        virtio_disk crash
OBJS = $(addprefix $(KBUILD)/,$(addsuffix .o,$(KMODS)))
UPROGS = sh hi spin badecall bufstorm badaccess copycross memcap vmtest bench \
         lottery_test stride_test alt stride_change zerocopy cowpair echo cowtest
UPROGS += fsstress cat crashtest fstest
USER_ELFS = $(addprefix user/_,$(UPROGS))
ULIB = build/user/ulib.o build/user/printf.o build/user/usys.o build/user/common.o

# 每次调用按所选构建配置链接，确保切换 SELFTEST 时内核匹配。
kernel/kernel: $(OBJS) kernel/kernel.ld FORCE
	$(LD) -T kernel/kernel.ld -o $@ $(OBJS)

$(KBUILD)/%.o: kernel/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(KFLAGS) -Ikernel -MMD -MP -c -o $@ $<

$(KBUILD)/%.o: kernel/%.S Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(KFLAGS) -Ikernel -MMD -MP -c -o $@ $<

user/usys.S: user/usys.pl
	perl $< > $@

# 两个规则的目标相同，优先使用 user 下的程序，课程前序测试来自 tests。
build/user/%.o: user/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(UFLAGS) -Iuser -MMD -MP -c -o $@ $<

build/user/%.o: tests/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(UFLAGS) -Iuser -MMD -MP -c -o $@ $<

build/user/usys.o: user/usys.S Makefile
	@mkdir -p $(@D)
	$(CC) $(UFLAGS) -MMD -MP -c -o $@ $<

.SECONDARY:
user/_%: build/user/%.o $(ULIB) user/user-lab6.ld
	$(LD) -T user/user-lab6.ld -o build/user/$*.elf $(filter %.o,$^)
	$(OBJCOPY) -S build/user/$*.elf $@

mkfs/mkfs: mkfs/mkfs.c kernel/fs.h kernel/param.h kernel/types.h kernel/stat.h kernel/course_sid.h
	$(HOSTCC) -Wall -Werror -I. -o $@ $<

# 原子替换新构建的镜像，避免 mkfs 失败时留下半个镜像。
fs.img: mkfs/mkfs $(USER_ELFS)
	./mkfs/mkfs $@.tmp $(USER_ELFS)
	mv $@.tmp $@

fsimg: fs.img

# cache=directsync 保证测试的 I/O 完成边界能用于断电矩阵。
qemu: kernel/kernel fs.img
	$(QEMU) -machine virt -bios none -kernel kernel/kernel -m 128M -smp 1 -nographic \
	  -global virtio-mmio.force-legacy=false \
	  -drive file=fs.img,if=none,format=raw,id=x0,cache=directsync \
	  -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0

clean:
	rm -rf build
	rm -f kernel/kernel user/usys.S $(USER_ELFS) mkfs/mkfs fs.img fs.img.tmp

-include $(wildcard $(KBUILD)/*.d build/user/*.d)
.PHONY: qemu clean fsimg FORCE
FORCE:
