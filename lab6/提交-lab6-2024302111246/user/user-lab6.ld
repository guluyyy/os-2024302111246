/* 按页拆分 LOAD 段，kexec 可直接从 ELF 权限构造 Sv39 页表。 */
OUTPUT_ARCH(riscv)
ENTRY(main)
PHDRS {
  text PT_LOAD FLAGS(5);            /* R-X 代码和只读常量。 */
  data PT_LOAD FLAGS(6);            /* RW- 已初始化数据与 BSS。 */
}
SECTIONS {
  . = 0;
  .text : { *(.text .text.*) } :text
  .rodata : { *(.rodata .rodata.* .srodata .srodata.*) } :text
  . = ALIGN(0x1000);
  .data : { *(.data .data.* .sdata .sdata.*) } :data
  .bss : { *(.bss .bss.* .sbss .sbss.*) *(COMMON) } :data
  end = .;
}
