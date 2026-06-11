/**
 * @file openai_client.c
 * @brief Cliente HTTPS para OpenAI GPT-4o Vision API
 *
 * Flujo:
 *   1. Codifica la imagen JPEG en Base64
 *   2. Construye el JSON con el mensaje y la imagen embebida
 *   3. POST a https://api.openai.com/v1/chat/completions
 *   4. Parsea la respuesta JSON y extrae el contenido del mensaje
 *
 * El prompt está optimizado para extraer únicamente la respuesta
 * correcta (A/B/C/D o número) sin texto adicional.
 */

#include "openai_client.h"
#include "wifi_manager.h"
#include "esp_http_client.h"
#include "esp_tls.h"
#include "esp_log.h"
#include "cJSON.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "OPENAI";

#define OPENAI_URL      "https://api.openai.com/v1/chat/completions"
#define MODEL           "gpt-4o"
#define MAX_TOKENS      16
#define RESPONSE_BUF    2048

/* Tabla Base64 */
static const char b64_table[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *base64_encode(const uint8_t *data, size_t len, size_t *out_len)
{
    size_t encoded_len = 4 * ((len + 2) / 3);
    char *out = malloc(encoded_len + 1);
    if (!out) return NULL;

    size_t i = 0, j = 0;
    while (i < len) {
        uint32_t octet_a = i < len ? data[i++] : 0;
        uint32_t octet_b = i < len ? data[i++] : 0;
        uint32_t octet_c = i < len ? data[i++] : 0;
        uint32_t triple = (octet_a << 16) | (octet_b << 8) | octet_c;

        out[j++] = b64_table[(triple >> 18) & 0x3F];
        out[j++] = b64_table[(triple >> 12) & 0x3F];
        out[j++] = b64_table[(triple >>  6) & 0x3F];
        out[j++] = b64_table[(triple      ) & 0x3F];
    }
    /* Padding */
    if (len % 3 == 1) { out[j-1] = '='; out[j-2] = '='; }
    if (len % 3 == 2) { out[j-1] = '='; }
    out[j] = '\0';
    if (out_len) *out_len = j;
    return out;
}

/* ── Buffer acumulador para la respuesta HTTP ───────────────────────────── */
typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
} response_buf_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    response_buf_t *rb = (response_buf_t *)evt->user_data;

    if (evt->event_id == HTTP_EVENT_ON_DATA) {
        if (rb->len + evt->data_len >= rb->cap) {
            ESP_LOGW(TAG, "Response buffer overflow");
            return ESP_OK;
        }
        memcpy(rb->buf + rb->len, evt->data, evt->data_len);
        rb->len += evt->data_len;
        rb->buf[rb->len] = '\0';
    }
    return ESP_OK;
}

/* ── Parsear respuesta de OpenAI ────────────────────────────────────────── */
static esp_err_t parse_openai_response(const char *json_str,
                                       char *out, size_t out_len)
{
    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        ESP_LOGE(TAG, "JSON inválido");
        return ESP_FAIL;
    }

    esp_err_t ret = ESP_FAIL;
    cJSON *choices = cJSON_GetObjectItem(root, "choices");
    if (cJSON_IsArray(choices) && cJSON_GetArraySize(choices) > 0) {
        cJSON *first   = cJSON_GetArrayItem(choices, 0);
        cJSON *message = cJSON_GetObjectItem(first, "message");
        cJSON *content = cJSON_GetObjectItem(message, "content");
        if (cJSON_IsString(content)) {
            /* Extraer solo el primer token no-espacio de la respuesta */
            const char *raw = content->valuestring;
            while (*raw == ' ' || *raw == '\n') raw++;
            size_t i = 0;
            while (*raw && *raw != ' ' && *raw != '\n' && i < out_len - 1) {
                out[i++] = *raw++;
            }
            out[i] = '\0';
            ESP_LOGI(TAG, "Respuesta extraída: '%s'", out);
            ret = ESP_OK;
        }
    }

    /* Manejar error de API */
    if (ret != ESP_OK) {
        cJSON *error = cJSON_GetObjectItem(root, "error");
        if (error) {
            cJSON *msg = cJSON_GetObjectItem(error, "message");
            ESP_LOGE(TAG, "API error: %s",
                     cJSON_IsString(msg) ? msg->valuestring : "desconocido");
        }
    }

    cJSON_Delete(root);
    return ret;
}

