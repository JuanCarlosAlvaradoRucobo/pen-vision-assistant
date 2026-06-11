# Arquitectura del Sistema

## Diagrama de flujo

```
Boot
 │
 ├─► NVS Flash init
 │
 ├─► OLED init → splash "PEN VISION"
 │
 ├─► Camera init (OV2640 via DVP)
 │
 ├─► WiFi Manager init
 │    ├─ [Credenciales en NVS] → conectar como STA
 │    └─ [Sin credenciales]    → AP "PenVision-Setup"
 │                                └─► Portal HTTP 192.168.4.1
 │                                     └─► Guardar en NVS → reboot
 │
 ├─► OLED: "READY"
 │
 └─► Loop (pen_vision_task)
      │
      ├─ Espera IRQ botón GPIO1
      │
      ├─ OLED: "Capturando..."
      │
      ├─ camera_capture() → JPEG en heap
      │    └─ OV2640 → QVGA 320x240 @ JPEG quality 12
      │
      ├─ OLED: animación "PROC ..."
      │
      ├─ openai_ask_vision()
      │    ├─ Base64 encode (en heap/PSRAM)
      │    ├─ cJSON build → POST body
      │    ├─ HTTPS → api.openai.com/v1/chat/completions
      │    │    model: gpt-4o, max_tokens: 16
      │    └─ parse response → extraer primer token
      │
      ├─ OLED: mostrar respuesta (ej: "B") — 3 segundos
      │
      └─ OLED: "READY" → loop
```

## Distribución de memoria (ESP32-S3 + 8MB PSRAM)

| Región       | Uso                          | Tamaño aprox |
|--------------|------------------------------|-------------|
| Internal RAM | Stack FreeRTOS + WiFi stack  | ~300 KB     |
| PSRAM        | Camera frame buffer (×2)     | ~150 KB     |
| PSRAM        | Base64 encoded image         | ~100 KB     |
| PSRAM        | JSON request body            | ~150 KB     |
| Flash NVS    | Credenciales WiFi + API Key  | 24 KB       |
| Flash app    | Firmware                     | ~800 KB     |

## Seguridad

- La API key se guarda en NVS con cifrado habilitado (flash encryption recomendado en producción)
- La comunicación con OpenAI es siempre HTTPS con bundle de certificados raíz de Espressif
- El portal de configuración solo está activo en el primer boot (sin credenciales)
- Para resetear: mantener botón presionado 5 segundos en el boot (TODO: implementar)

## Conexiones de hardware

| Señal         | GPIO XIAO ESP32-S3 |
|---------------|-------------------|
| Cámara OV2640 | Integrado (DVP)   |
| OLED SDA      | GPIO 5            |
| OLED SCL      | GPIO 6            |
| Botón lateral | GPIO 1            |
| USB-C / LiPo  | Integrado en XIAO |
