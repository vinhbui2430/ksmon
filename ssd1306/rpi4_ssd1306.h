/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * rpi4_ssd1306.h - Kernel I2C driver cho OLED SSD1306 128x64
 *
 * Đây là driver giáo dục tối giản, không thay thế driver DRM/FB chính thức.
 * Mục đích: minh họa cách viết I2C client driver trong Linux kernel.
 *
 * Tác giả: Sinh viên HĐH - Raspberry Pi 4 Model B
 */

#ifndef _RPI4_SSD1306_H
#define _RPI4_SSD1306_H

#include <linux/types.h>
#include <linux/mutex.h>
#include <linux/i2c.h>

/* =========================================================
 * THÔNG SỐ PHẦN CỨNG SSD1306
 * ========================================================= */
#define SSD1306_WIDTH           128     /* Số pixel theo chiều ngang */
#define SSD1306_HEIGHT          64      /* Số pixel theo chiều dọc */
#define SSD1306_PAGES           8       /* 64 / 8 = 8 trang bộ nhớ */
#define SSD1306_BUF_SIZE        (SSD1306_WIDTH * SSD1306_PAGES) /* 1024 bytes */

/* Địa chỉ I2C mặc định của SSD1306 (thường là 0x3C hoặc 0x3D) */
#define SSD1306_I2C_ADDR        0x3C

/* =========================================================
 * SSD1306 COMMAND BYTES
 * (Tham khảo datasheet SSD1306 mục 9.1.2 và 10.1)
 * ========================================================= */

/* Control byte: phân biệt command hay data gửi qua I2C */
#define SSD1306_CTRL_CMD        0x00    /* Byte tiếp theo là command */
#define SSD1306_CTRL_DATA       0x40    /* Byte tiếp theo là data */

/* Các lệnh cơ bản */
#define SSD1306_CMD_DISPLAY_OFF         0xAE
#define SSD1306_CMD_DISPLAY_ON          0xAF
#define SSD1306_CMD_SET_CONTRAST        0x81
#define SSD1306_CMD_ENTIRE_DISPLAY_ON   0xA4  /* Output theo GDDRAM */
#define SSD1306_CMD_NORMAL_DISPLAY      0xA6  /* 1 = pixel sáng */
#define SSD1306_CMD_INVERT_DISPLAY      0xA7  /* 0 = pixel sáng */

/* Addressing mode */
#define SSD1306_CMD_MEM_ADDR_MODE       0x20
#define SSD1306_ADDR_MODE_HORIZONTAL    0x00  /* Tự động wrap qua cột và trang */
#define SSD1306_ADDR_MODE_VERTICAL      0x01
#define SSD1306_ADDR_MODE_PAGE          0x02

/* Set column address range (dùng trong horizontal/vertical mode) */
#define SSD1306_CMD_SET_COL_ADDR        0x21  /* Theo sau: start_col, end_col */
/* Set page address range */
#define SSD1306_CMD_SET_PAGE_ADDR       0x22  /* Theo sau: start_page, end_page */

/* Hardware config */
#define SSD1306_CMD_SET_MUX_RATIO       0xA8  /* Theo sau: 63 (cho 64 rows) */
#define SSD1306_CMD_SET_DISPLAY_OFFSET  0xD3  /* Theo sau: 0x00 */
#define SSD1306_CMD_SET_START_LINE      0x40  /* Display start line = 0 */
#define SSD1306_CMD_SEG_REMAP_NORMAL    0xA0
#define SSD1306_CMD_SEG_REMAP_FLIP      0xA1
#define SSD1306_CMD_COM_SCAN_NORMAL     0xC0
#define SSD1306_CMD_COM_SCAN_FLIP       0xC8
#define SSD1306_CMD_SET_COM_PINS        0xDA  /* Theo sau: 0x12 cho 128x64 */
#define SSD1306_CMD_SET_OSC_FREQ        0xD5  /* Theo sau: 0x80 */
#define SSD1306_CMD_SET_PRECHARGE       0xD9  /* Theo sau: 0xF1 */
#define SSD1306_CMD_SET_VCOM_DESELECT   0xDB  /* Theo sau: 0x40 */
#define SSD1306_CMD_CHARGE_PUMP         0x8D  /* Theo sau: 0x14 bật charge pump */

