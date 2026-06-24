// SPDX-License-Identifier: GPL-2.0-only
/*
 * ksmon_led.c - Điều khiển GPIO LED cảnh báo
 *
 * GIẢI THÍCH GPIO DESCRIPTOR API:
 * =================================
 * Kernel Linux có 2 phong cách GPIO API:
 *
 * 1. Legacy API (DEPRECATED, không dùng):
 *    gpio_request(GPIO_NUM, "label")
 *    gpio_direction_output(GPIO_NUM, 0)
 *    gpio_set_value(GPIO_NUM, 1)
 *    Vấn đề: dùng số nguyên toàn cục, không rõ nguồn gốc
 *
 * 2. Descriptor API (HIỆN ĐẠI, đây là cách dùng):
 *    gpiod_get(dev, "label", GPIOD_OUT_LOW)
 *    gpiod_set_value(gpio_desc, 1)
 *    gpiod_put(gpio_desc)
 *    Ưu điểm: liên kết với device, hỗ trợ Device Tree, an toàn hơn
 *
 * CÁCH KHAI BÁO GPIO TRONG DEVICE TREE:
 * ========================================
 * Trong .dts overlay:
 *   &ksmon_node {
 *     warning-gpios = <&gpio 23 GPIO_ACTIVE_HIGH>;
 *   };
 * Trong code:
 *   led_gpio = devm_gpiod_get(dev, "warning", GPIOD_OUT_LOW);
 *
 * Tên property: "warning-gpios" -> prefix "warning" khi gọi gpiod_get
 *
 * Tác giả: Sinh viên HĐH - Raspberry Pi 4 Model B
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/gpio/consumer.h> /* gpiod_get, gpiod_set_value, etc */
#include <linux/device.h>
#include <linux/err.h>

#include "ksmon.h"

/* =========================================================
 * PUBLIC API
 * ========================================================= */

/**
 * ksmon_led_init() - Khởi tạo GPIO LED
 *
 * Lấy GPIO descriptor từ Device Tree thông qua gpiod_get().
 * Nếu không có Device Tree entry, thử dùng GPIO pin cứng KSMON_LED_GPIO_PIN.
 *
 * @dev: struct device của platform device (để gắn GPIO)
 * Return: 0 nếu OK, errno nếu lỗi
 *
 * FALLBACK: Nếu DTS không có "warning-gpios", thử dùng GPIO số trực tiếp
 * (chỉ trong môi trường phát triển/debug, không khuyến khích production).
 */
int ksmon_led_init(struct device *dev)
{
    struct gpio_desc *gpiod;

    pr_info("ksmon_led: Initializing warning LED GPIO\n");

    /*
     * devm_gpiod_get(): Lấy GPIO descriptor từ Device Tree
     * - dev:       struct device (để lifetime management)
     * - "warning": tên property trong DTS = "warning-gpios"
     * - GPIOD_OUT_LOW: set direction = output, initial value = LOW
     *
     * devm_ prefix: tự động giải phóng khi device detach
     * Không cần gọi gpiod_put() thủ công.
     */
    gpiod = devm_gpiod_get(dev, "warning", GPIOD_OUT_LOW);

    if (IS_ERR(gpiod)) {
        long err = PTR_ERR(gpiod);

        if (err == -ENOENT) {
            /*
             * Không có "warning-gpios" trong DTS.
             * Thử fallback: dùng GPIO by number (chỉ cho debug)
             * Trong kernel hiện đại, cách đúng là phải có DTS entry.
             */
            pr_warn("ksmon_led: 'warning-gpios' not in DTS, "
                    "LED functionality disabled\n");
            g_ksmon.led_gpio = NULL;
            return 0; /* Không phải lỗi nghiêm trọng */
        }

        if (err == -EPROBE_DEFER) {
            /* GPIO controller chưa sẵn sàng, thử lại sau */
            pr_info("ksmon_led: GPIO not ready, deferring probe\n");
            return -EPROBE_DEFER;
        }

        pr_err("ksmon_led: Failed to get warning GPIO: %ld\n", err);
        return (int)err;
    }

    g_ksmon.led_gpio = gpiod;
    g_ksmon.led_on   = false;

    pr_info("ksmon_led: Warning LED GPIO initialized OK\n");
    return 0;
}

/**
 * ksmon_led_exit() - Cleanup GPIO LED
 *
 * Tắt LED trước khi release.
 * Vì dùng devm_gpiod_get(), kernel tự giải phóng GPIO descriptor
 * khi device detach. Ta chỉ cần tắt LED.
 */
void ksmon_led_exit(void)
{
    if (g_ksmon.led_gpio) {
        /* Tắt LED trước khi release */
        gpiod_set_value(g_ksmon.led_gpio, 0);
        g_ksmon.led_on   = false;
        g_ksmon.led_gpio = NULL;
        pr_info("ksmon_led: LED GPIO released\n");
    }
}

/**
 * ksmon_led_update() - Cập nhật trạng thái LED
 *
 * Gọi từ delayed_work mỗi giây.
 * Chỉ thực sự write GPIO nếu trạng thái thay đổi (tránh ghi thừa).
 *
 * @warn: true = bật LED cảnh báo, false = tắt LED
 *
 * Logic cảnh báo (tính trong ksmon_main.c):
 *   - Nếu bất kỳ CPU nào > KSMON_CPU_WARN_THRESHOLD (80%)
 *   - Hoặc nhiệt độ > KSMON_TEMP_WARN_THRESHOLD (70°C)
 *   -> warn = true
 */
void ksmon_led_update(bool warn)
{
    if (!g_ksmon.led_gpio)
        return; /* LED không có, bỏ qua */

    /* Chỉ ghi GPIO khi trạng thái thay đổi */
    if (warn != g_ksmon.led_on) {
        /*
         * gpiod_set_value(): set giá trị GPIO (0 hoặc 1)
         * Hàm này xử lý cả active-low GPIO tự động.
         * (Nếu GPIO được định nghĩa GPIO_ACTIVE_LOW trong DTS,
         *  set_value(1) sẽ thực sự kéo pin xuống LOW)
         */
        gpiod_set_value(g_ksmon.led_gpio, warn ? 1 : 0);
        g_ksmon.led_on = warn;

        pr_info("ksmon_led: LED %s\n", warn ? "ON (WARNING)" : "OFF (normal)");
    }
}
