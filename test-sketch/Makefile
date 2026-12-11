# Autophix 9610 LCD + keypad bring-up test (SRAM, attach mode)
CROSS   = arm-none-eabi-
CFLAGS  = -mcpu=cortex-m3 -mthumb -Os -ffreestanding -fno-builtin \
          -Wall -Wextra -nostdlib -nostartfiles -fomit-frame-pointer
LDFLAGS = -T sram.ld -Wl,--gc-sections -nostdlib

all: lcd_buttons_test.bin

lcd_buttons_test.elf: lcd_buttons_test.c sram.ld
	$(CROSS)gcc $(CFLAGS) $(LDFLAGS) -o $@ lcd_buttons_test.c

lcd_buttons_test.bin: lcd_buttons_test.elf
	$(CROSS)objcopy -O binary $< $@
	@echo "---"; $(CROSS)size $< ; \
	 echo "entry: 0x$$($(CROSS)nm $< | awk '/ _start$$/{print $$1}')"

clean:
	rm -f lcd_buttons_test.elf lcd_buttons_test.bin
