# 🖊️ Pen Vision Assistant

![Build](https://github.com/TU_USUARIO/pen-vision-assistant/actions/workflows/build.yml/badge.svg)
![License](https://img.shields.io/badge/license-MIT-blue)
![Platform](https://img.shields.io/badge/platform-ESP32--S3-red)
![Framework](https://img.shields.io/badge/framework-ESP--IDF%20v5.2-orange)

Dispositivo embebido en forma de **lapicera** (~22mm de diámetro, 150mm de largo) que captura preguntas de opción múltiple escritas en papel, las procesa con **GPT-4o Vision** vía WiFi y muestra la respuesta correcta en una pequeña pantalla OLED.

> Proyecto de portafolio — Ingeniería en Computación, UABC  
> Desarrollado con ESP-IDF en WSL + VS Code

---

## Demo

```
[foto o GIF del dispositivo aquí]
```

---

## Arquitectura del sistema

```
┌─────────────┐   DVP    ┌──────────────┐   HTTPS   ┌──────────────────┐
│  OV2640     │─────────▶│  ESP32-S3    │──────────▶│  OpenAI          │
│  (integrado │          │  (XIAO Sense)│           │  GPT-4o Vision   │
│  en XIAO)   │          │              │◀──────────│  API             │
└─────────────┘          │  WiFi + NVS  │  respuesta└──────────────────┘
                         │  cJSON parse │
                    I2C  │              │
┌─────────────┐◀─────────│              │
│  OLED 0.42" │          └──────────────┘
│  SSD1306    │
└─────────────┘
```

---

## Hardware

| Componente | Descripción |
|---|---|
| **Seeed XIAO ESP32-S3 Sense** | MCU ESP32-S3 + OV2640 integrada + USB-C + carga LiPo |
| **OLED SSD1306 0.42"** | Display I2C 72×40 px en el costado |
| **LiPo 3.7V 150mAh** | Batería recargable plana |
| **Botón SMD 3×6mm** | Disparo de captura |
| **Carcasa 3D** | PLA negro, STL disponible en `/hardware/3d-models/` |

→ [BOM completo](hardware/bom.csv)

---

## Firmware

### Stack tecnológico

- **Framework:** ESP-IDF v5.2 (bare metal, sin Arduino)
- **RTOS:** FreeRTOS — tarea dedicada + queue ISR para el botón
- **TLS:** mbedTLS con bundle de certificados raíz
- **JSON:** cJSON (incluido en IDF)
- **Cámara:** esp32-camera component (Espressif)

### Módulos

```
firmware/
├── main/           # Entry point + GPIO button ISR
├── components/
│   ├── camera/     # OV2640 init + captura JPEG con optimizaciones para texto
│   ├── oled/       # Driver SSD1306 0.42" vía I2C + fuente 5x7
│   ├── wifi_manager/ # WiFi STA + portal AP para configuración inicial
│   └── openai_client/ # HTTPS client + Base64 + parser JSON de respuesta
└── test/           # Unit tests Python (mock API, sin hardware)
```

---

## Setup y compilación

### Requisitos

- WSL2 (Ubuntu 22.04) o Linux nativo
- ESP-IDF v5.2+ → [Guía de instalación](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/get-started/)
- Python 3.11+ (para tests)
- `usbipd-win` (para flashear desde WSL2)

### Compilar

```bash
# Clonar repo
git clone https://github.com/TU_USUARIO/pen-vision-assistant.git
cd pen-vision-assistant/firmware

# Configurar target
idf.py set-target esp32s3

# Compilar
idf.py build
```

### Flashear (WSL2)

```bash
# En PowerShell (Windows) — pasar USB al WSL
usbipd list
usbipd attach --wsl --busid <ID>

# En WSL — flashear
idf.py -p /dev/ttyACM0 flash monitor
```

### Configuración inicial del dispositivo

La primera vez que enciendas el dispositivo:

1. Aparece la red WiFi `PenVision-Setup` en tu celular/PC
2. Conectar y abrir `http://192.168.4.1`
3. Ingresar SSID, contraseña y OpenAI API Key
4. El dispositivo guarda la config en flash y reinicia

> La API key se almacena localmente en la NVS del ESP32 (nunca en el código fuente).

---

## Tests

```bash
cd firmware
python -m pytest test/test_openai_mock.py -v
```

Los tests validan el parseo de respuestas OpenAI sin necesitar hardware ni API key real.

---

## CI/CD

GitHub Actions ejecuta automáticamente en cada push:

- ✅ Unit tests Python (mock)
- ✅ Build completo con ESP-IDF Docker container
- ✅ Upload del `.bin` como artifact descargable

---

## Estructura del repositorio

```
pen-vision-assistant/
├── firmware/              # ESP-IDF project
│   ├── main/
│   ├── components/
│   ├── test/
│   ├── sdkconfig.defaults
│   └── partitions.csv
├── hardware/
│   ├── schematics/        # (KiCad / PDF)
│   ├── 3d-models/         # (STL carcasa — próximamente)
│   └── bom.csv
├── docs/
│   └── architecture.md
└── .github/workflows/
    └── build.yml
```

---

## Roadmap

- [ ] Reset de fábrica (hold botón 5s en boot)
- [ ] Modo offline con respuestas cacheadas
- [ ] Soporte para preguntas numéricas con OCR local (TensorFlow Lite)
- [ ] Indicador LED RGB de estado
- [ ] PCB custom con ESP32-S3-MINI-1 para factor de forma <18mm

---

## Licencia

MIT — ver [LICENSE](LICENSE)

---

*Desarrollado por Juan Carlos Alvarado · Ingeniería en Computación · UABC*
