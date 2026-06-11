#pragma once
#include "esp_err.h"

esp_err_t oled_init(void);
void oled_show_splash(void);
void oled_show_ready(void);
void oled_show_status(const char *msg);
void oled_show_processing(void);
void oled_show_answer(const char *answer);
void oled_clear(void);
