/**
 * @file oled.c
 * @brief Driver para OLED SSD1306 0.42" (72x40 px) vía I2C
 *
 * El display 0.42" usa resolución 72x40 pero el controlador SSD1306
 * internamente es de 128x32; se accede al sub-panel con offset.
 *
 * I2C pins en XIAO ESP32-S3:
 *   SDA → GPIO5
 *   SCL → GPIO6
 */

#include "oled.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "OLED";

/* ── Configuración I2C ──────────────────────────────────────────────────── */
#define I2C_MASTER_PORT   I2C_NUM_0
#define I2C_SDA_GPIO      5
#define I2C_SCL_GPIO      6
#define I2C_FREQ_HZ       400000
#define OLED_I2C_ADDR     0x3C

/* ── Dimensiones panel 0.42" ────────────────────────────────────────────── */
#define OLED_WIDTH        72
#define OLED_HEIGHT       40
#define OLED_COL_OFFSET   28   // offset horizontal en el controlador 128px
#define OLED_PAGES        (OLED_HEIGHT / 8)  // 5 páginas

/* ── Frame buffer ───────────────────────────────────────────────────────── */
static uint8_t fb[OLED_PAGES][OLED_WIDTH];

/* ── Fuente 5x7 básica (ASCII 0x20–0x7F) ───────────────────────────────── */
// Solo incluimos los glifos necesarios para legibilidad mínima.
// En producción reemplazar por una fuente completa en flash.
static const uint8_t font5x7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    /* ... fuente completa omitida por brevedad, cargar desde SPIFFS en prod ... */
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x7C,0x12,0x11,0x12,0x7C}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
};

/* ── Helpers I2C ────────────────────────────────────────────────────────── */
static esp_err_t oled_send_cmd(uint8_t cmd)
{
    uint8_t buf[2] = {0x00, cmd};
    return i2c_master_write_to_device(I2C_MASTER_PORT, OLED_I2C_ADDR,
                                      buf, sizeof(buf), pdMS_TO_TICKS(10));
}

static esp_err_t oled_flush(void)
{
    for (int page = 0; page < OLED_PAGES; page++) {
        oled_send_cmd(0xB0 + page);
        oled_send_cmd(0x00 + (OLED_COL_OFFSET & 0x0F));
        oled_send_cmd(0x10 + ((OLED_COL_OFFSET >> 4) & 0x0F));

        uint8_t buf[OLED_WIDTH + 1];
        buf[0] = 0x40; // Co=0, D/C=1
        memcpy(buf + 1, fb[page], OLED_WIDTH);
        i2c_master_write_to_device(I2C_MASTER_PORT, OLED_I2C_ADDR,
                                   buf, sizeof(buf), pdMS_TO_TICKS(20));
    }
    return ESP_OK;
}

/* ── Dibujo de texto ────────────────────────────────────────────────────── */
static void fb_draw_char(int x, int page, char c)
{
    // Mapeo simplificado: A=0x41, B=0x42... 0-9 offset
    int idx = -1;
    if (c >= '0' && c <= '9') idx = 10 + (c - '0');
    else if (c >= 'A' && c <= 'F') idx = 20 + (c - 'A');

    if (idx < 0 || x + 5 > OLED_WIDTH || page >= OLED_PAGES) return;

    for (int col = 0; col < 5; col++) {
        fb[page][x + col] = font5x7[idx][col];
    }
}

static void fb_draw_string(int x, int page, const char *str)
{
    while (*str && x < OLED_WIDTH) {
        fb_draw_char(x, page, *str++);
        x += 6; // 5px glifo + 1px espacio
    }
}

static void fb_fill_rect(int x, int page, int w, int h_pages, uint8_t val)
{
    for (int p = page; p < page + h_pages && p < OLED_PAGES; p++)
        for (int col = x; col < x + w && col < OLED_WIDTH; col++)
            fb[p][col] = val;
}

/* ── API pública ────────────────────────────────────────────────────────── */
esp_err_t oled_init(void)
{
    i2c_config_t conf = {
        .mode             = I2C_MODE_MASTER,
        .sda_io_num       = I2C_SDA_GPIO,
        .scl_io_num       = I2C_SCL_GPIO,
        .sda_pullup_en    = GPIO_PULLUP_ENABLE,
        .scl_pullup_en    = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_FREQ_HZ,
    };
    ESP_ERROR_CHECK(i2c_param_config(I2C_MASTER_PORT, &conf));
    ESP_ERROR_CHECK(i2c_driver_install(I2C_MASTER_PORT, conf.mode, 0, 0, 0));

    /* Secuencia de inicialización SSD1306 */
    const uint8_t init_cmds[] = {
        0xAE,       // Display OFF
        0xD5,0x80,  // Clock divide
        0xA8,0x1F,  // Multiplex 32 (panel 40px usa 32 activos)
        0xD3,0x00,  // Display offset 0
        0x40,       // Start line 0
        0x8D,0x14,  // Charge pump ON
        0x20,0x00,  // Horizontal addressing
        0xA1,       // Segment remap
        0xC8,       // COM scan direction
        0xDA,0x02,  // COM pins
        0x81,0xCF,  // Contrast
        0xD9,0xF1,  // Pre-charge
        0xDB,0x40,  // VCOMH
        0xA4,       // Resume RAM
        0xA6,       // Normal display (no invert)
        0xAF,       // Display ON
    };
    for (size_t i = 0; i < sizeof(init_cmds); i++) {
        esp_err_t err = oled_send_cmd(init_cmds[i]);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Error init cmd 0x%02X", init_cmds[i]);
            return err;
        }
    }
    memset(fb, 0, sizeof(fb));
    oled_flush();
    ESP_LOGI(TAG, "OLED 0.42\" inicializado OK");
    return ESP_OK;
}

void oled_clear(void)
{
    memset(fb, 0, sizeof(fb));
    oled_flush();
}

void oled_show_splash(void)
{
    memset(fb, 0, sizeof(fb));
    fb_draw_string(4, 1, "PEN");
    fb_draw_string(0, 2, "VISION");
    oled_flush();
}

void oled_show_ready(void)
{
    memset(fb, 0, sizeof(fb));
    fb_draw_string(6, 2, "READY");
    oled_flush();
}

void oled_show_status(const char *msg)
{
    memset(fb, 0, sizeof(fb));
    fb_draw_string(0, 2, msg);
    oled_flush();
}

/* Animación de 3 puntos rotatorios */
void oled_show_processing(void)
{
    static uint8_t frame = 0;
    const char *anim[] = {"...   ", " ...  ", "  ... "};
    memset(fb, 0, sizeof(fb));
    fb_draw_string(0, 1, "PROC");
    fb_draw_string(0, 3, anim[frame % 3]);
    frame++;
    oled_flush();
}

void oled_show_answer(const char *answer)
{
    memset(fb, 0, sizeof(fb));
    /* Respuesta grande centrada */
    int len = strlen(answer);
    int x = (OLED_WIDTH - len * 6) / 2;
    if (x < 0) x = 0;
    fb_draw_string(x, 1, answer);
    /* Línea decorativa */
    fb_fill_rect(0, 3, OLED_WIDTH, 1, 0x01);
    oled_flush();
}
