#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint8_t *buf;
    size_t   len;
} camera_frame_t;

esp_err_t camera_init(void);
esp_err_t camera_capture(camera_frame_t *frame);
void      camera_frame_free(camera_frame_t *frame);
