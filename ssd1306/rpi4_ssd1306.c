// SPDX-License-Identifier: GPL-2.0-only
/*
 * rpi4_ssd1306.c - I2C kernel driver cho OLED SSD1306 128x64
 *
 * KIẾN TRÚC DRIVER:
 * =================
 * Driver này implement I2C client driver theo mô hình chuẩn Linux:
 *   1. Định nghĩa i2c_driver với probe/remove callback
 *   2. Đăng ký với I2C subsystem qua module_i2c_driver()
 *   3. Kernel tự động gọi probe() khi phát hiện thiết bị trùng compatible
 *   4. Trong probe(): khởi tạo phần cứng, phân bổ resources
 *   5. Export API để module khác sử dụng
 *
 * ĐIỂM QUAN TRỌNG VỀ LOCKING:
 * ===========================
 * - Framebuffer và I2C access được bảo vệ bởi mutex (không phải spinlock)
 * - Lý do dùng mutex: I2C transfer CÓ THỂ SLEEP (blocking call)
 * - spinlock KHÔNG cho phép sleep -> sẽ gây kernel panic nếu dùng sai
 * - Vì vậy, ssd1306_flush() PHẢI gọi từ context có thể sleep
 *   (workqueue, kthread, process context) - KHÔNG gọi từ interrupt/tracepoint
 *
 * KẾT NỐI PHẦN CỨNG:
 * ===================
 * SSD1306 SCL -> Pi GPIO 3 (I2C1 SCL)
 * SSD1306 SDA -> Pi GPIO 2 (I2C1 SDA)
 * SSD1306 VCC -> Pi 3.3V
 * SSD1306 GND -> Pi GND
 *
 * Tác giả: Sinh viên HĐH - Raspberry Pi 4 Model B
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/delay.h>

#include "rpi4_ssd1306.h"
#include "font5x7.h"

/* =========================================================
 * BIẾN TOÀN CỤC (module-level singleton)
 * Vì màn hình chỉ có 1 instance, ta dùng global pointer
 * ========================================================= */

/* Con trỏ tới device duy nhất, NULL nếu chưa probe hoặc đã remove */
static struct ssd1306_dev *g_dev = NULL;

/* =========================================================
 * HÀM NỘI BỘ: GỬI COMMAND/DATA QUA I2C
 * ========================================================= */

/**
 * ssd1306_write_cmd() - Gửi 1 byte command xuống SSD1306
 *
 * Giao thức I2C của SSD1306:
 *   [START] [ADDR+W] [CTRL_BYTE=0x00] [CMD_BYTE] [STOP]
 *
 * @client: i2c_client của thiết bị
 * @cmd:    Byte command cần gửi
 * Return:  0 nếu OK, errno nếu lỗi
 *
 * ĐÂY LÀ BLOCKING CALL - không gọi từ interrupt context!
 */
static int ssd1306_write_cmd(struct i2c_client *client, u8 cmd)
{
    u8 buf[2] = { SSD1306_CTRL_CMD, cmd };
    int ret;

    ret = i2c_master_send(client, buf, sizeof(buf));
    if (ret < 0) {
        dev_err(&client->dev, "I2C cmd write failed: 0x%02x, err=%d\n",
                cmd, ret);
        return ret;
    }
    return 0;
}

/**
 * ssd1306_write_data_bulk() - Gửi mảng data bytes xuống SSD1306
 *
 * Giao thức: [START] [ADDR+W] [CTRL=0x40] [DATA...] [STOP]
 *
 * Dùng i2c_msg + i2c_transfer để gửi nhiều bytes hiệu quả hơn.
 * Tránh gọi i2c_master_send nhiều lần vì mỗi lần tạo START/STOP.
 *
 * @client: i2c_client của thiết bị
 * @data:   Mảng bytes cần gửi
 * @len:    Số bytes
 * Return:  0 nếu OK, errno nếu lỗi
 */
