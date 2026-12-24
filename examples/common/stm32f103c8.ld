/* stm32f103c8.ld —— STM32F103C8T6：64 KB Flash / 20 KB SRAM */
ENTRY(Reset_Handler)

MEMORY
{
  FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 64K
  RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 20K
}

_estack     = ORIGIN(RAM) + LENGTH(RAM);   /* 栈顶 = RAM 末尾，向下生长 */
_Min_Heap_Size  = 0;
_Min_Stack_Size = 0x400;                   /* 至少 1 KB 栈，ld 末尾会检查 */

SECTIONS
{
  /* 1. 中断向量表必须放在 0x08000000 最开头 */
  .isr_vector :
  {
    KEEP(*(.isr_vector))
  } > FLASH

  /* 2. 代码 */
  .text :
  {
    *(.text.Reset_Handler)
    *(.text*)
    *(.rodata*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)
    KEEP(*(.init))
    KEEP(*(.fini))
  } > FLASH

  /* 3. .data 的"初始值副本"存在 Flash，运行地址在 RAM（启动代码负责拷贝） */
  _sidata = LOADADDR(.data);
  .data :
  {
    _sdata = .;
    *(.data*)
    _edata = .;
  } > RAM AT > FLASH

  /* 4. .bss 启动代码清零 */
  .bss (NOLOAD) :
  {
    _sbss = .;
    *(.bss*)
    *(COMMON)
    _ebss = .;
  } > RAM

  /* 5. 检查 RAM 是否够栈 */
  ._user_heap_stack (NOLOAD) :
  {
    . = ALIGN(8);
    PROVIDE(end = .);
    PROVIDE(_end = .);
    . = . + _Min_Heap_Size;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
  } > RAM

  /DISCARD/ :
  {
    libc.a (*)
    libm.a (*)
    libgcc.a (*)
  }
}
