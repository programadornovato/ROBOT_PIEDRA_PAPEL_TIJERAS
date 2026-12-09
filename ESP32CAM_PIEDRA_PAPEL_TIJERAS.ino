/*
  =====================================================================
   RETOBOT AI  -  Piedra, papel o tijera con ESP32-CAM
   "Tu contra la inteligencia artificial."
   Autor: Programador Novato
  =====================================================================

   QUE HACE
   - Al presionar el PULSADOR (o "Jugar" en la pagina web) la pantalla
     OLED cuenta 3, 2, 1. Al llegar a 0 muestra lo que eligio RetoBot
     (piedra, papel o tijera, al azar) y toma una foto de tu mano.
   - La foto se envia a la IA de vision (DeepSeek u OpenRouter), que dice
     si pusiste piedra, papel o tijera. La OLED muestra quien gano y el
     marcador (tu, RetoBot y empates), que se guarda en la memoria.
   - La ESP32-CAM crea su red Wi-Fi "RetoBotAI". En http://192.168.4.1/
     hay una aplicacion web con:
       * marcador, ultima jugada (con la foto de tu mano) y boton Jugar,
       * video en vivo (cuadro por cuadro) para acomodar la camara,
       * buscador de redes Wi-Fi para conectarse al internet de casa,
       * configuracion de la IA e historial de acciones.

   CONEXIONES (ver README.md y conexiones.png)
   - OLED SSD1306 0.96" I2C 128x64: VCC->3V3, GND->GND, SDA->IO15, SCL->IO14
   - Pulsador: un lado a IO13 y el otro a GND (usa la pull-up interna).
     NO pongas resistencia de IO13 a GND.
   - Fuente de 5 V 2 A al pin 5V de la ESP32-CAM. No usar la tarjeta SD.

   CONFIGURACION EN ARDUINO IDE
   - Placa: "AI Thinker ESP32-CAM"   - PSRAM: Enabled
   - Core esp32 1.0.6 o 2.x
   - Librerias: "Adafruit SSD1306" y "Adafruit GFX Library"
  =====================================================================
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <ESPmDNS.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_system.h"
#include "mbedtls/base64.h"
#include "lwip/dns.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if __has_include("esp_arduino_version.h")
  #include "esp_arduino_version.h"
#endif
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 2)
  #define CORE_ESP32_NUEVO 1
#else
  #define CORE_ESP32_NUEVO 0
#endif

#include "pagina_web.h"
#include "filtro_http.h"   // evita "Header fields are too long" al recargar

// =====================================================================
// CONFIGURACION GENERAL
// =====================================================================

// Red Wi-Fi propia (siempre activa). Entrar a http://192.168.4.1/
const char* AP_SSID     = "RetoBotAI";
const char* AP_PASSWORD = "12345678";     // minimo 8 caracteres. Cambiala.
// En la red de casa tambien responde en http://retobot.local/
const char* NOMBRE_LOCAL = "retobot";
// Espacio de la memoria (NVS) donde se guardan la red de casa, la clave API y
// el marcador. Es el mismo de ZombiLaser/AgroLaser: si ya configuraste el Wi-Fi
// y la clave en esta placa con esos proyectos, se conservan.
const char* NVS_NOMBRE   = "agrolaser";

// IA en la nube. Proveedores compatibles:
//   "deepseek"   -> clave de platform.deepseek.com  (empieza con "sk-")
//   "openrouter" -> clave de openrouter.ai          (empieza con "sk-or-")
// La clave puede ponerse aqui o (mejor) desde la pagina web. Si la clave
// empieza con "sk-or-" se elige OpenRouter automaticamente.
const char* CLAVE_API_CODIGO          = "";
const char* PROVEEDOR_DEFECTO         = "deepseek";
const char* MODELO_DEEPSEEK_DEFECTO   = "deepseek-flash";
const char* MODELO_OPENROUTER_DEFECTO = "deepseek/deepseek-v4.1-flash";
const uint16_t ESPERA_IA_MS         = 25000;  // tiempo maximo esperando la respuesta del modelo
const int32_t  CONEXION_IA_MS       = 10000;  // tiempo maximo para conectar (TLS)
// Pide al modelo responder sin "pensar" (mas rapido y no gasta tokens razonando).
//   DeepSeek:   "thinking":{"type":"disabled"}
//   OpenRouter: "reasoning":{"enabled":false}
// Si el modelo rechaza la opcion (error 400), se reintenta sin ella.
const bool     DESACTIVAR_RAZONAMIENTO = true;
const int      MAX_TOKENS_IA        = 1000;   // limite de la respuesta (incluye lo que "piense")
// Si la IA no esta al menos asi de segura, la jugada cuenta como "no vi tu mano".
const float    CONFIANZA_MINIMA     = 0.40f;

// Pines (la camara usa los demas; no usar la tarjeta SD)
const int     PIN_FLASH      = 4;    // LED blanco integrado
const int     PIN_BOTON      = 13;   // pulsador a GND
const int     PIN_OLED_SDA   = 15;
const int     PIN_OLED_SCL   = 14;
const uint8_t OLED_DIRECCION = 0x3C; // la mayoria de las OLED de 0.96" (algunas usan 0x3D)
// true: enciende el LED blanco al tomar la foto (ayuda si hay poca luz).
const bool    FLASH_EN_FOTO  = false;

// Tiempos del juego
const uint32_t CUENTA_PASO_MS   = 900;    // duracion de cada numero (3, 2, 1)
const uint32_t FOTO_RETRASO_MS  = 300;    // al llegar a 0: espera esto y toma la foto
// Gana la partida el primero que llegue a estos puntos (los empates no cuentan)
const uint32_t PUNTOS_PARA_GANAR = 5;
const uint32_t JUGADA_BOT_MS    = 3000;   // la jugada de RetoBot se queda en pantalla al menos esto
                                          // (aunque la IA responda antes); no retrasa la foto
const uint32_t RESULTADO_MS     = 12000;  // el resultado se queda en pantalla y luego vuelve al inicio
const uint32_t INTERVALO_CAPTURA_MS = 80; // video en vivo (~10 fps)

// Orientacion de la camara: se cambian desde la pagina y se guardan en la
// memoria. Si la camara se ve de cabeza, activa los dos (= girar 180 grados).
bool voltearVertical  = false;
bool espejoHorizontal = false;

// Jugadas
#define J_NADA   0
#define J_PIEDRA 1
#define J_PAPEL  2
#define J_TIJERA 3
const char* NOMBRE_JUGADA[]     = { "nada", "piedra", "papel", "tijera" };
const char* NOMBRE_JUGADA_MAY[] = { "NADA", "PIEDRA", "PAPEL", "TIJERA" };

// Estados del juego
#define E_ESPERA    0   // pantalla de inicio con el marcador
#define E_CUENTA    1   // 3, 2, 1
#define E_FOTO      2   // RetoBot ya mostro su jugada; en un momento toma la foto
#define E_PENSANDO  3   // la IA esta viendo la foto
#define E_RESULTADO 4
#define E_ERROR     5
const char* NOMBRE_ESTADO[] = { "espera", "cuenta", "foto", "pensando", "resultado", "error" };

// Resultado de la ronda
#define R_NINGUNO  0
#define R_GANA_TU  1
#define R_GANA_BOT 2
#define R_EMPATE   3
#define R_SIN_MANO 4

// Certificados raiz para HTTPS. Verifican que realmente hablamos con el
// proveedor de IA: protegen la clave de API.
//   api.deepseek.com -> Amazon Root CA 1 / Starfield Services Root G2
//   openrouter.ai    -> GTS Root R1 / GTS Root R4 / GlobalSign Root CA
static const char CA_NUBE[] = R"CERT(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIID7zCCAtegAwIBAgIBADANBgkqhkiG9w0BAQsFADCBmDELMAkGA1UEBhMCVVMx
EDAOBgNVBAgTB0FyaXpvbmExEzARBgNVBAcTClNjb3R0c2RhbGUxJTAjBgNVBAoT
HFN0YXJmaWVsZCBUZWNobm9sb2dpZXMsIEluYy4xOzA5BgNVBAMTMlN0YXJmaWVs
ZCBTZXJ2aWNlcyBSb290IENlcnRpZmljYXRlIEF1dGhvcml0eSAtIEcyMB4XDTA5
MDkwMTAwMDAwMFoXDTM3MTIzMTIzNTk1OVowgZgxCzAJBgNVBAYTAlVTMRAwDgYD
VQQIEwdBcml6b25hMRMwEQYDVQQHEwpTY290dHNkYWxlMSUwIwYDVQQKExxTdGFy
ZmllbGQgVGVjaG5vbG9naWVzLCBJbmMuMTswOQYDVQQDEzJTdGFyZmllbGQgU2Vy
dmljZXMgUm9vdCBDZXJ0aWZpY2F0ZSBBdXRob3JpdHkgLSBHMjCCASIwDQYJKoZI
hvcNAQEBBQADggEPADCCAQoCggEBANUMOsQq+U7i9b4Zl1+OiFOxHz/Lz58gE20p
OsgPfTz3a3Y4Y9k2YKibXlwAgLIvWX/2h/klQ4bnaRtSmpDhcePYLQ1Ob/bISdm2
8xpWriu2dBTrz/sm4xq6HZYuajtYlIlHVv8loJNwU4PahHQUw2eeBGg6345AWh1K
Ts9DkTvnVtYAcMtS7nt9rjrnvDH5RfbCYM8TWQIrgMw0R9+53pBlbQLPLJGmpufe
hRhJfGZOozptqbXuNC66DQO4M99H67FrjSXZm86B0UVGMpZwh94CDklDhbZsc7tk
6mFBrMnUVN+HL8cisibMn1lUaJ/8viovxFUcdUBgF4UCVTmLfwUCAwEAAaNCMEAw
DwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAQYwHQYDVR0OBBYEFJxfAN+q
AdcwKziIorhtSpzyEZGDMA0GCSqGSIb3DQEBCwUAA4IBAQBLNqaEd2ndOxmfZyMI
bw5hyf2E3F/YNoHN2BtBLZ9g3ccaaNnRbobhiCPPE95Dz+I0swSdHynVv/heyNXB
ve6SbzJ08pGCL72CQnqtKrcgfU28elUSwhXqvfdqlS5sdJ/PHLTyxQGjhdByPq1z
qwubdQxtRbeOlKyWN7Wg0I8VRw7j6IPdj/3vQQF3zCepYoUz8jcI73HPdwbeyBkd
iEDPfUYd/x7H4c7/I9vG+o1VTqkC50cRRj70/b17KSa7qWFiNyi2LSr2EIZkyXCn
0q23KXB56jzaYyWf/Wi3MOxw+3WKt21gZ7IeyLnp2KhvAotnDU0mV3HaIPzBSlCN
sSi6
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIDdTCCAl2gAwIBAgILBAAAAAABFUtaw5QwDQYJKoZIhvcNAQEFBQAwVzELMAkG
A1UEBhMCQkUxGTAXBgNVBAoTEEdsb2JhbFNpZ24gbnYtc2ExEDAOBgNVBAsTB1Jv
b3QgQ0ExGzAZBgNVBAMTEkdsb2JhbFNpZ24gUm9vdCBDQTAeFw05ODA5MDExMjAw
MDBaFw0yODAxMjgxMjAwMDBaMFcxCzAJBgNVBAYTAkJFMRkwFwYDVQQKExBHbG9i
YWxTaWduIG52LXNhMRAwDgYDVQQLEwdSb290IENBMRswGQYDVQQDExJHbG9iYWxT
aWduIFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDaDuaZ
jc6j40+Kfvvxi4Mla+pIH/EqsLmVEQS98GPR4mdmzxzdzxtIK+6NiY6arymAZavp
xy0Sy6scTHAHoT0KMM0VjU/43dSMUBUc71DuxC73/OlS8pF94G3VNTCOXkNz8kHp
1Wrjsok6Vjk4bwY8iGlbKk3Fp1S4bInMm/k8yuX9ifUSPJJ4ltbcdG6TRGHRjcdG
snUOhugZitVtbNV4FpWi6cgKOOvyJBNPc1STE4U6G7weNLWLBYy5d4ux2x8gkasJ
U26Qzns3dLlwR5EiUWMWea6xrkEmCMgZK9FGqkjWZCrXgzT/LCrBbBlDSgeF59N8
9iFo7+ryUp9/k5DPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8E
BTADAQH/MB0GA1UdDgQWBBRge2YaRQ2XyolQL30EzTSo//z9SzANBgkqhkiG9w0B
AQUFAAOCAQEA1nPnfE920I2/7LqivjTFKDK1fPxsnCwrvQmeU79rXqoRSLblCKOz
yj1hTdNGCbM+w6DjY1Ub8rrvrTnhQ7k4o+YviiY776BQVvnGCv04zcQLcFGUl5gE
38NflNUVyRRBnMRddWQVDf9VMOyGj/8N7yy5Y0b2qvzfvGn9LhJIZJrglfCm7ymP
AbEVtQwdpf5pLGkkeB6zpxxxYu7KyJesF12KwvhHhm4qxFYxldBniYUr+WymXUad
DKqC5JlR3XC321Y9YeRq4VzW9v493kHMB65jUr9TU/Qr6cf9tveCX4XSQRjbgbME
HMUfpIBvFSDJ3gyICh3WZlXi/EjJKSZp4A==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
)CERT";

// =====================================================================
// PINES DE CAMARA - ESP32-CAM AI THINKER
// =====================================================================
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

#define CAM_ANCHO 320
#define CAM_ALTO  240
#define JPEG_MAX   (64 * 1024)
#define CUERPO_MAX ((JPEG_MAX / 3 + 1) * 4 + 8192)
#define RESP_MAX   (24 * 1024)

// =====================================================================
// ESTADO GLOBAL
// =====================================================================
SemaphoreHandle_t mutexEstado = NULL;
SemaphoreHandle_t mutexJpeg   = NULL;
Preferences prefs;           // configuracion (setup y servidor web)
Preferences prefsMarcador;   // marcador (solo desde loop)
Adafruit_SSD1306 oled(128, 64, &Wire, -1);
bool oledOk = false;

// Juego (se modifica en loop con mutexEstado tomado)
volatile uint8_t estadoJuego = E_ESPERA;
uint32_t estadoDesdeMs = 0;
int cuentaActual = 3;
uint8_t jugadaBot = J_NADA, jugadaTu = J_NADA, resultado = R_NINGUNO;
float confianzaTu = 0;
char descripcionMano[64] = "";
char mensajeJuego[110] = "Presiona el boton para jugar";
uint32_t ganaTu = 0, ganaBot = 0, empates = 0, partidas = 0, numeroRonda = 0;
uint32_t titulosTu = 0, titulosBot = 0;   // partidas completas ganadas (a PUNTOS_PARA_GANAR)
volatile bool pedidoJugar = false, pedidoReiniciarMarcador = false;
uint32_t ultimoDibujoMs = 0;
uint32_t jugadaBotDesdeMs = 0;            // cuando RetoBot mostro su jugada
bool botonEstable = HIGH;

// Comunicacion con la tarea de IA
volatile bool pedidoAnalisis = false;   // loop -> IA: hay una foto nueva que revisar
volatile bool analisisListo = false;    // IA -> loop: ya hay resultado
volatile bool iaOcupada = false;
int jugadaIA = -1;                      // -1 = error
float confianzaIA = 0;
char descripcionIA[64] = "";
char mensajeIA[96] = "";

volatile bool errorSistema = true;   // camara/memoria (arranca en error hasta estar listo)
char mensajeError[96] = "Iniciando...";
char estadoIA[96] = "Lista: esperando una jugada";

bool camaraLista = false;
uint32_t fallosSeguidos = 0;
uint32_t ultimoIntentoCamara = 0;
uint32_t ultimaCapturaMs = 0;

uint8_t *bufJpeg = NULL;             // ultimo cuadro (video en vivo)
size_t   lenJpeg = 0;
volatile uint32_t secuenciaJpeg = 0;
uint8_t *bufFoto = NULL;             // foto de la ultima jugada
size_t   lenFoto = 0;
volatile uint32_t secuenciaFoto = 0;
char *bufCuerpo = NULL;              // peticion HTTPS a la IA
char *bufResp = NULL;                // respuesta de la IA

// Configuracion de IA (guardada en memoria NVS)
char proveedorIA[16] = "";           // "deepseek" u "openrouter"
char claveApi[200] = "";
char modeloIA[48] = "";
uint32_t consultasIA = 0;
int msInferencia = 0;
bool sinPensarRechazado[2] = { false, false };

// Progreso del envio a la IA (se muestra en la pagina)
char faseIA[80] = "Esperando una jugada";
volatile uint32_t faseDesdeMs = 0;
char ultimoResultadoIA[120] = "Todavia no hay consultas";
volatile uint32_t ultimoResultadoMs = 0;
int ultimoCodigoHttp = 0;
int ultimoKbFoto = 0;

// Wi-Fi de casa
char wifiSsid[33] = "";
char wifiPass[65] = "";
volatile bool pedidoConectar = false;
bool intentandoWifi = false;
uint32_t inicioIntentoWifi = 0, ultimoFalloWifi = 0;
bool mdnsIniciado = false;
char estadoWifi[64] = "Sin red guardada";

// Historial (bitacora) circular en PSRAM: se ve en la pagina y se puede copiar
#define LOG_LINEAS 300
#define LOG_ANCHO  170
char *bufLog = NULL;
volatile uint32_t secuenciaLog = 0;
uint32_t numeroConsulta = 0;
SemaphoreHandle_t mutexLog = NULL;

httpd_handle_t servidorWeb = NULL;

// Prototipos explicitos
void errorDeSistema(const char *msg);
bool iniciarCamara();
bool capturarCuadro();
void iniciarServidores();
void manejarWifi();
void tareaIA(void *arg);
void dibujarOled();
int  analizarMano(const uint8_t *jpg, size_t len, float *conf, char *desc, size_t ndesc, char *msg, size_t nmsg);

// =====================================================================
// UTILIDADES
// =====================================================================
static void copiarTexto(char *dst, const char *src, size_t n) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

// Escribe una linea en el Monitor Serie y en el historial de la pagina.
// Formato: hh:mm:ss.mmm (tiempo desde que se encendio la placa) + texto.
// NUNCA registrar la clave API ni contrasenas.
void registrarLog(const char *fmt, ...) {
  char t[LOG_ANCHO];
  uint32_t ms = millis();
  int k = snprintf(t, sizeof(t), "%02lu:%02lu:%02lu.%03lu ",
                   (unsigned long)(ms / 3600000UL), (unsigned long)(ms / 60000UL % 60),
                   (unsigned long)(ms / 1000UL % 60), (unsigned long)(ms % 1000));
  va_list a;
  va_start(a, fmt);
  vsnprintf(t + k, sizeof(t) - k, fmt, a);
  va_end(a);
  for (char *c = t; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
  Serial.println(t);
  if (bufLog && mutexLog && xSemaphoreTake(mutexLog, pdMS_TO_TICKS(100)) == pdTRUE) {
    strncpy(bufLog + (secuenciaLog % LOG_LINEAS) * LOG_ANCHO, t, LOG_ANCHO - 1);
    bufLog[(secuenciaLog % LOG_LINEAS) * LOG_ANCHO + LOG_ANCHO - 1] = 0;
    secuenciaLog++;
    xSemaphoreGive(mutexLog);
  }
}

// Registra un texto largo (por ejemplo la respuesta de la IA) en varias lineas.
void registrarLargo(const char *prefijo, const char *texto, size_t maximo) {
  size_t n = strlen(texto);
  if (n > maximo) n = maximo;
  const size_t trozo = 120;
  if (n == 0) { registrarLog("%s (vacio)", prefijo); return; }
  for (size_t i = 0; i < n; i += trozo) {
    char parte[trozo + 1];
    size_t L = (n - i < trozo) ? n - i : trozo;
    memcpy(parte, texto + i, L);
    parte[L] = 0;
    registrarLog("%s %s%s", prefijo, parte, (i + L >= n && strlen(texto) > maximo) ? " ...(recortado)" : "");
  }
}

// Agrega texto con formato a un buffer sin desbordarlo.
static size_t agregar(char *b, size_t n, size_t k, const char *fmt, ...) {
  if (k >= n - 1) return k;
  va_list a;
  va_start(a, fmt);
  int r = vsnprintf(b + k, n - k, fmt, a);
  va_end(a);
  if (r < 0) return k;
  return (k + r < n) ? k + r : n - 1;
}

// Agrega una cadena escapada para JSON (sin comillas exteriores).
static size_t agregarJson(char *b, size_t n, size_t k, const char *s) {
  for (; s && *s && k < n - 7; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { b[k++] = '\\'; b[k++] = c; }
    else if (c == '\n') { b[k++] = '\\'; b[k++] = 'n'; }
    else if (c < 0x20) { k += snprintf(b + k, n - k, "\\u%04x", c); }
    else b[k++] = c;
  }
  b[k] = 0;
  return k;
}

// Decodifica %XX y '+' de un formulario web.
static void decodificarUrl(char *s) {
  char *o = s;
  for (; *s; s++) {
    if (*s == '+') *o++ = ' ';
    else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
      char h[3] = { s[1], s[2], 0 };
      *o++ = (char)strtol(h, NULL, 16);
      s += 2;
    } else *o++ = *s;
  }
  *o = 0;
}

static bool esOpenRouter(const char *prov) { return strcmp(prov, "openrouter") == 0; }
static const char *nombreProveedor(const char *prov) { return esOpenRouter(prov) ? "OpenRouter" : "DeepSeek"; }
static const char *modeloDefecto(const char *prov) {
  return esOpenRouter(prov) ? MODELO_OPENROUTER_DEFECTO : MODELO_DEEPSEEK_DEFECTO;
}
// Las claves de OpenRouter empiezan con "sk-or-".
static const char *proveedorDeClave(const char *clave) {
  return strncmp(clave, "sk-or-", 6) == 0 ? "openrouter" : "deepseek";
}

// En OpenRouter los modelos llevan "/" (deepseek/...); en DeepSeek directo no.
// Si el modelo no corresponde al proveedor, se usa el predeterminado.
static void ajustarModelo(const char *prov, char *modelo, size_t n) {
  bool tieneBarra = strchr(modelo, '/') != NULL;
  if (!modelo[0] || tieneBarra != esOpenRouter(prov)) copiarTexto(modelo, modeloDefecto(prov), n);
}

void errorDeSistema(const char *msg) {
  errorSistema = true;
  copiarTexto(mensajeError, msg, sizeof(mensajeError));
  registrarLog("[ERROR] %s", msg);
}

// Ultimo paso conocido, guardado en memoria RTC (sobrevive a reinicios que
// no sean por corte de corriente) para saber donde estaba si la placa se reinicia.
#define MAGIA_PASO 0x52544F42UL
RTC_NOINIT_ATTR uint32_t magiaPasoRtc;
RTC_NOINIT_ATTR char pasoRtc[80];

void marcarPaso(const char *t) {
  strncpy(pasoRtc, t, sizeof(pasoRtc) - 1);
  pasoRtc[sizeof(pasoRtc) - 1] = 0;
  magiaPasoRtc = MAGIA_PASO;
}

const char *textoMotivoReinicio(int r) {
  switch (r) {
    case ESP_RST_POWERON:   return "encendido normal";
    case ESP_RST_EXT:       return "boton de reset";
    case ESP_RST_SW:        return "reinicio por software";
    case ESP_RST_PANIC:     return "FALLO del programa (panic)";
    case ESP_RST_INT_WDT:   return "vigilante de interrupciones";
    case ESP_RST_TASK_WDT:  return "vigilante de tareas (algo se quedo trabado)";
    case ESP_RST_WDT:       return "vigilante del sistema";
    case ESP_RST_DEEPSLEEP: return "salida de sueno profundo";
    case ESP_RST_BROWNOUT:  return "BAJO VOLTAJE (revisa la fuente de 5 V 2 A)";
    default:                return "desconocido";
  }
}

// Guarda el paso actual del envio a la IA (se muestra en la pagina).
void ponerFase(const char *fmt, ...) {
  char t[80];
  va_list a;
  va_start(a, fmt);
  vsnprintf(t, sizeof(t), fmt, a);
  va_end(a);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  copiarTexto(faseIA, t, sizeof(faseIA));
  faseDesdeMs = millis();
  xSemaphoreGive(mutexEstado);
  marcarPaso(t);
  registrarLog("[IA] %s", t);
}

// =====================================================================
// CAMARA
// =====================================================================
bool iniciarCamara() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer   = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
#if CORE_ESP32_NUEVO
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
#else
  c.pin_sscb_sda = SIOD_GPIO_NUM;
  c.pin_sscb_scl = SIOC_GPIO_NUM;
#endif
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;      // 320x240
  c.jpeg_quality = 12;
  c.fb_count = 2;

  esp_err_t e = esp_camera_init(&c);
  if (e != ESP_OK) {
    char m[48];
    snprintf(m, sizeof(m), "Camara no inicia (0x%x)", e);
    errorDeSistema(m);
    return false;
  }
  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_vflip(s, voltearVertical ? 1 : 0);
    s->set_hmirror(s, espejoHorizontal ? 1 : 0);
  }
  registrarLog("[CAMARA] OV2640 lista (320x240 JPEG)");
  return true;
}

// Captura un cuadro para el video en vivo.
bool capturarCuadro() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return false;
  bool ok = (fb->format == PIXFORMAT_JPEG && fb->len <= JPEG_MAX);
  if (ok && xSemaphoreTake(mutexJpeg, pdMS_TO_TICKS(50)) == pdTRUE) {
    memcpy(bufJpeg, fb->buf, fb->len);
    lenJpeg = fb->len;
    secuenciaJpeg++;
    xSemaphoreGive(mutexJpeg);
  }
  esp_camera_fb_return(fb);
  return ok;
}

// Toma la foto de la jugada. Descarta primero un cuadro que pudo quedar en
// la cola de la camara, para que la foto sea de este instante.
bool tomarFotoJugada() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (!fb) return false;
  bool ok = (fb->format == PIXFORMAT_JPEG && fb->len <= JPEG_MAX);
  if (ok) {
    xSemaphoreTake(mutexJpeg, portMAX_DELAY);
    memcpy(bufFoto, fb->buf, fb->len);
    lenFoto = fb->len;
    secuenciaFoto++;
    memcpy(bufJpeg, fb->buf, fb->len);
    lenJpeg = fb->len;
    secuenciaJpeg++;
    xSemaphoreGive(mutexJpeg);
  }
  esp_camera_fb_return(fb);
  return ok;
}

// =====================================================================
// IA DE VISION (DeepSeek u OpenRouter, en la nube)
// =====================================================================
static const char PROMPT_MANO[] =
  "Eres el juez de un juego de piedra, papel o tijera. En la foto, una persona muestra UNA mano "
  "frente a la camara. Di que gesto hace la mano: "
  "\\\"piedra\\\" = puno cerrado; "
  "\\\"papel\\\" = mano abierta con los dedos extendidos; "
  "\\\"tijera\\\" = solo los dedos indice y medio extendidos en forma de V; "
  "\\\"nada\\\" = no se ve una mano clara o el gesto no es ninguno de los tres. "
  "Si hay varias manos, usa la mas grande y cercana a la camara. "
  "Responde SOLO con JSON valido, sin texto adicional, con este formato exacto: "
  "{\\\"mano\\\":\\\"piedra\\\",\\\"p\\\":0.90,\\\"d\\\":\\\"puno cerrado\\\"} "
  "donde p es tu confianza de 0 a 1 y d una descripcion muy corta en espanol, sin acentos.";

// strcasestr sencillo (no existe en todas las versiones del core).
static const char *strcasestr_simple(const char *h, const char *n) {
  size_t ln = strlen(n);
  for (; *h; h++) if (strncasecmp(h, n, ln) == 0) return h;
  return NULL;
}

// Convierte en el mismo buffer un cuerpo "Transfer-Encoding: chunked" en texto normal.
static void desarmarChunked(char *b) {
  char *leer = b, *escribir = b;
  while (*leer) {
    char *fin;
    long n = strtol(leer, &fin, 16);
    if (fin == leer) break;
    char *datos = strstr(fin, "\r\n");
    if (!datos || n <= 0) break;
    datos += 2;
    if ((long)strlen(datos) < n) n = strlen(datos);
    memmove(escribir, datos, n);
    escribir += n;
    leer = datos + n;
    if (leer[0] == '\r' && leer[1] == '\n') leer += 2;
  }
  *escribir = 0;
}

// Busca "clave": "texto" en un JSON y decodifica el texto.
static bool extraerCadena(const char *json, const char *clave, char *out, size_t n) {
  char patron[32];
  snprintf(patron, sizeof(patron), "\"%s\"", clave);
  const char *p = json;
  while ((p = strstr(p, patron)) != NULL) {
    const char *q = p + strlen(patron);
    while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
    if (*q != ':') { p = q; continue; }
    q++;
    while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
    if (*q != '"') { p = q; continue; }   // por ejemplo "content": null
    q++;
    size_t k = 0;
    while (*q && *q != '"' && k < n - 1) {
      if (*q == '\\' && q[1]) {
        q++;
        switch (*q) {
          case 'n': out[k++] = '\n'; break;
          case 't': out[k++] = ' '; break;
          case 'r': break;
          case 'u': out[k++] = '?'; for (int i = 0; i < 4 && q[1]; i++) q++; break;
          default:  out[k++] = *q; break;   // \" \\ \/
        }
        q++;
      } else out[k++] = *q++;
    }
    out[k] = 0;
    return true;
  }
  return false;
}

static bool leerNumero(const char *obj, const char *clave, float *v) {
  char patron[24];
  snprintf(patron, sizeof(patron), "\"%s\"", clave);
  const char *p = strstr(obj, patron);
  if (!p) return false;
  p = strchr(p + strlen(patron), ':');
  if (!p) return false;
  p++;
  while (*p == ' ' || *p == '"') p++;
  char *fin;
  float x = strtof(p, &fin);
  if (fin == p) return false;
  *v = x;
  return true;
}

// Cuenta las conexiones de red (sockets) libres abriendo y cerrando sockets de prueba.
static int contarSocketsLibres() {
  int fds[CONFIG_LWIP_MAX_SOCKETS], n = 0;
  while (n < CONFIG_LWIP_MAX_SOCKETS) {
    int s = lwip_socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) break;
    fds[n++] = s;
  }
  for (int i = 0; i < n; i++) lwip_close(fds[i]);
  return n;
}

// Escribe en el historial quien ocupa cada conexion de red (socket), para
// saber por que se agotan. Ej.: "fd56 TCP :80 <- 192.168.4.2:51234".
static void registrarSockets() {
  char linea[LOG_ANCHO - 20];
  size_t k = 0;
  int usados = 0;
  for (int fd = LWIP_SOCKET_OFFSET; fd < LWIP_SOCKET_OFFSET + CONFIG_LWIP_MAX_SOCKETS; fd++) {
    int tipo = 0;
    socklen_t lt = sizeof(tipo);
    if (lwip_getsockopt(fd, SOL_SOCKET, SO_TYPE, &tipo, &lt) != 0) continue;
    usados++;
    struct sockaddr_in yo = {}, otro = {};
    socklen_t l1 = sizeof(yo), l2 = sizeof(otro);
    lwip_getsockname(fd, (struct sockaddr *)&yo, &l1);
    bool conPar = lwip_getpeername(fd, (struct sockaddr *)&otro, &l2) == 0;
    char par[24] = "";
    if (conPar) {
      uint32_t ip = otro.sin_addr.s_addr;
      snprintf(par, sizeof(par), " <- %u.%u.%u.%u:%u", (unsigned)(ip & 255), (unsigned)(ip >> 8 & 255),
               (unsigned)(ip >> 16 & 255), (unsigned)(ip >> 24), (unsigned)ntohs(otro.sin_port));
    }
    char uno[56];
    snprintf(uno, sizeof(uno), "fd%d %s :%u%s", fd, tipo == SOCK_STREAM ? "TCP" : "UDP",
             (unsigned)ntohs(yo.sin_port), par);
    if (k + strlen(uno) + 3 >= sizeof(linea)) { registrarLog("[RED] %s", linea); k = 0; }
    k += snprintf(linea + k, sizeof(linea) - k, "%s%s", k ? " | " : "", uno);
  }
  if (k) registrarLog("[RED] %s", linea);
  registrarLog("[RED] %d sockets abiertos de %d. Si hay menos de %d, el resto son conexiones esperando a ser aceptadas",
               usados, CONFIG_LWIP_MAX_SOCKETS, CONFIG_LWIP_MAX_SOCKETS);
}

// Conexion RESERVADA para la IA: se abre al arrancar y se suelta justo antes de
// conectar con la IA. Asi el navegador (que abre conexiones sin parar) no puede
// quedarse con todas.
int socketReservado = -1;
static void reservarSocket() {
  if (socketReservado < 0) socketReservado = lwip_socket(AF_INET, SOCK_DGRAM, 0);
}
static void soltarReserva() {
  if (socketReservado >= 0) { lwip_close(socketReservado); socketReservado = -1; }
}

// Envia la foto de la mano a la IA. Devuelve J_PIEDRA, J_PAPEL, J_TIJERA,
// J_NADA (no se ve una mano clara) o -1 si hubo un error.
// Cada paso queda en faseIA para que la pagina muestre el progreso.
int analizarMano(const uint8_t *jpg, size_t len, float *conf, char *desc, size_t ndesc, char *msg, size_t nmsg) {
  static WiFiClientSecure cliente;
  static bool preparado = false;
  if (!preparado) {
    cliente.setCACert(CA_NUBE);
    preparado = true;
  }

  // Copia de la configuracion
  char clave[200], modelo[48], prov[16];
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  copiarTexto(prov, proveedorIA, sizeof(prov));
  copiarTexto(clave, claveApi, sizeof(clave));
  copiarTexto(modelo, modeloIA, sizeof(modelo));
  ultimoKbFoto = (int)((len + 1023) / 1024);
  xSemaphoreGive(mutexEstado);
  const char *nombre = nombreProveedor(prov);
  const bool openrouter = esOpenRouter(prov);
  if (!clave[0]) { snprintf(msg, nmsg, "Falta la clave API"); return -1; }

  // 1) Preparar la peticion: instrucciones + imagen en base64
  ponerFase("1/4 Preparando foto (%u KB)", (unsigned)((len + 1023) / 1024));
  char modeloEsc[100] = "";
  agregarJson(modeloEsc, sizeof(modeloEsc), 0, modelo);
  const char *sinPensar = "";
  if (DESACTIVAR_RAZONAMIENTO && !sinPensarRechazado[openrouter ? 1 : 0])
    sinPensar = openrouter ? "\"reasoning\":{\"enabled\":false}," : "\"thinking\":{\"type\":\"disabled\"},";
  size_t k = 0;
  k = agregar(bufCuerpo, CUERPO_MAX, k,
      "{\"model\":\"%s\",\"temperature\":0,\"max_tokens\":%d,\"stream\":false,%s"
      "\"messages\":[{\"role\":\"system\",\"content\":\"", modeloEsc, MAX_TOKENS_IA, sinPensar);
  k = agregar(bufCuerpo, CUERPO_MAX, k, "%s", PROMPT_MANO);
  k = agregar(bufCuerpo, CUERPO_MAX, k,
      "\"},{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":"
      "\"Que pusiste: piedra, papel o tijera? Responde solo con el JSON.\"},"
      "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,");
  size_t b64 = 0;
  if (mbedtls_base64_encode((unsigned char *)bufCuerpo + k, CUERPO_MAX - k - 32, &b64, jpg, len) != 0) {
    snprintf(msg, nmsg, "Imagen demasiado grande");
    return -1;
  }
  k += b64;
  k = agregar(bufCuerpo, CUERPO_MAX, k, "\"}}]}]}");

  // 2) Conexion segura (TLS) con el servidor
  const char *host = openrouter ? "openrouter.ai" : "api.deepseek.com";
  size_t libre = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  size_t bloque = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  ponerFase("2/4 Conectando con %s", host);
  registrarLog("[IA] Conectando con %s (RAM interna libre %u KB, bloque mayor %u KB)",
                host, (unsigned)(libre / 1024), (unsigned)(bloque / 1024));
  uint32_t t0 = millis();
  cliente.stop();

  // a) Buscar la direccion del servidor (DNS). Si el DNS del router falla
  //    (pasa a veces con la red propia y la de casa a la vez), usar DNS publicos.
  IPAddress ipServidor;
  if (!WiFi.hostByName(host, ipServidor) || ipServidor == IPAddress(0, 0, 0, 0)) {
    registrarLog("[IA] No se encontro %s con el DNS del router (%s). Probando DNS publicos 8.8.8.8 y 1.1.1.1",
                 host, WiFi.dnsIP().toString().c_str());
    ip_addr_t d;
    IP_ADDR4(&d, 8, 8, 8, 8);
    dns_setserver(0, &d);
    IP_ADDR4(&d, 1, 1, 1, 1);
    dns_setserver(1, &d);
    if (!WiFi.hostByName(host, ipServidor) || ipServidor == IPAddress(0, 0, 0, 0)) {
      snprintf(msg, nmsg, "No se encuentra %s (DNS): la red de casa no tiene internet?", host);
      return -1;
    }
  }
  registrarLog("[IA] %s = %s (senal Wi-Fi %d dBm)", host, ipServidor.toString().c_str(), (int)WiFi.RSSI());

  // b) Conexion segura (TLS). Usa la conexion reservada: se suelta justo
  //    antes de conectar para que nadie mas la tome.
  bool habiaReserva = socketReservado >= 0;
  char paso[80];
  snprintf(paso, sizeof(paso), "2/4 Conexion segura (TLS) con %s", host);
  marcarPaso(paso);
  t0 = millis();
  soltarReserva();
  errno = 0;
  bool conectado = cliente.connect(host, 443, CONEXION_IA_MS);
  int errConexion = errno;
  if (!conectado && millis() - t0 < 1000) {
    registrarLog("[IA] Fallo instantaneo al conectar (errno %d, %s reserva). Sockets libres: %d",
                 errConexion, habiaReserva ? "con" : "SIN", contarSocketsLibres());
    registrarSockets();
    cliente.stop();
    vTaskDelay(pdMS_TO_TICKS(300));
    t0 = millis();
    errno = 0;
    conectado = cliente.connect(host, 443, CONEXION_IA_MS);
    errConexion = errno;
  }
  if (!conectado) {
    char err[64] = "";
    cliente.lastError(err, sizeof(err));
    uint32_t tarda = millis() - t0;
    snprintf(msg, nmsg, "No conecta con %s en %lu ms: %s (errno %d, RAM %u KB)", host,
             (unsigned long)tarda, err[0] ? err : "sin respuesta", errConexion, (unsigned)(libre / 1024));
    return -1;
  }
  registrarLog("[IA] Conexion segura lista en %lu ms", (unsigned long)(millis() - t0));

  // 3) Enviar la peticion HTTP escrita a mano.
  // Se usa HTTP/1.0 para que el servidor no responda "por partes" (chunked).
  const char *ruta = openrouter ? "/api/v1/chat/completions" : "/chat/completions";
  ponerFase("3/4 Enviando %u KB y esperando a la IA (%s)", (unsigned)(k / 1024), modelo);
  char cab[420];
  int nc = snprintf(cab, sizeof(cab),
      "POST %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: RetoBotAI\r\nAccept: application/json\r\n"
      "Content-Type: application/json\r\nContent-Length: %u\r\nConnection: close\r\n%s",
      ruta, host, (unsigned)k, openrouter ? "X-Title: RetoBot AI\r\n" : "");
  bool envioOk = cliente.write((const uint8_t *)cab, nc) == (size_t)nc;
  envioOk = envioOk && cliente.print("Authorization: Bearer ") > 0;
  envioOk = envioOk && cliente.write((const uint8_t *)clave, strlen(clave)) == strlen(clave);
  envioOk = envioOk && cliente.print("\r\n\r\n") > 0;
  for (size_t enviado = 0; envioOk && enviado < k; ) {
    size_t trozo = (k - enviado > 4096) ? 4096 : k - enviado;
    size_t w = cliente.write((const uint8_t *)bufCuerpo + enviado, trozo);
    if (w == 0) envioOk = false;
    enviado += w;
  }
  memset(clave, 0, sizeof(clave));
  if (!envioOk) {
    cliente.stop();
    snprintf(msg, nmsg, "Se corto la conexion al enviar la foto a %s", nombre);
    return -1;
  }

  // 4) Leer la respuesta completa con nuestro propio tiempo limite
  uint32_t t1 = millis(), primerByte = 0;
  size_t lr = 0;
  long largoEsperado = -1;           // Content-Length, si viene
  char *cuerpo = NULL;
  while (millis() - t1 < ESPERA_IA_MS) {
    int disp = cliente.available();
    if (disp > 0) {
      if (!primerByte) { primerByte = millis(); ponerFase("4/4 Recibiendo respuesta"); }
      if (lr >= RESP_MAX - 1) break;
      int r = cliente.read((uint8_t *)bufResp + lr, (RESP_MAX - 1 - lr < (size_t)disp) ? RESP_MAX - 1 - lr : disp);
      if (r > 0) lr += r;
      bufResp[lr] = 0;
      if (!cuerpo) {
        char *sep = strstr(bufResp, "\r\n\r\n");
        if (sep) {
          cuerpo = sep + 4;
          const char *cl = strcasestr_simple(bufResp, "\r\ncontent-length:");
          if (cl && cl < sep) largoEsperado = strtol(cl + 17, NULL, 10);
        }
      }
      if (cuerpo && largoEsperado >= 0 && (long)(bufResp + lr - cuerpo) >= largoEsperado) break;  // completa
    } else if (!cliente.connected()) {
      break;                         // el servidor termino y cerro
    } else {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  bool agotado = (millis() - t1 >= ESPERA_IA_MS);
  cliente.stop();
  bufResp[lr] = 0;

  int codigo = 0;
  if (lr > 12 && strncmp(bufResp, "HTTP/1.", 7) == 0) codigo = atoi(bufResp + 9);
  if (cuerpo && strcasestr_simple(bufResp, "\r\ntransfer-encoding: chunked") &&
      strcasestr_simple(bufResp, "\r\ntransfer-encoding: chunked") < cuerpo) {
    desarmarChunked(cuerpo);
  }
  const char *body = cuerpo ? cuerpo : "";
  while (*body == '\r' || *body == '\n' || *body == ' ' || *body == '\t') body++;   // lineas de "sigo vivo"
  registrarLog("[IA] Respuesta HTTP %d: primer byte a %lu ms, total %lu ms, %u bytes de datos%s",
               codigo, primerByte ? (unsigned long)(primerByte - t1) : 0UL,
               (unsigned long)(millis() - t1), (unsigned)strlen(body), agotado ? " (TIEMPO AGOTADO)" : "");
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  ultimoCodigoHttp = codigo;
  xSemaphoreGive(mutexEstado);

  if (codigo <= 0) {
    if (agotado && !primerByte)
      snprintf(msg, nmsg, "%s no respondio en %u s (modelo lento o saturado)", nombre, ESPERA_IA_MS / 1000);
    else
      snprintf(msg, nmsg, "Respuesta incompleta de %s (%u bytes)", nombre, (unsigned)lr);
    return -1;
  }
  if (codigo == 200 && agotado && largoEsperado >= 0) {
    snprintf(msg, nmsg, "%s tardo mas de %u s en terminar la respuesta", nombre, ESPERA_IA_MS / 1000);
    return -1;
  }
  if (codigo != 200) {
    char detalle[64] = "";
    extraerCadena(body, "message", detalle, sizeof(detalle));
    if (codigo == 401) {
      char clave2[8];
      xSemaphoreTake(mutexEstado, portMAX_DELAY);
      copiarTexto(clave2, claveApi, sizeof(clave2));
      xSemaphoreGive(mutexEstado);
      if (strcmp(proveedorDeClave(clave2), prov) != 0)
        snprintf(msg, nmsg, "%s rechazo la clave (401): parece de %s, cambia el proveedor",
                 nombre, nombreProveedor(proveedorDeClave(clave2)));
      else
        snprintf(msg, nmsg, "%s rechazo la clave API (401)", nombre);
    }
    else if (codigo == 402) snprintf(msg, nmsg, "Sin saldo en %s (402)", nombre);
    else if (codigo == 429) snprintf(msg, nmsg, "%s: demasiadas consultas (429), espera", nombre);
    else if (codigo == 400 && sinPensar[0] &&
             (strcasestr_simple(body, "thinking") || strcasestr_simple(body, "reasoning"))) {
      sinPensarRechazado[openrouter ? 1 : 0] = true;   // el reintento va sin esa opcion
      snprintf(msg, nmsg, "El modelo no acepta 'no pensar'; se reintenta sin esa opcion");
    }
    else snprintf(msg, nmsg, "%s HTTP %d: %s", nombre, codigo, detalle);
    registrarLargo("[IA] Cuerpo del error:", body, 360);
    return -1;
  }

  // Por que termino el modelo y cuantos tokens uso (diagnostico y costo)
  char motivoFin[24] = "?";
  extraerCadena(body, "finish_reason", motivoFin, sizeof(motivoFin));
  float tokEntrada = 0, tokSalida = 0, tokPensando = 0;
  leerNumero(body, "prompt_tokens", &tokEntrada);
  leerNumero(body, "completion_tokens", &tokSalida);
  leerNumero(body, "reasoning_tokens", &tokPensando);
  bool penso = strcasestr_simple(body, "\"reasoning_content\"") != NULL || tokPensando > 0;
  registrarLog("[IA] Fin: %s | tokens entrada %d, salida %d (pensando %d)%s", motivoFin,
               (int)tokEntrada, (int)tokSalida, (int)tokPensando,
               sinPensar[0] ? " | se pidio no pensar" : "");

  static char contenido[1024];
  bool hayContenido = extraerCadena(body, "content", contenido, sizeof(contenido));
  char *texto = contenido;
  while (*texto == ' ' || *texto == '\n' || *texto == '\t') texto++;
  if (!hayContenido || !texto[0]) {
    if (!strcmp(motivoFin, "length"))
      snprintf(msg, nmsg, "El modelo se quedo sin tokens%s antes de responder", penso ? " pensando" : "");
    else
      snprintf(msg, nmsg, "%s devolvio el texto vacio (fin: %s%s)", nombre, motivoFin, penso ? ", estuvo pensando" : "");
    registrarLargo("[IA] Inicio de la respuesta:", body, 600);
    return -1;
  }
  registrarLargo("[IA] Texto del modelo:", texto, 300);

  // 5) Leer {"mano":"...","p":0.9,"d":"..."}
  char mano[24] = "";
  if (!extraerCadena(texto, "mano", mano, sizeof(mano))) {
    snprintf(msg, nmsg, "%s no respondio en JSON", nombre);
    return -1;
  }
  for (char *c = mano; *c; c++) *c = tolower((unsigned char)*c);
  float p = 0.8f;
  leerNumero(texto, "p", &p);
  if (p > 1.0f) p /= 100.0f;          // por si responde en porcentaje
  desc[0] = 0;
  extraerCadena(texto, "d", desc, ndesc);
  *conf = p;

  int j = J_NADA;
  if (strstr(mano, "piedra"))      j = J_PIEDRA;
  else if (strstr(mano, "papel"))  j = J_PAPEL;
  else if (strstr(mano, "tijera")) j = J_TIJERA;
  if (j != J_NADA && p < CONFIANZA_MINIMA) {
    registrarLog("[IA] La IA dice %s pero solo con %d%% de confianza: cuenta como 'no vi tu mano'",
                 NOMBRE_JUGADA[j], (int)(p * 100 + 0.5f));
    j = J_NADA;
  }
  return j;
}

// =====================================================================
// TAREA DE IA: espera una foto de jugada, la analiza y avisa a loop()
// =====================================================================
void tareaIA(void *arg) {
  uint8_t *jpg = (uint8_t *)ps_malloc(JPEG_MAX);
  char msg[96], desc[64];

  reservarSocket();
  registrarLog("[RED] Conexion reservada para la IA: %s", socketReservado >= 0 ? "si" : "NO (no habia libres)");
  uint32_t ultimaReserva = millis();
  for (;;) {
    if (!pedidoAnalisis || !jpg) {
      // Si no se pudo reservar (o se uso), reintenta cada segundo
      if (socketReservado < 0 && millis() - ultimaReserva > 1000) {
        ultimaReserva = millis();
        reservarSocket();
      }
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    pedidoAnalisis = false;

    size_t len = 0;
    xSemaphoreTake(mutexJpeg, portMAX_DELAY);
    len = lenFoto;
    if (len) memcpy(jpg, bufFoto, len);
    xSemaphoreGive(mutexJpeg);

    xSemaphoreTake(mutexEstado, portMAX_DELAY);
    snprintf(estadoIA, sizeof(estadoIA), "Enviando foto a %s...", nombreProveedor(proveedorIA));
    xSemaphoreGive(mutexEstado);

    uint32_t t0 = millis();
    float conf = 0;
    int j = -1;
    msg[0] = 0;
    for (int intento = 0; intento < 2; intento++) {
      desc[0] = 0;
      j = len ? analizarMano(jpg, len, &conf, desc, sizeof(desc), msg, sizeof(msg)) : -1;
      if (!len) copiarTexto(msg, "No hay foto", sizeof(msg));
      // Solo se reintenta si el modelo rechazo la opcion "no pensar"
      if (j >= 0 || strncmp(msg, "El modelo no acepta", 19) != 0) break;
      registrarLog("[IA] %s", msg);
    }
    uint32_t duracion = millis() - t0;
    reservarSocket();          // vuelve a apartar la conexion para la proxima ronda
    xSemaphoreTake(mutexEstado, portMAX_DELAY);
    consultasIA++;
    msInferencia = duracion;
    if (j < 0) {
      snprintf(estadoIA, sizeof(estadoIA), "Error: %s", msg);
      snprintf(ultimoResultadoIA, sizeof(ultimoResultadoIA), "Error tras %.1f s: %s", duracion / 1000.0f, msg);
      copiarTexto(faseIA, "Error en la ultima consulta", sizeof(faseIA));
    } else {
      copiarTexto(estadoIA, "Lista: esperando una jugada", sizeof(estadoIA));
      snprintf(ultimoResultadoIA, sizeof(ultimoResultadoIA), "OK en %.1f s: %s (%d%%)%s%s",
               duracion / 1000.0f, NOMBRE_JUGADA[j], (int)(conf * 100 + 0.5f), desc[0] ? " - " : "", desc);
      copiarTexto(faseIA, "Esperando una jugada", sizeof(faseIA));
    }
    faseDesdeMs = millis();
    ultimoResultadoMs = millis();
    jugadaIA = j;
    confianzaIA = conf;
    copiarTexto(descripcionIA, desc, sizeof(descripcionIA));
    copiarTexto(mensajeIA, msg, sizeof(mensajeIA));
    analisisListo = true;
    iaOcupada = false;
    xSemaphoreGive(mutexEstado);
    registrarLog("[IA] Consulta #%lu -> %s", (unsigned long)(++numeroConsulta), ultimoResultadoIA);
  }
}

// =====================================================================
// PANTALLA OLED (solo se usa desde loop)
// =====================================================================
static void textoCentrado(const char *t, int y, uint8_t tam) {
  int ancho = strlen(t) * 6 * tam;
  int x = (128 - ancho) / 2;
  if (x < 0) x = 0;
  oled.setTextSize(tam);
  oled.setCursor(x, y);
  oled.print(t);
}

// Dibujo de cada jugada en un cuadro de 40x40 que empieza en (x, y).
static void dibujarIcono(uint8_t j, int x, int y) {
  if (j == J_PIEDRA) {            // puno: bloque redondeado con nudillos
    oled.fillRoundRect(x + 4, y + 8, 32, 28, 10, SSD1306_WHITE);
    for (int i = 0; i < 4; i++) oled.drawFastVLine(x + 11 + i * 6, y + 8, 9, SSD1306_BLACK);
    oled.drawFastHLine(x + 8, y + 23, 18, SSD1306_BLACK);
  } else if (j == J_PAPEL) {      // hoja con esquina doblada y renglones
    oled.drawRect(x + 7, y + 2, 26, 36, SSD1306_WHITE);
    oled.fillTriangle(x + 25, y + 2, x + 32, y + 2, x + 32, y + 9, SSD1306_BLACK);
    oled.drawLine(x + 25, y + 2, x + 32, y + 9, SSD1306_WHITE);
    oled.drawFastVLine(x + 25, y + 2, 8, SSD1306_WHITE);
    oled.drawFastHLine(x + 25, y + 9, 8, SSD1306_WHITE);
    for (int i = 0; i < 4; i++) oled.drawFastHLine(x + 11, y + 15 + i * 6, 18, SSD1306_WHITE);
  } else if (j == J_TIJERA) {     // tijeras abiertas
    oled.drawCircle(x + 10, y + 31, 6, SSD1306_WHITE);
    oled.drawCircle(x + 30, y + 31, 6, SSD1306_WHITE);
    for (int d = 0; d < 2; d++) {
      oled.drawLine(x + 14 + d, y + 26, x + 31 + d, y + 2, SSD1306_WHITE);
      oled.drawLine(x + 26 + d, y + 26, x + 9 + d, y + 2, SSD1306_WHITE);
    }
  } else {                        // signo de interrogacion
    oled.setTextSize(4);
    oled.setCursor(x + 9, y + 6);
    oled.print('?');
  }
}

// Quien gano la partida: 0 = sigue en juego, 1 = tu, 2 = RetoBot.
static uint8_t campeon() {
  if (ganaTu >= PUNTOS_PARA_GANAR) return 1;
  if (ganaBot >= PUNTOS_PARA_GANAR) return 2;
  return 0;
}

// Motivo por el que no se puede jugar ahora (NULL = todo listo).
// Se llama con mutexEstado tomado.
static const char *motivoNoListo() {
  if (errorSistema) return mensajeError;
  if (!claveApi[0]) return "Falta la clave API";
  if (WiFi.status() != WL_CONNECTED) return "Sin internet";
  if (iaOcupada) return "La IA sigue ocupada";
  return NULL;
}

// Dibuja la pantalla que corresponde al estado del juego.
// Se llama con mutexEstado tomado.
void dibujarOled() {
  ultimoDibujoMs = millis();
  if (!oledOk) return;
  char t[32];
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextWrap(false);

  switch (estadoJuego) {
    case E_CUENTA:
      textoCentrado("PIEDRA, PAPEL O...", 0, 1);
      snprintf(t, sizeof(t), "%d", cuentaActual);
      textoCentrado(t, 16, 5);
      break;

    case E_FOTO:
    case E_PENSANDO:
      dibujarIcono(jugadaBot, 0, 4);
      oled.setTextSize(1);
      oled.setCursor(46, 6);
      oled.print("RETOBOT:");
      oled.setTextSize(2);
      oled.setCursor(46, 20);
      oled.print(NOMBRE_JUGADA_MAY[jugadaBot]);
      if (estadoJuego == E_FOTO) textoCentrado("YA!  FOTO...", 52, 1);
      else {
        int puntos = (millis() / 400) % 4;
        snprintf(t, sizeof(t), "Viendo tu mano%.*s", puntos, "...");
        oled.setTextSize(1);
        oled.setCursor(10, 52);
        oled.print(t);
      }
      break;

    case E_RESULTADO:
      oled.setTextSize(1);
      oled.setCursor(0, 0);
      snprintf(t, sizeof(t), "TU:%s", jugadaTu ? NOMBRE_JUGADA_MAY[jugadaTu] : "?");
      oled.print(t);
      snprintf(t, sizeof(t), "BOT:%s", NOMBRE_JUGADA_MAY[jugadaBot]);
      oled.setCursor(128 - strlen(t) * 6, 0);
      oled.print(t);
      oled.drawFastHLine(0, 10, 128, SSD1306_WHITE);
      if (resultado != R_SIN_MANO && campeon()) {          // fin de la partida
        textoCentrado("FIN DE LA PARTIDA", 14, 1);
        textoCentrado(campeon() == 1 ? "CAMPEON!" : "GANE YO!", 25, 2);
      }
      else if (resultado == R_GANA_TU)  textoCentrado("GANASTE!", 18, 2);
      else if (resultado == R_GANA_BOT) textoCentrado("GANE YO!", 18, 2);
      else if (resultado == R_EMPATE)   textoCentrado("EMPATE", 18, 2);
      else { textoCentrado("No vi tu mano", 16, 1); textoCentrado("Ronda sin contar", 28, 1); }
      oled.drawFastHLine(0, 42, 128, SSD1306_WHITE);
      snprintf(t, sizeof(t), "TU %lu  BOT %lu  EMP %lu",
               (unsigned long)ganaTu, (unsigned long)ganaBot, (unsigned long)empates);
      textoCentrado(t, 50, 1);
      break;

    case E_ERROR:
      textoCentrado("UPS!", 0, 2);
      oled.setTextSize(1);
      oled.setTextWrap(true);
      oled.setCursor(0, 20);
      oled.print(mensajeJuego);
      oled.setTextWrap(false);
      break;

    default: {   // E_ESPERA
      uint8_t c = campeon();
      if (c) textoCentrado(c == 1 ? "FIN: GANASTE!" : "FIN: GANO RETOBOT", 0, 1);
      else {
        snprintf(t, sizeof(t), "RETOBOT AI - A %lu", (unsigned long)PUNTOS_PARA_GANAR);
        textoCentrado(t, 0, 1);
      }
      oled.drawFastHLine(0, 10, 128, SSD1306_WHITE);
      oled.setTextSize(1);
      oled.setCursor(4, 16);
      oled.print("TU");
      oled.setCursor(128 - 4 - 18, 16);
      oled.print("BOT");
      snprintf(t, sizeof(t), "%lu-%lu", (unsigned long)ganaTu, (unsigned long)ganaBot);
      textoCentrado(t, 20, strlen(t) <= 5 ? 3 : 2);
      const char *no = motivoNoListo();
      if (no) {
        char corto[22];
        copiarTexto(corto, no, sizeof(corto));
        textoCentrado(corto, 54, 1);
      } else {
        textoCentrado(c ? "Pulsa: nueva partida" : "Pulsa el boton!", 54, 1);
      }
      break;
    }
  }
  oled.display();
}

// =====================================================================
// JUEGO (se llama desde loop con mutexEstado tomado)
// =====================================================================
static uint8_t quienGana(uint8_t tu, uint8_t bot) {
  if (tu == bot) return R_EMPATE;
  if ((tu == J_PIEDRA && bot == J_TIJERA) || (tu == J_PAPEL && bot == J_PIEDRA) ||
      (tu == J_TIJERA && bot == J_PAPEL)) return R_GANA_TU;
  return R_GANA_BOT;
}

static void ponerEstado(uint8_t e) {
  estadoJuego = e;
  estadoDesdeMs = millis();
}

void cargarMarcador() {
  prefsMarcador.begin(NVS_NOMBRE, true);
  ganaTu   = prefsMarcador.getUInt("ppt_tu", 0);
  ganaBot  = prefsMarcador.getUInt("ppt_bot", 0);
  empates  = prefsMarcador.getUInt("ppt_emp", 0);
  partidas = prefsMarcador.getUInt("ppt_part", 0);
  titulosTu  = prefsMarcador.getUInt("ppt_ttu", 0);
  titulosBot = prefsMarcador.getUInt("ppt_tbot", 0);
  prefsMarcador.end();
}

void guardarMarcador() {
  prefsMarcador.begin(NVS_NOMBRE, false);
  prefsMarcador.putUInt("ppt_tu", ganaTu);
  prefsMarcador.putUInt("ppt_bot", ganaBot);
  prefsMarcador.putUInt("ppt_emp", empates);
  prefsMarcador.putUInt("ppt_part", partidas);
  prefsMarcador.putUInt("ppt_ttu", titulosTu);
  prefsMarcador.putUInt("ppt_tbot", titulosBot);
  prefsMarcador.end();
}

// Pulsador a GND con pull-up interna: suelto = HIGH, presionado = LOW.
void leerBoton() {
  static bool anterior = HIGH;
  static uint32_t cambioMs = 0;
  bool lectura = digitalRead(PIN_BOTON);
  if (lectura != anterior) { anterior = lectura; cambioMs = millis(); }
  if (millis() - cambioMs > 30 && lectura != botonEstable) {   // antirrebote de 30 ms
    botonEstable = lectura;
    if (botonEstable == LOW) {
      pedidoJugar = true;
      registrarLog("[BOTON] Pulsado");
    }
  }
}

void actualizarJuego() {
  uint32_t ahora = millis();

  if (pedidoReiniciarMarcador) {
    pedidoReiniciarMarcador = false;
    ganaTu = ganaBot = empates = partidas = 0;
    titulosTu = titulosBot = 0;
    numeroRonda = 0;
    jugadaTu = jugadaBot = J_NADA;
    resultado = R_NINGUNO;
    descripcionMano[0] = 0;
    guardarMarcador();
    registrarLog("[JUEGO] Todo reiniciado: marcador, rondas y partidas ganadas en 0");
    if (estadoJuego == E_RESULTADO || estadoJuego == E_ERROR || estadoJuego == E_ESPERA) {
      copiarTexto(mensajeJuego, "Presiona el boton para jugar", sizeof(mensajeJuego));
      ponerEstado(E_ESPERA);
      dibujarOled();
    }
  }

  if (pedidoJugar) {
    pedidoJugar = false;
    uint8_t e = estadoJuego;
    if (e == E_CUENTA || e == E_FOTO || e == E_PENSANDO) {
      registrarLog("[JUEGO] Ya hay una ronda en curso");
    } else {
      const char *no = motivoNoListo();
      if (no) {
        if (!strcmp(no, "Sin internet"))
          snprintf(mensajeJuego, sizeof(mensajeJuego), "Sin internet. Conecta el Wi-Fi en 192.168.4.1");
        else if (!strcmp(no, "Falta la clave API"))
          snprintf(mensajeJuego, sizeof(mensajeJuego), "Falta la clave API. Ponla en 192.168.4.1");
        else
          copiarTexto(mensajeJuego, no, sizeof(mensajeJuego));
        ponerEstado(E_ERROR);
        registrarLog("[JUEGO] No se puede jugar: %s", mensajeJuego);
      } else {
        if (campeon()) {               // la partida anterior ya termino: empieza otra
          ganaTu = ganaBot = empates = partidas = 0;
          guardarMarcador();
          registrarLog("[JUEGO] Nueva partida: marcador en 0 (gana el primero a %lu)", (unsigned long)PUNTOS_PARA_GANAR);
        }
        numeroRonda++;
        cuentaActual = 3;
        jugadaTu = J_NADA;
        resultado = R_NINGUNO;
        copiarTexto(mensajeJuego, "3...", sizeof(mensajeJuego));
        ponerEstado(E_CUENTA);
        registrarLog("[JUEGO] Ronda %lu: 3, 2, 1...", (unsigned long)numeroRonda);
      }
      dibujarOled();
    }
    return;
  }

  switch (estadoJuego) {
    case E_CUENTA: {
      int c = 3 - (int)((ahora - estadoDesdeMs) / CUENTA_PASO_MS);
      if (c >= 1 && c != cuentaActual) {
        cuentaActual = c;
        snprintf(mensajeJuego, sizeof(mensajeJuego), "%d...", c);
        dibujarOled();
      }
      if (c <= 0) {
        jugadaBot = 1 + esp_random() % 3;    // RetoBot elige al azar
        jugadaBotDesdeMs = ahora;
        if (FLASH_EN_FOTO) digitalWrite(PIN_FLASH, HIGH);
        snprintf(mensajeJuego, sizeof(mensajeJuego), "RetoBot eligio %s. Tomando la foto...", NOMBRE_JUGADA_MAY[jugadaBot]);
        ponerEstado(E_FOTO);
        registrarLog("[JUEGO] RetoBot elige %s", NOMBRE_JUGADA_MAY[jugadaBot]);
        dibujarOled();
      }
      break;
    }

    case E_FOTO:
      if (ahora - estadoDesdeMs >= FOTO_RETRASO_MS) {
        bool ok = camaraLista && tomarFotoJugada();
        if (FLASH_EN_FOTO) digitalWrite(PIN_FLASH, LOW);
        if (!ok) {
          copiarTexto(mensajeJuego, "No se pudo tomar la foto", sizeof(mensajeJuego));
          ponerEstado(E_ERROR);
          registrarLog("[JUEGO] %s", mensajeJuego);
        } else {
          analisisListo = false;
          iaOcupada = true;
          pedidoAnalisis = true;
          snprintf(mensajeJuego, sizeof(mensajeJuego), "RetoBot eligio %s. La IA esta viendo tu mano...", NOMBRE_JUGADA_MAY[jugadaBot]);
          ponerEstado(E_PENSANDO);
          registrarLog("[JUEGO] Foto tomada (%u KB), enviando a la IA", (unsigned)((lenFoto + 1023) / 1024));
        }
        dibujarOled();
      }
      break;

    case E_PENSANDO:
      // El resultado espera a que la jugada de RetoBot lleve JUGADA_BOT_MS en pantalla
      if (analisisListo && ahora - jugadaBotDesdeMs >= JUGADA_BOT_MS) {
        analisisListo = false;
        int j = jugadaIA;
        confianzaTu = confianzaIA;
        copiarTexto(descripcionMano, descripcionIA, sizeof(descripcionMano));
        if (j < 0) {
          snprintf(mensajeJuego, sizeof(mensajeJuego), "Error de la IA: %s", mensajeIA);
          ponerEstado(E_ERROR);
          registrarLog("[JUEGO] Ronda %lu sin contar: %s", (unsigned long)numeroRonda, mensajeIA);
        } else if (j == J_NADA) {
          jugadaTu = J_NADA;
          resultado = R_SIN_MANO;
          copiarTexto(mensajeJuego, "No vi tu mano. Esta ronda no cuenta.", sizeof(mensajeJuego));
          ponerEstado(E_RESULTADO);
          registrarLog("[JUEGO] Ronda %lu: no se vio una mano clara (no cuenta)", (unsigned long)numeroRonda);
        } else {
          jugadaTu = j;
          resultado = quienGana(jugadaTu, jugadaBot);
          partidas++;
          if (resultado == R_GANA_TU) ganaTu++;
          else if (resultado == R_GANA_BOT) ganaBot++;
          else empates++;
          uint8_t c = campeon();
          if (c == 1) titulosTu++;
          else if (c == 2) titulosBot++;
          guardarMarcador();
          if (c)
            snprintf(mensajeJuego, sizeof(mensajeJuego), "%s %lu a %lu. Pulsa para una nueva partida.",
                     c == 1 ? "GANASTE LA PARTIDA!" : "RETOBOT GANA LA PARTIDA!",
                     (unsigned long)ganaTu, (unsigned long)ganaBot);
          else
            snprintf(mensajeJuego, sizeof(mensajeJuego), "Tu: %s - RetoBot: %s. %s",
                     NOMBRE_JUGADA_MAY[jugadaTu], NOMBRE_JUGADA_MAY[jugadaBot],
                     resultado == R_GANA_TU ? "Ganaste!" : (resultado == R_GANA_BOT ? "Gano RetoBot!" : "Empate!"));
          if (c) registrarLog("[JUEGO] *** FIN DE LA PARTIDA: %s %lu a %lu *** (partidas ganadas: tu %lu, RetoBot %lu)",
                              c == 1 ? "ganaste tu" : "gano RetoBot", (unsigned long)ganaTu, (unsigned long)ganaBot,
                              (unsigned long)titulosTu, (unsigned long)titulosBot);
          ponerEstado(E_RESULTADO);
          registrarLog("[JUEGO] Ronda %lu: %s | Marcador: tu %lu, RetoBot %lu, empates %lu",
                       (unsigned long)numeroRonda, mensajeJuego,
                       (unsigned long)ganaTu, (unsigned long)ganaBot, (unsigned long)empates);
        }
        dibujarOled();
      } else if (ahora - ultimoDibujoMs >= 400) {
        dibujarOled();   // animacion de los puntos
      }
      break;

    case E_RESULTADO:
    case E_ERROR:
      if (ahora - estadoDesdeMs >= RESULTADO_MS) {
        copiarTexto(mensajeJuego, campeon() ? "Partida terminada. Presiona el boton para una nueva"
                                            : "Presiona el boton para jugar", sizeof(mensajeJuego));
        ponerEstado(E_ESPERA);
        dibujarOled();
      }
      break;

    default:   // E_ESPERA: se redibuja cada segundo (por si cambia el Wi-Fi)
      if (ahora - ultimoDibujoMs >= 1000) dibujarOled();
      break;
  }
}

// =====================================================================
// WI-FI DE CASA (modo AP + estacion)
// =====================================================================
void cargarConfiguracion() {
  prefs.begin(NVS_NOMBRE, true);
  copiarTexto(wifiSsid, prefs.getString("ssid", "").c_str(), sizeof(wifiSsid));
  copiarTexto(wifiPass, prefs.getString("pass", "").c_str(), sizeof(wifiPass));
  copiarTexto(claveApi, prefs.getString("clave", CLAVE_API_CODIGO).c_str(), sizeof(claveApi));
  if (!claveApi[0]) copiarTexto(claveApi, CLAVE_API_CODIGO, sizeof(claveApi));
  const char *provInicial = claveApi[0] ? proveedorDeClave(claveApi) : PROVEEDOR_DEFECTO;
  copiarTexto(proveedorIA, prefs.getString("prov", provInicial).c_str(), sizeof(proveedorIA));
  if (!esOpenRouter(proveedorIA)) copiarTexto(proveedorIA, "deepseek", sizeof(proveedorIA));
  copiarTexto(modeloIA, prefs.getString("modelo", modeloDefecto(proveedorIA)).c_str(), sizeof(modeloIA));
  voltearVertical  = prefs.getBool("vflip", false);
  espejoHorizontal = prefs.getBool("hmirror", false);
  prefs.end();
  ajustarModelo(proveedorIA, modeloIA, sizeof(modeloIA));
}

void manejarWifi() {
  if (pedidoConectar) {
    pedidoConectar = false;
    WiFi.disconnect();
    delay(50);
    if (wifiSsid[0]) {
      WiFi.begin(wifiSsid, wifiPass[0] ? wifiPass : NULL);
      intentandoWifi = true;
      inicioIntentoWifi = millis();
      snprintf(estadoWifi, sizeof(estadoWifi), "Conectando a %s...", wifiSsid);
      registrarLog("[WIFI] Conectando a %s", wifiSsid);
    } else {
      intentandoWifi = false;
      copiarTexto(estadoWifi, "Sin red guardada", sizeof(estadoWifi));
    }
    return;
  }

  // (los primeros 2 s tras pedir conexion el estado puede ser el de la red anterior)
  bool recienPedido = intentandoWifi && millis() - inicioIntentoWifi < 2000;
  if (WiFi.status() == WL_CONNECTED && !recienPedido) {
    if (intentandoWifi || strncmp(estadoWifi, "Conectado", 9) != 0) {
      intentandoWifi = false;
      snprintf(estadoWifi, sizeof(estadoWifi), "Conectado a %s", wifiSsid);
      registrarLog("[WIFI] Conectado a %s. IP en casa: http://%s/  (senal %d dBm)", wifiSsid,
                   WiFi.localIP().toString().c_str(), WiFi.RSSI());
      if (!mdnsIniciado && MDNS.begin(NOMBRE_LOCAL)) {
        MDNS.addService("http", "tcp", 80);
        mdnsIniciado = true;
      }
    }
    return;
  }
  if (recienPedido) return;

  // Si no conecta en 20 s se deja de intentar (reintentar sin parar
  // molesta a la red propia RetoBotAI). Nuevo intento cada 60 s.
  if (intentandoWifi && millis() - inicioIntentoWifi > 20000) {
    WiFi.disconnect();
    intentandoWifi = false;
    ultimoFalloWifi = millis();
    snprintf(estadoWifi, sizeof(estadoWifi), "No se pudo conectar a %s", wifiSsid);
    registrarLog("[WIFI] No se pudo conectar a %s (reintento en 60 s)", wifiSsid);
  } else if (!intentandoWifi && wifiSsid[0] && millis() - ultimoFalloWifi > 60000) {
    pedidoConectar = true;
  } else if (!intentandoWifi && wifiSsid[0] && strncmp(estadoWifi, "Conectado", 9) == 0) {
    snprintf(estadoWifi, sizeof(estadoWifi), "Se perdio la conexion con %s", wifiSsid);
    registrarLog("[WIFI] Se perdio la conexion con %s", wifiSsid);
    ultimoFalloWifi = millis() - 50000;   // reintenta en ~10 s
  }
}

// =====================================================================
// SERVIDOR WEB
// =====================================================================
static esp_err_t enviarTexto(httpd_req_t *req, const char *tipo, const char *txt) {
  httpd_resp_set_type(req, tipo);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, txt, strlen(txt));
}

static esp_err_t manejarPagina(httpd_req_t *req) {
  return enviarTexto(req, "text/html; charset=utf-8", PAGINA_HTML);
}

static esp_err_t manejarEstado(httpd_req_t *req) {
  const size_t N = 4096;
  char *b = (char *)malloc(N);
  if (!b) return httpd_resp_send_500(req);
  size_t k = 0;

  bool staOk = WiFi.status() == WL_CONNECTED;
  String ipCasa = staOk ? WiFi.localIP().toString() : String("");
  int rssi = staOk ? WiFi.RSSI() : 0;

  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  k = agregar(b, N, k, "{\"ok\":%s,\"error\":\"", errorSistema ? "false" : "true");
  k = agregarJson(b, N, k, errorSistema ? mensajeError : "");
  k = agregar(b, N, k, "\",\"uptime\":%lu,", (unsigned long)(millis() / 1000));

  // Juego
  const char *no = motivoNoListo();
  k = agregar(b, N, k,
    "\"juego\":{\"estado\":\"%s\",\"cuenta\":%d,\"tu\":\"%s\",\"bot\":\"%s\",\"res\":%u,\"conf\":%.2f,"
    "\"ganaTu\":%lu,\"ganaBot\":%lu,\"empates\":%lu,\"partidas\":%lu,\"ronda\":%lu,\"foto\":%lu,\"desc\":\"",
    NOMBRE_ESTADO[estadoJuego], cuentaActual, NOMBRE_JUGADA[jugadaTu], NOMBRE_JUGADA[jugadaBot],
    resultado, confianzaTu, (unsigned long)ganaTu, (unsigned long)ganaBot, (unsigned long)empates,
    (unsigned long)partidas, (unsigned long)numeroRonda, (unsigned long)secuenciaFoto);
  k = agregarJson(b, N, k, descripcionMano);
  k = agregar(b, N, k, "\",\"msg\":\"");
  k = agregarJson(b, N, k, mensajeJuego);
  k = agregar(b, N, k, "\",\"noListo\":\"");
  k = agregarJson(b, N, k, no ? no : "");
  k = agregar(b, N, k, "\",\"oled\":%s,\"meta\":%lu,\"campeon\":%u,\"titTu\":%lu,\"titBot\":%lu},",
              oledOk ? "true" : "false", (unsigned long)PUNTOS_PARA_GANAR, campeon(),
              (unsigned long)titulosTu, (unsigned long)titulosBot);

  // Camara
  k = agregar(b, N, k, "\"cam\":{\"vf\":%s,\"hm\":%s},",
              voltearVertical ? "true" : "false", espejoHorizontal ? "true" : "false");

  // Wi-Fi
  k = agregar(b, N, k, "\"wifi\":{\"ap\":\"%s\",\"apIp\":\"%s\",\"sta\":%s,\"ssid\":\"",
              AP_SSID, WiFi.softAPIP().toString().c_str(), staOk ? "true" : "false");
  k = agregarJson(b, N, k, wifiSsid);
  k = agregar(b, N, k, "\",\"ip\":\"%s\",\"rssi\":%d,\"local\":\"%s.local\",\"estado\":\"",
              ipCasa.c_str(), rssi, NOMBRE_LOCAL);
  k = agregarJson(b, N, k, estadoWifi);
  k = agregar(b, N, k, "\"},");

  // IA
  k = agregar(b, N, k, "\"ia\":{\"motor\":\"%s (nube)\",\"prov\":\"%s\",\"clave\":%s,\"consultas\":%lu,\"ms\":%d,\"modelo\":\"",
              nombreProveedor(proveedorIA), proveedorIA, claveApi[0] ? "true" : "false",
              (unsigned long)consultasIA, msInferencia);
  k = agregarJson(b, N, k, modeloIA);
  k = agregar(b, N, k, "\",\"estado\":\"");
  k = agregarJson(b, N, k, estadoIA);
  k = agregar(b, N, k, "\",\"fase\":\"");
  k = agregarJson(b, N, k, faseIA);
  k = agregar(b, N, k, "\",\"faseSeg\":%lu,\"ultimo\":\"", (unsigned long)((millis() - faseDesdeMs) / 1000));
  k = agregarJson(b, N, k, ultimoResultadoIA);
  k = agregar(b, N, k, "\",\"ultimoHace\":%ld,\"http\":%d,\"kb\":%d,\"ram\":%u}}",
              ultimoResultadoMs ? (long)((millis() - ultimoResultadoMs) / 1000) : -1L,
              ultimoCodigoHttp, ultimoKbFoto,
              (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
  xSemaphoreGive(mutexEstado);

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  esp_err_t r = httpd_resp_send(req, b, k);
  free(b);
  return r;
}

static esp_err_t manejarControl(httpd_req_t *req) {
  char q[96], var[24], val[16];
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
      httpd_query_key_value(q, "var", var, sizeof(var)) != ESP_OK ||
      httpd_query_key_value(q, "val", val, sizeof(val)) != ESP_OK) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Parametros invalidos");
    return ESP_FAIL;
  }
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  if (!strcmp(var, "jugar")) {
    pedidoJugar = true;
    registrarLog("[CONTROL] Jugar desde la pagina");
  } else if (!strcmp(var, "reiniciar")) {
    pedidoReiniciarMarcador = true;
  } else if (!strcmp(var, "vflip") || !strcmp(var, "hmirror")) {
    bool vertical = !strcmp(var, "vflip");
    bool on = atoi(val) != 0;
    if (vertical) voltearVertical = on; else espejoHorizontal = on;
    sensor_t *s = camaraLista ? esp_camera_sensor_get() : NULL;
    if (s) { if (vertical) s->set_vflip(s, on ? 1 : 0); else s->set_hmirror(s, on ? 1 : 0); }
    prefs.begin(NVS_NOMBRE, false);
    prefs.putBool(vertical ? "vflip" : "hmirror", on);
    prefs.end();
    registrarLog("[CONTROL] %s: %s", vertical ? "Voltear vertical" : "Espejo horizontal", on ? "SI" : "no");
  }
  xSemaphoreGive(mutexEstado);
  return enviarTexto(req, "text/plain", "OK");
}

// Lee el cuerpo de un POST (formulario) en buf.
static bool leerCuerpo(httpd_req_t *req, char *buf, size_t n) {
  if (req->content_len >= n) return false;
  size_t leido = 0;
  while (leido < req->content_len) {
    int r = httpd_req_recv(req, buf + leido, req->content_len - leido);
    if (r <= 0) return false;
    leido += r;
  }
  buf[leido] = 0;
  return true;
}

static bool campo(const char *cuerpo, const char *clave, char *out, size_t n) {
  if (httpd_query_key_value(cuerpo, clave, out, n) != ESP_OK) { out[0] = 0; return false; }
  decodificarUrl(out);
  return true;
}

// Lista de redes Wi-Fi. ?nuevo=1 inicia una busqueda nueva.
static esp_err_t manejarRedes(httpd_req_t *req) {
  char q[32], v[4];
  bool nuevo = httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
               httpd_query_key_value(q, "nuevo", v, sizeof(v)) == ESP_OK;
  int n = WiFi.scanComplete();
  if (nuevo && n != WIFI_SCAN_RUNNING) {
    WiFi.scanDelete();
    WiFi.scanNetworks(true, false);
    return enviarTexto(req, "application/json", "{\"buscando\":true}");
  }
  if (n == WIFI_SCAN_RUNNING) return enviarTexto(req, "application/json", "{\"buscando\":true}");
  if (n == WIFI_SCAN_FAILED) {
    WiFi.scanNetworks(true, false);
    return enviarTexto(req, "application/json", "{\"buscando\":true}");
  }

  const size_t N = 4096;
  char *b = (char *)malloc(N);
  if (!b) return httpd_resp_send_500(req);
  size_t k = agregar(b, N, 0, "{\"buscando\":false,\"redes\":[");
  bool primero = true;
  for (int i = 0; i < n && i < 40; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool repetida = false;                       // misma red en varios puntos
    for (int j = 0; j < i; j++) if (WiFi.SSID(j) == s) { repetida = true; break; }
    if (repetida) continue;
    k = agregar(b, N, k, "%s{\"s\":\"", primero ? "" : ",");
    k = agregarJson(b, N, k, s.c_str());
    k = agregar(b, N, k, "\",\"r\":%d,\"c\":%s}", WiFi.RSSI(i),
                WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    primero = false;
  }
  k = agregar(b, N, k, "]}");
  httpd_resp_set_type(req, "application/json");
  esp_err_t r = httpd_resp_send(req, b, k);
  free(b);
  return r;
}

// Guarda la red de casa y se conecta.
static esp_err_t manejarWifiPost(httpd_req_t *req) {
  char cuerpo[256], ssid[33], pass[65];
  if (!leerCuerpo(req, cuerpo, sizeof(cuerpo)) || !campo(cuerpo, "ssid", ssid, sizeof(ssid)) || !ssid[0]) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Falta el nombre de la red");
    return ESP_FAIL;
  }
  campo(cuerpo, "pass", pass, sizeof(pass));
  prefs.begin(NVS_NOMBRE, false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
  copiarTexto(wifiSsid, ssid, sizeof(wifiSsid));
  copiarTexto(wifiPass, pass, sizeof(wifiPass));
  pedidoConectar = true;
  registrarLog("[WIFI] Red guardada desde la web: %s (%s)", ssid, pass[0] ? "con contrasena" : "abierta");
  return enviarTexto(req, "text/plain", "OK");
}

static esp_err_t manejarOlvidar(httpd_req_t *req) {
  prefs.begin(NVS_NOMBRE, false);
  prefs.remove("ssid");
  prefs.remove("pass");
  prefs.end();
  wifiSsid[0] = 0;
  wifiPass[0] = 0;
  pedidoConectar = true;     // desconecta y queda sin red
  registrarLog("[WIFI] Red de casa olvidada");
  return enviarTexto(req, "text/plain", "OK");
}

// Configuracion de la IA (la clave nunca se devuelve a la pagina).
static esp_err_t manejarIaPost(httpd_req_t *req) {
  char cuerpo[512], clave[200], modelo[48], borrar[4], prov[16];
  if (!leerCuerpo(req, cuerpo, sizeof(cuerpo))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Datos invalidos");
    return ESP_FAIL;
  }
  campo(cuerpo, "clave", clave, sizeof(clave));
  campo(cuerpo, "modelo", modelo, sizeof(modelo));
  campo(cuerpo, "borrar", borrar, sizeof(borrar));
  campo(cuerpo, "prov", prov, sizeof(prov));
  // Una clave nueva decide el proveedor (sk-or- = OpenRouter)
  if (clave[0]) copiarTexto(prov, proveedorDeClave(clave), sizeof(prov));

  prefs.begin(NVS_NOMBRE, false);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  if (borrar[0] == '1') { claveApi[0] = 0; prefs.remove("clave"); }
  else if (clave[0])    { copiarTexto(claveApi, clave, sizeof(claveApi)); prefs.putString("clave", clave); }
  if (prov[0]) {
    copiarTexto(proveedorIA, esOpenRouter(prov) ? "openrouter" : "deepseek", sizeof(proveedorIA));
    prefs.putString("prov", proveedorIA);
  }
  if (modelo[0]) copiarTexto(modeloIA, modelo, sizeof(modeloIA));
  ajustarModelo(proveedorIA, modeloIA, sizeof(modeloIA));
  prefs.putString("modelo", modeloIA);
  registrarLog("[CONFIG] IA guardada: proveedor %s, modelo %s, clave %s",
               nombreProveedor(proveedorIA), modeloIA,
               borrar[0] == '1' ? "BORRADA" : (clave[0] ? "nueva" : (claveApi[0] ? "sin cambios" : "FALTA")));
  xSemaphoreGive(mutexEstado);
  prefs.end();
  memset(clave, 0, sizeof(clave));
  memset(cuerpo, 0, sizeof(cuerpo));
  return enviarTexto(req, "text/plain", "OK");
}

// Historial: /log?desde=N devuelve las lineas nuevas.
// Primera linea "#<siguiente>" y despues una linea por evento.
static esp_err_t manejarLog(httpd_req_t *req) {
  char q[32], v[12];
  uint32_t desde = 0;
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
      httpd_query_key_value(q, "desde", v, sizeof(v)) == ESP_OK) desde = strtoul(v, NULL, 10);
  uint32_t fin = secuenciaLog;
  if (desde > fin) desde = 0;                                  // la placa se reinicio
  if (fin - desde > LOG_LINEAS) desde = fin - LOG_LINEAS;      // solo quedan las ultimas
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  char linea[LOG_ANCHO + 2];
  int n = snprintf(linea, sizeof(linea), "#%lu\n", (unsigned long)fin);
  if (httpd_resp_send_chunk(req, linea, n) != ESP_OK) return ESP_FAIL;
  for (uint32_t i = desde; i < fin && bufLog; i++) {
    xSemaphoreTake(mutexLog, portMAX_DELAY);
    strncpy(linea, bufLog + (i % LOG_LINEAS) * LOG_ANCHO, LOG_ANCHO);
    xSemaphoreGive(mutexLog);
    linea[LOG_ANCHO] = 0;
    n = strlen(linea);
    linea[n++] = '\n';
    if (httpd_resp_send_chunk(req, linea, n) != ESP_OK) return ESP_FAIL;
  }
  return httpd_resp_send_chunk(req, NULL, 0);
}

// Envia una copia de un JPEG (el ultimo cuadro o la foto de la jugada).
static esp_err_t enviarJpeg(httpd_req_t *req, bool fotoJugada) {
  uint8_t *copia = (uint8_t *)ps_malloc(JPEG_MAX);
  if (!copia) return httpd_resp_send_500(req);
  size_t len = 0;
  xSemaphoreTake(mutexJpeg, portMAX_DELAY);
  len = fotoJugada ? lenFoto : lenJpeg;
  if (len) memcpy(copia, fotoJugada ? bufFoto : bufJpeg, len);
  xSemaphoreGive(mutexJpeg);
  esp_err_t r;
  if (!len) r = httpd_resp_send_404(req);
  else {
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    r = httpd_resp_send(req, (const char *)copia, len);
  }
  free(copia);
  return r;
}
static esp_err_t manejarCaptura(httpd_req_t *req) { return enviarJpeg(req, false); }
static esp_err_t manejarFoto(httpd_req_t *req)    { return enviarJpeg(req, true); }

void iniciarServidores() {
  // El core 1.0.6 solo tiene 10 conexiones de red (sockets/netconn) en total, y
  // las conexiones que esperan a ser aceptadas tambien gastan una. Un servidor
  // usa 3 internas (escucha, control y mensajes) + las del navegador + las que
  // esperan. Si se agotan, la placa rechaza todo ("ERR_EMPTY_RESPONSE") y la
  // IA falla al instante ("UNKNOWN ERROR CODE (0001)").
  // Por eso hay UN solo servidor (el video en vivo se pide cuadro por cuadro en
  // /captura, sin servidor aparte en el puerto 81):
  //   3 internas + 3 abiertas + 2 en espera = 8  ->  quedan 2.
  // Ademas la tarea de IA aparta una al arrancar (socketReservado).
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 8192;
  cfg.max_uri_handlers = 12;
  cfg.max_open_sockets = 3;
  cfg.backlog_conn = 2;
  cfg.lru_purge_enable = true;
  cfg.open_fn = abrirConexionFiltrada;   // descarta encabezados largos (ver filtro_http.h)

  httpd_uri_t rutas[] = {
    { "/",        HTTP_GET,  manejarPagina,   NULL },
    { "/estado",  HTTP_GET,  manejarEstado,   NULL },
    { "/control", HTTP_GET,  manejarControl,  NULL },
    { "/captura", HTTP_GET,  manejarCaptura,  NULL },
    { "/foto",    HTTP_GET,  manejarFoto,     NULL },
    { "/redes",   HTTP_GET,  manejarRedes,    NULL },
    { "/wifi",    HTTP_POST, manejarWifiPost, NULL },
    { "/olvidar", HTTP_POST, manejarOlvidar,  NULL },
    { "/ia",      HTTP_POST, manejarIaPost,   NULL },
    { "/log",     HTTP_GET,  manejarLog,      NULL },
  };
  if (httpd_start(&servidorWeb, &cfg) == ESP_OK) {
    for (size_t i = 0; i < sizeof(rutas) / sizeof(rutas[0]); i++)
      httpd_register_uri_handler(servidorWeb, &rutas[i]);
  }
}

// =====================================================================
// SETUP / LOOP
// =====================================================================
void setup() {
  pinMode(PIN_FLASH, OUTPUT);
  digitalWrite(PIN_FLASH, LOW);
  pinMode(PIN_BOTON, INPUT_PULLUP);

  Serial.begin(115200);
  delay(200);
  mutexLog = xSemaphoreCreateMutex();
  if (psramFound()) {
    bufLog = (char *)ps_malloc(LOG_LINEAS * LOG_ANCHO);
    if (bufLog) memset(bufLog, 0, LOG_LINEAS * LOG_ANCHO);
  }
  Serial.println();
  Serial.println("=========================================");
  Serial.println(" RETOBOT AI - Piedra, papel o tijera");
  Serial.println(" Tu contra la inteligencia artificial.");
  Serial.println(" Autor: Programador Novato");
  Serial.println("=========================================");
  int motivoReinicio = (int)esp_reset_reason();
  registrarLog("[SISTEMA] RetoBot AI iniciado (motivo del reinicio: %d = %s)",
               motivoReinicio, textoMotivoReinicio(motivoReinicio));
  if (motivoReinicio != ESP_RST_POWERON && magiaPasoRtc == MAGIA_PASO && pasoRtc[0])
    registrarLog("[SISTEMA] Antes del reinicio estaba en: %s", pasoRtc);
  marcarPaso("Arranque");

  mutexEstado = xSemaphoreCreateMutex();
  mutexJpeg = xSemaphoreCreateMutex();

  // 1) Pantalla OLED (I2C en IO15/IO14)
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  Wire.setClock(400000);
  // oled.begin() siempre devuelve true aunque no haya pantalla: primero se
  // pregunta en el bus I2C quien responde (0x3C o 0x3D).
  uint8_t dirOled = 0;
  char encontrados[64] = "";
  size_t ke = 0;
  for (uint8_t d = 1; d < 127; d++) {
    Wire.beginTransmission(d);
    if (Wire.endTransmission() == 0) {
      ke += snprintf(encontrados + ke, sizeof(encontrados) - ke, "%s0x%02X", ke ? ", " : "", d);
      if (ke >= sizeof(encontrados)) ke = sizeof(encontrados) - 1;
      if (d == OLED_DIRECCION || (!dirOled && (d == 0x3C || d == 0x3D))) dirOled = d;
    }
  }
  registrarLog("[OLED] Dispositivos I2C en SDA=IO%d, SCL=IO%d: %s", PIN_OLED_SDA, PIN_OLED_SCL,
               ke ? encontrados : "NINGUNO (revisa cables, VCC=3V3 y GND)");
  oledOk = dirOled && oled.begin(SSD1306_SWITCHCAPVCC, dirOled, true, false);
  if (oledOk) {
    oled.clearDisplay();
    oled.setTextColor(SSD1306_WHITE);
    textoCentrado("RETOBOT", 8, 2);
    textoCentrado("AI", 28, 2);
    textoCentrado("Iniciando...", 52, 1);
    oled.display();
    registrarLog("[OLED] Pantalla lista (SDA=IO%d, SCL=IO%d, direccion 0x%02X)", PIN_OLED_SDA, PIN_OLED_SCL, dirOled);
  } else if (ke) {
    registrarLog("[OLED] Hay algo en I2C pero no en 0x3C ni 0x3D: puede que SDA y SCL esten al reves o que no sea una OLED SSD1306");
  } else {
    registrarLog("[OLED] No responde ninguna pantalla: revisa VCC->3V3, GND->GND, SDA->IO15, SCL->IO14 "
                 "y que los pines de tu OLED esten en el orden que dice su serigrafia (algunas son VCC-GND, otras GND-VCC)");
  }

  // 2) Pulsador
  botonEstable = digitalRead(PIN_BOTON);
  if (botonEstable == LOW)
    registrarLog("[BOTON] IO13 esta en BAJO al arrancar: si no lo estas presionando, quita cualquier resistencia de IO13 a GND");
  else
    registrarLog("[BOTON] Pulsador listo en IO%d (presionado = GND)", PIN_BOTON);

  // 3) Memoria
  bool memoriaOk = false;
  if (!psramFound()) {
    errorDeSistema("PSRAM no encontrada (activa PSRAM)");
  } else {
    bufJpeg = (uint8_t *)ps_malloc(JPEG_MAX);
    bufFoto = (uint8_t *)ps_malloc(JPEG_MAX);
    bufCuerpo = (char *)ps_malloc(CUERPO_MAX);
    bufResp = (char *)ps_malloc(RESP_MAX);
    memoriaOk = bufJpeg && bufFoto && bufCuerpo && bufResp;
    if (!memoriaOk) errorDeSistema("Sin memoria PSRAM");
  }

  // 4) Configuracion guardada + Wi-Fi (red propia + red de casa)
  cargarConfiguracion();
  cargarMarcador();
  registrarLog("[JUEGO] Marcador guardado: tu %lu, RetoBot %lu, empates %lu (%lu rondas). Partidas ganadas: tu %lu, RetoBot %lu",
               (unsigned long)ganaTu, (unsigned long)ganaBot, (unsigned long)empates, (unsigned long)partidas,
               (unsigned long)titulosTu, (unsigned long)titulosBot);
  WiFi.persistent(false);          // la red de casa la guarda este programa (NVS_NOMBRE)
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  WiFi.setSleep(false);
  registrarLog("[WIFI] Red propia %s lista -> http://%s/", AP_SSID, WiFi.softAPIP().toString().c_str());
  if (wifiSsid[0]) pedidoConectar = true;
  registrarLog("[IA] Proveedor %s, modelo %s, clave %s",
               nombreProveedor(proveedorIA), modeloIA, claveApi[0] ? "configurada" : "FALTA");

  // 5) Camara, servidor y tarea de IA
  if (memoriaOk) {
    camaraLista = iniciarCamara();
    if (camaraLista) errorSistema = false;
  }
  ultimoIntentoCamara = millis();
  iniciarServidores();
  // Nucleo 1: la verificacion TLS puede tardar segundos sin pausa.
  if (memoriaOk) xTaskCreatePinnedToCore(tareaIA, "tareaIA", 16384, NULL, 1, NULL, 1);

  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  ponerEstado(E_ESPERA);
  dibujarOled();
  xSemaphoreGive(mutexEstado);
}

void loop() {
  manejarWifi();
  leerBoton();

  if (mutexEstado) {
    xSemaphoreTake(mutexEstado, portMAX_DELAY);
    actualizarJuego();
    xSemaphoreGive(mutexEstado);
  }

  if (!bufJpeg) { delay(200); return; }

  uint32_t ahora = millis();
  if (!camaraLista) {
    if (ahora - ultimoIntentoCamara > 5000) {
      ultimoIntentoCamara = ahora;
      esp_camera_deinit();
      camaraLista = iniciarCamara();
      if (camaraLista) errorSistema = false;
    }
  } else if (estadoJuego != E_FOTO && ahora - ultimaCapturaMs >= INTERVALO_CAPTURA_MS) {
    ultimaCapturaMs = ahora;
    if (capturarCuadro()) {
      fallosSeguidos = 0;
      if (errorSistema) errorSistema = false;
    } else if (++fallosSeguidos >= 10) {
      errorDeSistema("La camara dejo de enviar imagenes");
      camaraLista = false;
      fallosSeguidos = 0;
    }
  }
  delay(10);
}