static int ssd1306_write_data_bulk(struct i2c_client *client,
                                    const u8 *data, size_t len)
{
    /*
     * Chuẩn bị buffer: thêm control byte 0x40 vào đầu.
     * Ta cần allocate 1 + len bytes.
     * Dùng kmalloc để tránh stack overflow với buffer lớn (1025 bytes).
     */
    u8 *buf;
    struct i2c_msg msg;
    int ret;

    buf = kmalloc(1 + len, GFP_KERNEL);
    if (!buf)
        return -ENOMEM;

    buf[0] = SSD1306_CTRL_DATA;  /* Control byte: data mode */
    memcpy(buf + 1, data, len);

    msg.addr  = client->addr;
    msg.flags = 0;               /* Write */
    msg.len   = 1 + len;
    msg.buf   = buf;

    ret = i2c_transfer(client->adapter, &msg, 1);
    if (ret < 0) {
        dev_err(&client->dev, "I2C data bulk write failed, err=%d\n", ret);
    } else {
        ret = 0; /* i2c_transfer trả về số message, không phải 0 */
    }

    kfree(buf);
    return ret;
}

/* =========================================================
 * HÀM NỘI BỘ: KHỞI TẠO PHẦN CỨNG SSD1306
 * ========================================================= */

/**
 * ssd1306_hw_init() - Gửi chuỗi lệnh khởi tạo phần cứng SSD1306
 *
 * Chuỗi lệnh này tuân theo Application Note của Solomon Systech.
 * Thứ tự CÓ QUAN TRỌNG - không được đảo lộn.
 *
 * @client: i2c_client
 * Return:  0 nếu OK, errno nếu lỗi I2C
 */
static int ssd1306_hw_init(struct i2c_client *client)
{
    int ret;

/* Macro helper để gửi lệnh và kiểm tra lỗi */
#define CMD(x) do { \
    ret = ssd1306_write_cmd(client, (x)); \
    if (ret) return ret; \
} while (0)

    CMD(SSD1306_CMD_DISPLAY_OFF);           /* Tắt màn hình trước khi init */

    CMD(SSD1306_CMD_SET_MUX_RATIO);         /* Multiplex ratio */
    CMD(0x3F);                               /* 63 = 64 rows */

    CMD(SSD1306_CMD_SET_DISPLAY_OFFSET);    /* Display offset */
    CMD(0x00);                               /* Không offset */

    CMD(SSD1306_CMD_SET_START_LINE | 0x00); /* Start line = 0 */

    CMD(SSD1306_CMD_SEG_REMAP_FLIP);        /* Mirror theo trục ngang */
    CMD(SSD1306_CMD_COM_SCAN_FLIP);         /* Mirror theo trục dọc */

    CMD(SSD1306_CMD_SET_COM_PINS);          /* COM pin configuration */
    CMD(0x12);                               /* Alternative COM, no remap */

    CMD(SSD1306_CMD_SET_CONTRAST);          /* Contrast */
    CMD(0xCF);                               /* Cao nhất */

    CMD(SSD1306_CMD_ENTIRE_DISPLAY_ON);     /* Output theo GDDRAM */
    CMD(SSD1306_CMD_NORMAL_DISPLAY);        /* Normal: 1=ON, 0=OFF */

    CMD(SSD1306_CMD_SET_OSC_FREQ);          /* Clock */
    CMD(0x80);                               /* Default */

    CMD(SSD1306_CMD_SET_PRECHARGE);         /* Pre-charge period */
    CMD(0xF1);

    CMD(SSD1306_CMD_SET_VCOM_DESELECT);     /* VCOMH */
    CMD(0x40);

    CMD(SSD1306_CMD_CHARGE_PUMP);           /* Bật nội bộ charge pump */
    CMD(0x14);                               /* Enable */

    CMD(SSD1306_CMD_MEM_ADDR_MODE);         /* Memory addressing mode */
    CMD(SSD1306_ADDR_MODE_HORIZONTAL);      /* Horizontal: auto increment */

    CMD(SSD1306_CMD_DISPLAY_ON);            /* Bật màn hình */

#undef CMD

    dev_info(&client->dev, "SSD1306 hardware init OK\n");
    return 0;
}

/* =========================================================
 * EXPORTED API IMPLEMENTATION
 * ========================================================= */

