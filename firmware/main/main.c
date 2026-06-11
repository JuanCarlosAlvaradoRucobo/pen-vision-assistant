/**
 * @file main.c
 * @brief Pen Vision Assistant — Entry Point
 *
 * Flow:
 *  1. Boot → show splash on OLED
 *  2. WiFiManager: si no hay credenciales → portal web para configurar
 *  3. Loop: espera pulsación del botón → captura imagen → envía a GPT-4V
 *           → muestra respuesta en OLED 3 segundos
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "camera.h"
#include "oled.h"
#include "wifi_manager.h"
#include "openai_client.h"

/* ── Pin definitions (XIAO ESP32-S3 Sense) ─────────────────────────────── */
#define BUTTON_GPIO         GPIO_NUM_1   // Botón lateral — ajustar según PCB
#define BUTTON_ACTIVE_LOW   1

/* ── Timing ─────────────────────────────────────────────────────────────── */
#define ANSWER_DISPLAY_MS   3000
#define DEBOUNCE_MS         50

static const char *TAG = "MAIN";

/* ── Button ISR → Queue ─────────────────────────────────────────────────── */
static QueueHandle_t button_queue;

static void IRAM_ATTR button_isr_handler(void *arg)
{
    uint32_t gpio_num = (uint32_t)arg;
    xQueueSendFromISR(button_queue, &gpio_num, NULL);
}

static void button_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = BUTTON_ACTIVE_LOW ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE,
        .pull_down_en = BUTTON_ACTIVE_LOW ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE,
        .intr_type    = BUTTON_ACTIVE_LOW ? GPIO_INTR_NEGEDGE : GPIO_INTR_POSEDGE,
    };
    gpio_config(&cfg);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, (void *)BUTTON_GPIO);
}

/* ── Main task ──────────────────────────────────────────────────────────── */
static void pen_vision_task(void *pvParameters)
{
    uint32_t io_num;

    while (1) {
        /* Espera pulsación del botón */
        if (xQueueReceive(button_queue, &io_num, portMAX_DELAY)) {

            /* Debounce */
            vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));
            if (gpio_get_level(BUTTON_GPIO) != (BUTTON_ACTIVE_LOW ? 0 : 1)) {
                continue;
            }

            ESP_LOGI(TAG, "Botón presionado — iniciando captura");

            /* 1. Indicador de captura */
            oled_show_status("Capturando...");

            /* 2. Capturar frame JPEG */
            camera_frame_t frame = {0};
            esp_err_t err = camera_capture(&frame);
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Error en captura: %s", esp_err_to_name(err));
                oled_show_status("Error camara");
                vTaskDelay(pdMS_TO_TICKS(2000));
                oled_show_ready();
                continue;
            }
            ESP_LOGI(TAG, "Frame capturado: %zu bytes", frame.len);

            /* 3. Indicador de procesamiento */
            oled_show_processing();

            /* 4. Enviar a OpenAI GPT-4 Vision */
            char answer[32] = {0};
            err = openai_ask_vision(frame.buf, frame.len, answer, sizeof(answer));
            camera_frame_free(&frame);

            if (err != ESP_OK) {
                ESP_LOGE(TAG, "Error en API: %s", esp_err_to_name(err));
                oled_show_status("Error API");
                vTaskDelay(pdMS_TO_TICKS(2000));
                oled_show_ready();
                continue;
            }

            /* 5. Mostrar respuesta 3 segundos */
            ESP_LOGI(TAG, "Respuesta: %s", answer);
            oled_show_answer(answer);
            vTaskDelay(pdMS_TO_TICKS(ANSWER_DISPLAY_MS));

            /* 6. Volver a estado listo */
            oled_show_ready();
        }
    }
}

/* ── app_main ───────────────────────────────────────────────────────────── */
void app_main(void)
{
    /* NVS — almacena credenciales WiFi y API key */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* OLED — splash de inicio */
    ESP_ERROR_CHECK(oled_init());
    oled_show_splash();
    vTaskDelay(pdMS_TO_TICKS(1500));

    /* Cámara */
    ESP_ERROR_CHECK(camera_init());

    /* WiFi Manager — abre portal si no hay credenciales guardadas */
    oled_show_status("Conectando WiFi");
    ESP_ERROR_CHECK(wifi_manager_init());
    wifi_manager_wait_connected(); // bloquea hasta conectar o portal timeout

    oled_show_status("WiFi OK");
    vTaskDelay(pdMS_TO_TICKS(800));

    /* Botón */
    button_queue = xQueueCreate(5, sizeof(uint32_t));
    button_init();

    /* Estado listo */
    oled_show_ready();
    ESP_LOGI(TAG, "Sistema listo");

    /* Tarea principal */
    xTaskCreate(pen_vision_task, "pen_vision", 8192, NULL, 5, NULL);
}