/* ── API pública ────────────────────────────────────────────────────────── */
esp_err_t openai_ask_vision(const uint8_t *jpeg_buf, size_t jpeg_len,
                            char *out_answer, size_t out_len)
{
    const char *api_key = wifi_manager_get_api_key();
    if (!api_key || api_key[0] == '\0') {
        ESP_LOGE(TAG, "API key no configurada");
        return ESP_ERR_INVALID_STATE;
    }

    /* 1. Codificar imagen en Base64 */
    size_t b64_len = 0;
    char *b64 = base64_encode(jpeg_buf, jpeg_len, &b64_len);
    if (!b64) return ESP_ERR_NO_MEM;
    ESP_LOGI(TAG, "Imagen codificada: %zu bytes → %zu B64", jpeg_len, b64_len);

    /* 2. Construir JSON con cJSON */
    cJSON *root    = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "model", MODEL);
    cJSON_AddNumberToObject(root, "max_tokens", MAX_TOKENS);

    cJSON *messages = cJSON_AddArrayToObject(root, "messages");
    cJSON *msg      = cJSON_CreateObject();
    cJSON_AddStringToObject(msg, "role", "user");

    cJSON *content  = cJSON_AddArrayToObject(msg, "content");

    /* Parte texto — prompt */
    cJSON *text_part = cJSON_CreateObject();
    cJSON_AddStringToObject(text_part, "type", "text");
    cJSON_AddStringToObject(text_part, "text",
        "Eres un asistente de examen. Observa la pregunta de opción múltiple "
        "en la imagen y responde ÚNICAMENTE con la letra correcta (A, B, C o D) "
        "o el número si es pregunta numérica. Sin explicación. Solo la respuesta.");
    cJSON_AddItemToArray(content, text_part);

    /* Parte imagen */
    cJSON *img_part = cJSON_CreateObject();
    cJSON_AddStringToObject(img_part, "type", "image_url");
    cJSON *img_url  = cJSON_CreateObject();

    /* Construir data URL: "data:image/jpeg;base64,<b64>" */
    size_t url_len = b64_len + 32;
    char *data_url = malloc(url_len);
    if (!data_url) {
        free(b64); cJSON_Delete(root);
        return ESP_ERR_NO_MEM;
    }
    snprintf(data_url, url_len, "data:image/jpeg;base64,%s", b64);
    free(b64);

    cJSON_AddStringToObject(img_url, "url", data_url);
    cJSON_AddStringToObject(img_url, "detail", "low"); // "low" = 85 tokens, suficiente para texto
    cJSON_AddItemToObject(img_part, "image_url", img_url);
    cJSON_AddItemToArray(content, img_part);
    free(data_url);

    cJSON_AddItemToArray(messages, msg);

    char *body = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!body) return ESP_ERR_NO_MEM;

    /* 3. Configurar cliente HTTPS */
    char *resp_buf = calloc(1, RESPONSE_BUF);
    if (!resp_buf) { free(body); return ESP_ERR_NO_MEM; }

    response_buf_t rb = { .buf = resp_buf, .len = 0, .cap = RESPONSE_BUF - 1 };

    char auth_header[160];
    snprintf(auth_header, sizeof(auth_header), "Bearer %s", api_key);

    esp_http_client_config_t http_cfg = {
        .url              = OPENAI_URL,
        .method           = HTTP_METHOD_POST,
        .event_handler    = http_event_handler,
        .user_data        = &rb,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms       = 15000,
        .buffer_size_tx   = 4096,
    };

    esp_http_client_handle_t client = esp_http_client_init(&http_cfg);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_header(client, "Authorization", auth_header);
    esp_http_client_set_post_field(client, body, strlen(body));

    /* 4. Ejecutar request */
    esp_err_t err = esp_http_client_perform(client);
    free(body);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "HTTP error: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        free(resp_buf);
        return err;
    }

    int status = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "HTTP status: %d, bytes: %zu", status, rb.len);
    esp_http_client_cleanup(client);

    if (status != 200) {
        ESP_LOGE(TAG, "API respondió %d: %s", status, resp_buf);
        free(resp_buf);
        return ESP_FAIL;
    }

    /* 5. Parsear y extraer respuesta */
    err = parse_openai_response(resp_buf, out_answer, out_len);
    free(resp_buf);
    return err;
}