/**
 * ssd1306_clear() - Xóa framebuffer về toàn 0
 * Thread-safe qua mutex.
 */
void ssd1306_clear(void)
{
    if (!g_dev || !g_dev->is_ready)
        return;

    mutex_lock(&g_dev->lock);
    memset(g_dev->fb, 0, SSD1306_BUF_SIZE);
    mutex_unlock(&g_dev->lock);
}
EXPORT_SYMBOL_GPL(ssd1306_clear);

/**
 * ssd1306_draw_pixel() - Vẽ pixel tại (x, y)
 *
 * Công thức địa chỉ framebuffer SSD1306:
 *   SSD1306 tổ chức bộ nhớ theo "pages" theo chiều dọc
 *   Mỗi page = 8 hàng pixel
 *   page  = y / 8      -> chọn page nào
 *   bit   = y % 8      -> chọn bit nào trong byte
 *   index = page * 128 + x -> vị trí trong mảng 1D
 */
void ssd1306_draw_pixel(int x, int y, bool on)
{
    u8 page, bit;
    int index;

    if (!g_dev || !g_dev->is_ready)
        return;

    /* Kiểm tra biên */
    if (x < 0 || x >= SSD1306_WIDTH || y < 0 || y >= SSD1306_HEIGHT)
        return;

    page  = y / 8;
    bit   = y % 8;
    index = page * SSD1306_WIDTH + x;

    /* Không cần mutex ở đây vì từng byte write là atomic trên ARM */
    /* Nhưng nếu cần đảm bảo tuyệt đối, có thể thêm mutex */
    if (on)
        g_dev->fb[index] |=  (1 << bit);
    else
        g_dev->fb[index] &= ~(1 << bit);
}
EXPORT_SYMBOL_GPL(ssd1306_draw_pixel);

/**
 * ssd1306_draw_char() - Vẽ ký tự ASCII tại (x, y)
 *
 * Dùng font 5x7: mỗi ký tự = 5 cột bytes.
 * Mỗi byte = 7 bits theo chiều dọc (bit 0 = hàng trên cùng).
 */
void ssd1306_draw_char(int x, int y, char c)
{
    const u8 *glyph;
    int col, row;

    if (!FONT5X7_VALID((u8)c))
        c = ' '; /* Thay ký tự không hợp lệ bằng space */

    glyph = font5x7[(u8)c - 0x20];

    /* Vẽ từng cột của ký tự */
    for (col = 0; col < FONT5X7_CHAR_WIDTH; col++) {
        for (row = 0; row < FONT5X7_CHAR_HEIGHT; row++) {
            /* Kiểm tra bit 'row' trong byte 'col' của glyph */
            bool pixel_on = (glyph[col] >> row) & 0x01;
            ssd1306_draw_pixel(x + col, y + row, pixel_on);
        }
    }
}
EXPORT_SYMBOL_GPL(ssd1306_draw_char);

/**
 * ssd1306_draw_string() - Vẽ chuỗi ASCII tại (x, y)
 *
 * Tự động dừng khi hết chiều ngang màn hình.
 * Không tự ngắt dòng (module monitor tự quản lý layout).
 */
void ssd1306_draw_string(int x, int y, const char *str)
{
    int cur_x = x;

    if (!str)
        return;

    while (*str && cur_x + FONT5X7_CHAR_WIDTH <= SSD1306_WIDTH) {
        ssd1306_draw_char(cur_x, y, *str);
        cur_x += FONT5X7_ADVANCE;
        str++;
    }
}
EXPORT_SYMBOL_GPL(ssd1306_draw_string);

/**
 * ssd1306_flush() - Ghi framebuffer xuống SSD1306 qua I2C
 *
 * QUY TRÌNH:
 * 1. Set addressing mode = horizontal (nếu chưa set)
 * 2. Set column address 0..127
 * 3. Set page address 0..7
 * 4. Gửi toàn bộ 1024 bytes framebuffer
 *
 * I2C transfer sẽ block cho đến khi hoàn tất.
 * PHẢI gọi từ context có thể sleep.
 *
 * Return: 0 nếu OK, errno nếu lỗi
 */
