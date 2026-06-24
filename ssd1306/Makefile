# Makefile cho ssd1306 module
# Cách dùng:
#   make KDIR=/lib/modules/$(uname -r)/build  (trực tiếp trên RPi4)
#   make KDIR=/path/to/rpi-kernel ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-  (cross compile)

# Tên module output
# LƯU Ý: KHÔNG khai báo rpi4_ssd1306-objs vì module name trùng với source file.
# Kernel build system tự biết compile rpi4_ssd1306.c -> rpi4_ssd1306.o -> rpi4_ssd1306.ko
# Nếu khai báo -objs thì gây circular dependency (output = input).
obj-m := rpi4_ssd1306.o

# Đường dẫn kernel headers (overridable từ dòng lệnh)
KDIR ?= /lib/modules/$(shell uname -r)/build

# Thư mục hiện tại
PWD := $(shell pwd)

# Cờ compiler bổ sung
ccflags-y := -Wall -Wextra -Wno-unused-parameter

# Target mặc định
all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean

# Install module (cần sudo)
install:
	$(MAKE) -C $(KDIR) M=$(PWD) modules_install
	depmod -a

.PHONY: all clean install

# Install module (cần sudo)
install:
	$(MAKE) -C $(KDIR) M=$(PWD) modules_install
	depmod -a

.PHONY: all clean install
