#pragma once
#include "esp_err.h"

/**
 * Inicializa WiFi. Si hay credenciales en NVS → conecta directamente.
 * Si no → levanta un AP "PenVision-Setup" con portal web en 192.168.4.1
 * donde el usuario ingresa SSID, password y API key de OpenAI.
 */
esp_err_t wifi_manager_init(void);

/**
 * Bloquea hasta que WiFi esté conectado o el portal haya guardado credenciales.
 * Timeout: 60 segundos. Retorna ESP_ERR_TIMEOUT si no conecta.
 */
esp_err_t wifi_manager_wait_connected(void);

/** Retorna la API key de OpenAI guardada en NVS */
const char *wifi_manager_get_api_key(void);

/** Borra credenciales guardadas (útil para reset de fábrica) */
void wifi_manager_reset(void);