/* =========================================================
 * CẤU TRÚC DỮ LIỆU CHÍNH
 * ========================================================= */

/**
 * struct ssd1306_dev - Private data của SSD1306 driver
 *
 * Mỗi instance SSD1306 được gắn với một i2c_client.
 * Struct này lưu trữ toàn bộ trạng thái của thiết bị.
 *
 * @client:   Con trỏ tới i2c_client (kernel quản lý)
 * @lock:     Mutex bảo vệ framebuffer và I2C access
 *            Dùng mutex (không phải spinlock) vì I2C transfer có thể sleep
 * @fb:       Framebuffer 1-bit, 1024 bytes
 *            Bố cục: fb[page * 128 + col], mỗi byte = 8 pixel dọc
 * @width:    Chiều rộng màn hình (128)
 * @height:   Chiều cao màn hình (64)
 * @is_ready: Flag: thiết bị đã init thành công chưa
 */
struct ssd1306_dev {
    struct i2c_client   *client;
    struct mutex         lock;
    u8                   fb[SSD1306_BUF_SIZE];
    u32                  width;
    u32                  height;
    bool                 is_ready;
};

/* =========================================================
 * EXPORTED API - Dùng EXPORT_SYMBOL_GPL để module ksmon có thể dùng
 * ========================================================= */

/**
 * ssd1306_clear() - Xóa toàn bộ framebuffer về 0
 *
 * Không flush xuống màn hình ngay. Gọi ssd1306_flush() sau.
 * Thread-safe: giữ mutex bên trong.
 */
void ssd1306_clear(void);

/**
 * ssd1306_draw_pixel() - Vẽ một pixel tại tọa độ (x, y)
 *
 * @x:    Tọa độ cột (0..127)
 * @y:    Tọa độ hàng (0..63)
 * @on:   true = sáng, false = tắt
 *
 * Công thức:
 *   page  = y / 8
 *   index = page * 128 + x
 *   bit   = y % 8
 *   fb[index] |= (1 << bit)   // bật pixel
 *   fb[index] &= ~(1 << bit)  // tắt pixel
 */
void ssd1306_draw_pixel(int x, int y, bool on);

/**
 * ssd1306_draw_char() - Vẽ một ký tự ASCII tại vị trí (x, y)
 *
 * @x:   Tọa độ cột pixel bắt đầu
 * @y:   Tọa độ hàng pixel bắt đầu
 * @c:   Ký tự ASCII (32..127)
 *
 * Font 5x7: mỗi ký tự rộng 5 pixel, cao 7 pixel.
 * Ký tự không hỗ trợ sẽ bỏ qua.
 */
void ssd1306_draw_char(int x, int y, char c);

/**
 * ssd1306_draw_string() - Vẽ chuỗi ký tự ASCII tại (x, y)
 *
 * @x:    Tọa độ cột bắt đầu
 * @y:    Tọa độ hàng bắt đầu
 * @str:  Chuỗi ký tự ASCII null-terminated
 *
 * Tự động ngắt dòng nếu vượt ra ngoài màn hình (x > 128).
 */
void ssd1306_draw_string(int x, int y, const char *str);

/**
 * ssd1306_flush() - Ghi toàn bộ framebuffer xuống SSD1306 qua I2C
 *
 * ĐÂY LÀ HÀM DUY NHẤT GỌI I2C TRANSFER.
 * Phải chạy trong context có thể sleep (workqueue, kthread).
 * TUYỆT ĐỐI KHÔNG GỌI TRONG INTERRUPT HANDLER hay TRACEPOINT HANDLER.
 *
 * Quy trình:
 *   1. Set horizontal addressing mode
 *   2. Set column address 0..127
 *   3. Set page address 0..7
 *   4. Gửi toàn bộ 1024 bytes framebuffer qua I2C
 *
 * Return: 0 nếu thành công, errno nếu lỗi I2C
 */
int ssd1306_flush(void);

/**
 * ssd1306_is_ready() - Kiểm tra driver đã init thành công chưa
 *
 * Return: true nếu ready, false nếu chưa probe hoặc đã remove
 */
bool ssd1306_is_ready(void);

#endif /* _RPI4_SSD1306_H */
