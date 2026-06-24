# Top-level Makefile cho toàn project rpi4_ksmon
# Build cả 2 module theo đúng thứ tự

KDIR ?= /lib/modules/$(shell uname -r)/build

all: ssd1306 ksmon

ssd1306:
	$(MAKE) -C ssd1306 KDIR=$(KDIR)

ksmon: ssd1306
	$(MAKE) -C ksmon KDIR=$(KDIR)

clean:
	$(MAKE) -C ssd1306 clean
	$(MAKE) -C ksmon clean

.PHONY: all ssd1306 ksmon clean
