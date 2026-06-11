/**
 * @file wifi_manager.c
 * @brief WiFi Manager con portal de configuración vía AP
 *
 * Primera vez (sin credenciales):
 *   1. Levanta AP  "PenVision-Setup" (sin password)
 *   2. Sirve página HTML en 192.168.4.1 para ingresar:
 *      - SSID de la red destino
 *      - Password de la red
 *      - OpenAI API Key
 *   3. Guarda todo en NVS, reinicia en modo STA y conecta.
 *
 * Siguientes boots:
 *   1. Lee credenciales de NVS
 *   2. Conecta directamente como STA
 */

#include "wifi_manager.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <string.h>
#include <stdlib.h>

static const char *TAG = "WIFI_MGR";

#define NVS_NAMESPACE       "wifi_mgr"
#define NVS_KEY_SSID        "ssid"
#define NVS_KEY_PASS        "pass"
#define NVS_KEY_APIKEY      "apikey"
#define AP_SSID             "PenVision-Setup"
#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1
#define CONNECT_TIMEOUT_S   60

static EventGroupHandle_t s_wifi_event_group;
static char s_api_key[128] = {0};
static int  s_retry_count  = 0;
#define MAX_RETRY 5

/* ── HTML del portal de configuración ──────────────────────────────────── */
static const char *PORTAL_HTML =
    "<!DOCTYPE html><html><head>"
    "<meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>PenVision Setup</title>"
    "<style>"
    "body{font-family:sans-serif;max-width:360px;margin:40px auto;padding:0 16px;background:#111;color:#eee}"
    "h2{color:#4af;text-align:center}input{width:100%;padding:8px;margin:8px 0;background:#222;color:#eee;"
    "border:1px solid #444;border-radius:4px;box-sizing:border-box}"
    "button{width:100%;padding:10px;background:#4af;color:#000;border:none;border-radius:4px;"
    "font-size:1em;cursor:pointer;margin-top:8px}"
    ".note{font-size:.8em;color:#888}"
    "</style></head><body>"
    "<h2>🖊️ PenVision Setup</h2>"
    "<form action='/save' method='POST'>"
    "<label>Red WiFi (SSID)</label>"
    "<input type='text' name='ssid' placeholder='MiRedWiFi' required>"
    "<label>Contraseña WiFi</label>"
    "<input type='password' name='pass' placeholder='...'>"
    "<label>OpenAI API Key</label>"
    "<input type='text' name='apikey' placeholder='sk-...' required>"
    "<p class='note'>La clave se guarda localmente en el dispositivo.</p>"
    "<button type='submit'>Guardar y conectar</button>"
    "</form></body></html>";

static const char *SAVED_HTML =
    "<!DOCTYPE html><html><head><meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Guardado</title></head><body style='font-family:sans-serif;"
    "text-align:center;background:#111;color:#eee;padding:40px'>"
    "<h2 style='color:#4f4'>✓ Configuración guardada</h2>"
    "<p>El dispositivo se reiniciará y conectará a tu red.</p>"
    "</body></html>";

/* ── NVS helpers ────────────────────────────────────────────────────────── */
static esp_err_t nvs_read_str(const char *key, char *out, size_t len)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READONLY, &h);
    if (err != ESP_OK) return err;
    err = nvs_get_str(h, key, out, &len);
    nvs_close(h);
    return err;
}

static esp_err_t nvs_write_str(const char *key, const char *val)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    err = nvs_set_str(h, key, val);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

