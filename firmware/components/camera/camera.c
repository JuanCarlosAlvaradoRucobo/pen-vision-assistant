/**
 * @file camera.c
 * @brief OV2640 driver wrapper para XIAO ESP32-S3 Sense
 *
 * Pinout según esquemático oficial de Seeed Studio XIAO ESP32-S3 Sense.
 * Resolución: 320x240 JPEG — balance entre calidad de OCR y tamaño de payload.
 */

#include "camera.h"
#include "esp_camera.h"
#include "esp_log.h"

static const char *TAG = "CAMERA";

/* ── Pin mapping XIAO ESP32-S3 Sense ───────────────────────────────────── */
#define CAM_PIN_PWDN    -1
#define CAM_PIN_RESET   -1
#define CAM_PIN_XCLK    10
#define CAM_PIN_SIOD    40   // SDA
#define CAM_PIN_SIOC    39   // SCL
#define CAM_PIN_D7      48
#define CAM_PIN_D6      11
#define CAM_PIN_D5      12
#define CAM_PIN_D4      14
#define CAM_PIN_D3      16
#define CAM_PIN_D2      18
#define CAM_PIN_D1      17
#define CAM_PIN_D0      15
#define CAM_PIN_VSYNC   38
#define CAM_PIN_HREF    47
#define CAM_PIN_PCLK    13

esp_err_t camera_init(void)
{
    camera_config_t config = {
        .pin_pwdn     = CAM_PIN_PWDN,
        .pin_reset    = CAM_PIN_RESET,
        .pin_xclk     = CAM_PIN_XCLK,
        .pin_sccb_sda = CAM_PIN_SIOD,
        .pin_sccb_scl = CAM_PIN_SIOC,
        .pin_d7 = CAM_PIN_D7, .pin_d6 = CAM_PIN_D6,
        .pin_d5 = CAM_PIN_D5, .pin_d4 = CAM_PIN_D4,
        .pin_d3 = CAM_PIN_D3, .pin_d2 = CAM_PIN_D2,
        .pin_d1 = CAM_PIN_D1, .pin_d0 = CAM_PIN_D0,
        .pin_vsync = CAM_PIN_VSYNC,
        .pin_href  = CAM_PIN_HREF,
        .pin_pclk  = CAM_PIN_PCLK,

        .xclk_freq_hz = 20000000,
        .ledc_timer   = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,

        .pixel_format = PIXFORMAT_JPEG,
        .frame_size   = FRAMESIZE_QVGA,   // 320x240
        .jpeg_quality = 12,               // 0=mejor, 63=peor — 12 es suficiente para OCR
        .fb_count     = 2,                // doble buffer en PSRAM
        .fb_location  = CAMERA_FB_IN_PSRAM,
        .grab_mode    = CAMERA_GRAB_WHEN_EMPTY,
    };

    esp_err_t err = esp_camera_init(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Fallo al inicializar cámara: 0x%x", err);
        return err;
    }

    /* Ajustes de sensor para texto en papel (alto contraste) */
    sensor_t *s = esp_camera_sensor_get();
    s->set_brightness(s, 1);
    s->set_contrast(s, 2);
    s->set_saturation(s, -1);
    s->set_sharpness(s, 2);
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_aec2(s, 1);

    ESP_LOGI(TAG, "Cámara OV2640 inicializada OK");
    return ESP_OK;
}

esp_err_t camera_capture(camera_frame_t *frame)
{
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
        ESP_LOGE(TAG, "No se pudo obtener frame buffer");
        return ESP_FAIL;
    }

    /* Copiar a heap propio para liberar el fb inmediatamente */
    frame->buf = malloc(fb->len);
    if (!frame->buf) {
        esp_camera_fb_return(fb);
        return ESP_ERR_NO_MEM;
    }
    frame->len = fb->len;
    memcpy(frame->buf, fb->buf, fb->len);
    esp_camera_fb_return(fb);

    return ESP_OK;
}

void camera_frame_free(camera_frame_t *frame)
{
    if (frame && frame->buf) {
        free(frame->buf);
        frame->buf = NULL;
        frame->len = 0;
    }
}
