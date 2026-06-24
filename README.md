# rpi4_ksmon - Kernel Resource Monitor for Raspberry Pi 4

Hệ thống giám sát tài nguyên kernel-space cho Raspberry Pi 4 Model B.
Đề tài môn Hệ điều hành.

## Yêu cầu phần cứng

- Raspberry Pi 4 Model B (4 nhân ARM Cortex-A72)
- OLED SSD1306 128x64 giao tiếp I2C
- LED đơn nối GPIO 23 (qua điện trở 330Ω)

## Kết nối phần cứng

```
SSD1306 VCC  -> RPi4 Pin 1  (3.3V)
SSD1306 GND  -> RPi4 Pin 6  (GND)
SSD1306 SCL  -> RPi4 Pin 5  (GPIO3, I2C1 SCL)
SSD1306 SDA  -> RPi4 Pin 3  (GPIO2, I2C1 SDA)

LED anode    -> RPi4 Pin 16 (GPIO23) qua 330 Ohm
LED cathode  -> RPi4 Pin 14 (GND)
```

## Chuẩn bị hệ thống

```bash
# 1. Bật I2C
sudo raspi-config  # -> Interface Options -> I2C -> Enable

# 2. Hoặc thêm vào /boot/config.txt:
dtparam=i2c_arm=on
dtparam=i2c_arm_baudrate=400000

# 3. Cài kernel headers
sudo apt update
sudo apt install raspberrypi-kernel-headers build-essential i2c-tools

# 4. Verify I2C hoạt động
i2cdetect -y 1  # Phải thấy 0x3c
```

## Build

```bash
cd rpi4_ksmon
chmod +x build.sh load.sh unload.sh test/*.sh
./build.sh
```

## Load modules

```bash
# Áp dụng Device Tree overlay (lần đầu)
sudo dtc -@ -I dts -O dtb -o dts/rpi4-ksmon.dtbo dts/rpi4-ksmon-overlay.dts
sudo cp dts/rpi4-ksmon.dtbo /boot/overlays/
sudo dtoverlay rpi4-ksmon  # không cần reboot

# Load modules
sudo ./load.sh
```

## Kiểm tra

```bash
# Xem /proc debug
cat /proc/ksmon

# Watch live
watch -n 1 cat /proc/ksmon

# Kernel log
sudo dmesg | tail -50

# Test CPU
sudo ./test/test_cpu.sh

# Test scheduler
sudo ./test/test_sched.sh
```

## Unload

```bash
sudo ./unload.sh
```

## Cấu trúc project

```
rpi4_ksmon/
├── ssd1306/           # Module 1: I2C OLED driver
│   ├── rpi4_ssd1306.c
│   ├── rpi4_ssd1306.h
│   ├── font5x7.h
│   └── Makefile
├── ksmon/             # Module 2: Resource monitor
│   ├── ksmon_main.c
│   ├── ksmon_cpu.c
│   ├── ksmon_sched.c
│   ├── ksmon_led.c
│   ├── ksmon.h
│   └── Makefile
├── dts/               # Device Tree overlay
│   └── rpi4-ksmon-overlay.dts
├── test/              # Test scripts
│   ├── test_oled.sh
│   ├── test_cpu.sh
│   └── test_sched.sh
├── docs/              # Tài liệu báo cáo
│   ├── bao_cao_tong_quan.md
│   ├── os_concepts.md
│   ├── so_sanh_oled_stats.md
│   └── checklist.md
├── Makefile
├── build.sh
├── load.sh
└── unload.sh
```

## License

GPL v2 - Linux Kernel Module License