/* ── URL decode simple ──────────────────────────────────────────────────── */
static void url_decode(char *dst, const char *src, size_t maxlen)
{
    size_t i = 0;
    while (*src && i < maxlen - 1) {
        if (*src == '%' && src[1] && src[2]) {
            char hex[3] = {src[1], src[2], 0};
            dst[i++] = (char)strtol(hex, NULL, 16);
            src += 3;
        } else if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

static char *get_post_param(const char *body, const char *key, char *out, size_t maxlen)
{
    char search[64];
    snprintf(search, sizeof(search), "%s=", key);
    const char *p = strstr(body, search);
    if (!p) { out[0] = '\0'; return out; }
    p += strlen(search);
    const char *end = strchr(p, '&');
    size_t len = end ? (size_t)(end - p) : strlen(p);
    char raw[256] = {0};
    if (len >= sizeof(raw)) len = sizeof(raw) - 1;
    strncpy(raw, p, len);
    url_decode(out, raw, maxlen);
    return out;
}

/* ── HTTP handlers del portal ───────────────────────────────────────────── */
static esp_err_t handler_root(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, PORTAL_HTML, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t handler_save(httpd_req_t *req)
{
    char body[512] = {0};
    int received = httpd_req_recv(req, body, sizeof(body) - 1);
    if (received <= 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    body[received] = '\0';

    char ssid[64], pass[64], apikey[128];
    get_post_param(body, "ssid",   ssid,   sizeof(ssid));
    get_post_param(body, "pass",   pass,   sizeof(pass));
    get_post_param(body, "apikey", apikey, sizeof(apikey));

    ESP_LOGI(TAG, "Portal: guardando SSID='%s'", ssid);
    nvs_write_str(NVS_KEY_SSID,   ssid);
    nvs_write_str(NVS_KEY_PASS,   pass);
    nvs_write_str(NVS_KEY_APIKEY, apikey);

    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, SAVED_HTML, HTTPD_RESP_USE_STRLEN);

    /* Reiniciar tras 1.5 segundos para que el navegador reciba la respuesta */
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
    return ESP_OK;
}

static httpd_handle_t start_portal(void)
{
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = NULL;
    if (httpd_start(&server, &cfg) != ESP_OK) return NULL;

    httpd_uri_t uri_root = { .uri = "/",     .method = HTTP_GET,  .handler = handler_root };
    httpd_uri_t uri_save = { .uri = "/save", .method = HTTP_POST, .handler = handler_save };
    httpd_register_uri_handler(server, &uri_root);
    httpd_register_uri_handler(server, &uri_save);
    return server;
}

/* ── Event handlers WiFi ────────────────────────────────────────────────── */
static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_retry_count < MAX_RETRY) {
            esp_wifi_connect();
            s_retry_count++;
            ESP_LOGW(TAG, "Reintentando conexión (%d/%d)", s_retry_count, MAX_RETRY);
        } else {
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "IP: " IPSTR, IP2STR(&event->ip_info.ip));
        s_retry_count = 0;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/* ── API pública ────────────────────────────────────────────────────────── */
esp_err_t wifi_manager_init(void)
{
    s_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    /* Intentar leer credenciales de NVS */
    char ssid[64] = {0}, pass[64] = {0};
    bool has_creds = (nvs_read_str(NVS_KEY_SSID, ssid, sizeof(ssid)) == ESP_OK && ssid[0] != '\0');
    nvs_read_str(NVS_KEY_PASS, pass, sizeof(pass));
    nvs_read_str(NVS_KEY_APIKEY, s_api_key, sizeof(s_api_key));

    if (has_creds) {
        /* ── Modo STA: conectar con credenciales guardadas ── */
        ESP_LOGI(TAG, "Credenciales encontradas, conectando a '%s'", ssid);
        esp_netif_create_default_wifi_sta();

        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));

        esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                            wifi_event_handler, NULL, NULL);
        esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                            wifi_event_handler, NULL, NULL);

        wifi_config_t wifi_cfg = {0};
        strncpy((char *)wifi_cfg.sta.ssid,     ssid, sizeof(wifi_cfg.sta.ssid));
        strncpy((char *)wifi_cfg.sta.password, pass, sizeof(wifi_cfg.sta.password));
        wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());
        esp_wifi_connect();

    } else {
        /* ── Modo AP: levantar portal de configuración ── */
        ESP_LOGI(TAG, "Sin credenciales — levantando portal '%s'", AP_SSID);
        esp_netif_create_default_wifi_ap();

        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));

        wifi_config_t ap_cfg = {
            .ap = {
                .ssid            = AP_SSID,
                .ssid_len        = strlen(AP_SSID),
                .channel         = 1,
                .password        = "",
                .max_connection  = 2,
                .authmode        = WIFI_AUTH_OPEN,
            }
        };
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());

        start_portal();
        ESP_LOGI(TAG, "Portal en http://192.168.4.1");
    }

    return ESP_OK;
}

esp_err_t wifi_manager_wait_connected(void)
{
    EventBits_t bits = xEventGroupWaitBits(
        s_wifi_event_group,
        WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
        pdFALSE, pdFALSE,
        pdMS_TO_TICKS(CONNECT_TIMEOUT_S * 1000));

    if (bits & WIFI_CONNECTED_BIT) return ESP_OK;
    if (bits & WIFI_FAIL_BIT)      return ESP_FAIL;
    return ESP_ERR_TIMEOUT;
}

const char *wifi_manager_get_api_key(void)
{
    return s_api_key;
}

void wifi_manager_reset(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_all(h);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "Credenciales borradas");
}