int ssd1306_flush(void)
{
    int ret;
    struct i2c_client *client;

    if (!g_dev || !g_dev->is_ready)
        return -ENODEV;

    mutex_lock(&g_dev->lock);
    client = g_dev->client;

    /* Set column address: 0 đến 127 */
    ret = ssd1306_write_cmd(client, SSD1306_CMD_SET_COL_ADDR);
    if (ret) goto out;
    ret = ssd1306_write_cmd(client, 0);    /* start = 0 */
    if (ret) goto out;
    ret = ssd1306_write_cmd(client, SSD1306_WIDTH - 1); /* end = 127 */
    if (ret) goto out;

    /* Set page address: 0 đến 7 */
    ret = ssd1306_write_cmd(client, SSD1306_CMD_SET_PAGE_ADDR);
    if (ret) goto out;
    ret = ssd1306_write_cmd(client, 0);    /* start page = 0 */
    if (ret) goto out;
    ret = ssd1306_write_cmd(client, SSD1306_PAGES - 1); /* end page = 7 */
    if (ret) goto out;

    /* Gửi toàn bộ framebuffer 1024 bytes */
    ret = ssd1306_write_data_bulk(client, g_dev->fb, SSD1306_BUF_SIZE);

out:
    mutex_unlock(&g_dev->lock);
    if (ret)
        dev_warn(&client->dev, "ssd1306_flush failed: %d\n", ret);
    return ret;
}
EXPORT_SYMBOL_GPL(ssd1306_flush);

/**
 * ssd1306_is_ready() - Kiểm tra driver đã sẵn sàng chưa
 */
bool ssd1306_is_ready(void)
{
    return (g_dev != NULL && g_dev->is_ready);
}
EXPORT_SYMBOL_GPL(ssd1306_is_ready);

/* =========================================================
 * I2C DRIVER: PROBE / REMOVE
 * ========================================================= */

/**
 * ssd1306_probe() - Kernel gọi khi phát hiện thiết bị SSD1306
 *
 * Đây là hàm quan trọng nhất của driver.
 * Được gọi bởi I2C subsystem khi:
 *   - Module load và có device matching trong Device Tree
 *   - Hoặc khi user tạo i2c device thủ công
 *
 * Nhiệm vụ:
 *   1. Allocate private data (ssd1306_dev)
 *   2. Lưu trỏ về i2c_client
 *   3. Khởi tạo mutex, framebuffer
 *   4. Gửi chuỗi lệnh init phần cứng
 *   5. Set is_ready = true
 *   6. Lưu g_dev để các hàm exported dùng
 *
 * @client: I2C client được kernel cấp (đã có addr, adapter)
 * Return:  0 nếu OK, errno nếu lỗi
 *
 * LƯU Ý KERNEL 6.3+: Tham số 'id' đã bị xóa khỏi probe().
 * Kernel 6.12 bắt buộc dùng signature mới (chỉ 1 tham số).
 */
static int ssd1306_probe(struct i2c_client *client)
{
    struct ssd1306_dev *dev;
    int ret;

    dev_info(&client->dev, "SSD1306 probe: addr=0x%02x\n", client->addr);

    /* Kiểm tra I2C adapter có hỗ trợ không */
    if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C)) {
        dev_err(&client->dev, "I2C adapter does not support I2C_FUNC_I2C\n");
        return -ENODEV;
    }

    /* Allocate private data - devm_kzalloc tự giải phóng khi device detach */
    dev = devm_kzalloc(&client->dev, sizeof(*dev), GFP_KERNEL);
    if (!dev)
        return -ENOMEM;

    /* Khởi tạo struct */
    dev->client = client;
    dev->width  = SSD1306_WIDTH;
    dev->height = SSD1306_HEIGHT;
    mutex_init(&dev->lock);
    memset(dev->fb, 0, SSD1306_BUF_SIZE);
    dev->is_ready = false;

    /* Lưu private data vào i2c_client để probe/remove dùng */
    i2c_set_clientdata(client, dev);

    /* Khởi tạo phần cứng SSD1306 */
    ret = ssd1306_hw_init(client);
    if (ret) {
        dev_err(&client->dev, "Hardware init failed: %d\n", ret);
        return ret;
    }

    /* Màn hình đã init - hiện thông báo chào */
    memset(dev->fb, 0, SSD1306_BUF_SIZE);

    /* Đặt global pointer TRƯỚC khi gọi API vì API check g_dev */
    g_dev = dev;
    dev->is_ready = true;

    /* Hiển thị thông báo boot */
    ssd1306_draw_string(0, 0,  "RPI4 KSMON");
    ssd1306_draw_string(0, 10, "Kernel v6.x");
    ssd1306_draw_string(0, 20, "Loading...");
    ssd1306_flush();

    dev_info(&client->dev, "SSD1306 probe OK, 128x64 OLED ready\n");
    return 0;
}

