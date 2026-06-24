# Makefile cho ksmon module
# ksmon_main.c, ksmon_cpu.c, ksmon_sched.c, ksmon_led.c -> rpi4_ksmon.ko

obj-m := rpi4_ksmon.o

# Ghép nhiều file .c thành 1 module
rpi4_ksmon-objs := ksmon_main.o ksmon_cpu.o ksmon_sched.o ksmon_led.o

KDIR ?= /lib/modules/$(shell uname -r)/build
PWD  := $(shell pwd)

# QUAN TRỌNG: Chỉ đường dẫn Module.symvers của rpi4_ssd1306.ko
# để modpost biết các symbol ssd1306_clear/flush/draw_string/etc. đến từ đâu.
# Không có dòng này -> ERROR: modpost: "ssd1306_flush" undefined!
KBUILD_EXTRA_SYMBOLS := $(PWD)/../ssd1306/Module.symvers

# Header ssd1306
ccflags-y := -Wall -Wextra -Wno-unused-parameter -I$(PWD)/../ssd1306

all:
	$(MAKE) -C $(KDIR) M=$(PWD) KBUILD_EXTRA_SYMBOLS=$(KBUILD_EXTRA_SYMBOLS) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

.PHONY: all clean
