#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"

/**
 * @brief Envía una imagen JPEG a GPT-4 Vision y obtiene la respuesta.
 *
 * La imagen se codifica en Base64, se envía como mensaje con rol "user"
 * incluyendo el prompt que pide extraer la respuesta correcta (A/B/C/D).
 *
 * @param jpeg_buf  Buffer con datos JPEG
 * @param jpeg_len  Tamaño del buffer
 * @param out_answer Buffer de salida con la respuesta (ej: "A", "B", "42")
 * @param out_len    Tamaño del buffer de salida
 * @return ESP_OK si la llamada fue exitosa
 */
esp_err_t openai_ask_vision(const uint8_t *jpeg_buf, size_t jpeg_len,
                            char *out_answer, size_t out_len);