/**
 * ssd1306_remove() - Kernel gọi khi driver bị unload hoặc device detach
 *
 * Nhiệm vụ:
 *   1. Xóa màn hình
 *   2. Tắt màn hình
 *   3. Xóa g_dev để báo hiệu driver đã không còn
 *   4. Cleanup mutex
 *
 * Resources được allocate bằng devm_* sẽ tự giải phóng.
 */
static void ssd1306_remove(struct i2c_client *client)
{
    struct ssd1306_dev *dev = i2c_get_clientdata(client);

    dev_info(&client->dev, "SSD1306 remove\n");

    if (dev && dev->is_ready) {
        /* Xóa màn hình */
        ssd1306_clear();
        ssd1306_flush();

        /* Tắt màn hình */
        ssd1306_write_cmd(client, SSD1306_CMD_DISPLAY_OFF);

        /* Đánh dấu không còn ready */
        dev->is_ready = false;
        g_dev = NULL;

        mutex_destroy(&dev->lock);
    }
}

/* =========================================================
 * DEVICE TREE VÀ I2C MATCHING TABLE
 * ========================================================= */

/*
 * of_device_id: Bảng "compatible" để kernel tự động match với Device Tree
 * Kernel sẽ tìm node có compatible = "hdh,ssd1306-custom" trong DTS
 * và gọi probe() của driver này.
 */
static const struct of_device_id ssd1306_of_match[] = {
    { .compatible = "hdh,ssd1306-custom" },
    { /* sentinel - phải có dòng này ở cuối */ }
};
MODULE_DEVICE_TABLE(of, ssd1306_of_match);

/*
 * i2c_device_id: Dùng cho legacy matching (không qua Device Tree)
 * Khi tạo device thủ công: echo "ssd1306 0x3c" > /sys/bus/i2c/devices/i2c-1/new_device
 */
static const struct i2c_device_id ssd1306_id_table[] = {
    { "ssd1306-custom", 0 },
    { /* sentinel */ }
};
MODULE_DEVICE_TABLE(i2c, ssd1306_id_table);

/*
 * i2c_driver: struct đăng ký driver với I2C subsystem
 * Kernel dùng .driver.of_match_table để matching với Device Tree
 */
static struct i2c_driver ssd1306_driver = {
    .driver = {
        .name           = "rpi4_ssd1306",
        .of_match_table = ssd1306_of_match,
        .owner          = THIS_MODULE,
    },
    .probe    = ssd1306_probe,
    .remove   = ssd1306_remove,
    .id_table = ssd1306_id_table,
};

/*
 * module_i2c_driver() - Macro tự động tạo module_init/module_exit
 * Đây là cách chuẩn hiện đại để đăng ký I2C driver.
 * Tương đương với:
 *   module_init(ssd1306_driver_init);
 *   module_exit(ssd1306_driver_exit);
 */
module_i2c_driver(ssd1306_driver);

/* =========================================================
 * MODULE METADATA
 * ========================================================= */
MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("Sinh vien HHD - RPi4 OS Course");
MODULE_DESCRIPTION("SSD1306 I2C OLED Driver (Educational) for Raspberry Pi 4");
MODULE_VERSION("1.0");
