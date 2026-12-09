# RETOBOT AI

**Piedra, papel o tijera con ESP32-CAM: tú contra la inteligencia artificial.**

Autor: Programador Novato

![Conexiones de la pantalla OLED en IO15/IO14 y el pulsador en IO13](conexiones.png)

_Diagrama de conexiones. Versión para imprimir: [conexiones.html](conexiones.html) (tamaño carta horizontal)._

![Montaje en protoboard: ESP32-CAM sobre el canal central, OLED, pulsador y fuente](conexiones_protoboard.png)

_Montaje en protoboard. Versión para imprimir: [conexiones_protoboard.html](conexiones_protoboard.html)._

Presionas el **pulsador** y la **pantalla OLED** cuenta **3, 2, 1**. Al llegar a 0, RetoBot muestra su jugada (piedra, papel o tijera, elegida al azar) y la ESP32-CAM toma una **foto de tu mano**. La foto va a la **IA de visión de DeepSeek** (u OpenRouter), que dice qué pusiste. La pantalla muestra quién ganó y lleva el **marcador**: tus victorias, las de RetoBot y los empates.

La ESP32-CAM también crea su propia red Wi-Fi, **RetoBotAI**, y sirve una aplicación web en **http://192.168.4.1/**. Ahí ves el marcador, la foto de cada jugada y el video en vivo, conectas la placa al Wi-Fi de casa y configuras la IA.

---

## 1. Hardware

| Componente | Uso |
|---|---|
| ESP32-CAM AI Thinker + cámara OV2640 | Cámara, Wi-Fi y juego |
| Pantalla OLED SSD1306 0.96" I2C (128×64) | Cuenta regresiva, jugada de RetoBot, resultado y marcador |
| Pulsador (botón de 2 o 4 patas) | Empieza cada ronda |
| Fuente externa de 5 V / 2 A | Alimentación |
| Cables Dupont | Conexiones |

## 2. Conexiones

```
OLED  VCC ── 3V3 de la ESP32-CAM
OLED  GND ── GND
OLED  SCL ── IO14
OLED  SDA ── IO15

Pulsador:  IO13 ──[ botón ]── GND      (sin resistencia: usa la pull-up interna)

Fuente 5 V / 2 A:  +5V → pin 5V de la ESP32-CAM,  GND → GND (común)
```

- **La OLED va a 3V3**, no a 5 V. Así las líneas SDA y SCL no reciben 5 V.
- **Quita la resistencia de 10 kΩ de IO13 a GND** si la tenías del proyecto del láser. Con ella el pin siempre lee "presionado". Si al arrancar IO13 está en bajo, el historial lo avisa.
- **No uses la ranura microSD:** comparte los pines IO13, IO14 e IO15.
- Si la pantalla no aparece, prueba la dirección `0x3D` en `OLED_DIRECCION`. La mayoría usa `0x3C`.
- Con un botón de 4 patas, usa dos patas en **diagonal**; así seguro quedan en lados distintos del interruptor.

## 3. Cómo se juega

1. Conecta la placa a internet y configura la clave de la IA (secciones 5 y 6). En la pantalla de inicio verás **TU 0-0 BOT** y *Pulsa el boton!*.
2. Presiona el **pulsador**, o **JUGAR** en la página web.
3. La OLED cuenta **3, 2, 1**, a 0,9 s por número (`CUENTA_PASO_MS`).
4. Al llegar a 0, la OLED muestra la jugada de RetoBot con su dibujo y dice **YA!**. **Pon tu mano frente a la cámara en ese momento.**
5. 0,3 s después (`FOTO_RETRASO_MS`) se toma la foto y se envía a la IA. La OLED muestra *Viendo tu mano...*.
6. La IA responde, normalmente en 2 a 5 s, y la OLED muestra:
   - lo que pusiste tú y lo que puso RetoBot,
   - **GANASTE!**, **GANE YO!** o **EMPATE**,
   - el marcador actualizado.
7. Pasados 12 s (`RESULTADO_MS`) vuelve a la pantalla de inicio. Puedes presionar el botón otra vez en cualquier momento.

**Reglas:** piedra le gana a tijera, tijera le gana a papel y papel le gana a piedra.

**Partida a 5:** gana la partida el primero que llegue a **5 puntos** (`PUNTOS_PARA_GANAR`); los empates no suman. La OLED muestra **CAMPEON!** o **GANE YO!** y la página el ganador. La siguiente vez que presiones el botón (o **NUEVA PARTIDA**) el marcador vuelve a 0-0. La página lleva la cuenta de las **partidas ganadas** por cada uno.

**Casos especiales:**
- **No vi tu mano:** la IA no ve una mano clara, o está poco segura (menos de 40 %, `CONFIANZA_MINIMA`). La ronda **no cuenta**.
- **Error de la IA:** sin saldo, sin internet o sin respuesta. La OLED muestra **UPS!** con el motivo, y la ronda no cuenta.
- **Marcador:** se guarda en la memoria de la placa y se conserva al apagarla. Se borra con **Reiniciar todo** en la página (marcador, rondas y partidas ganadas).
- **Consultas:** la IA solo se consulta **una vez por ronda**, así que solo pagas las fotos de las jugadas.

## 4. Configuración de Arduino IDE

- Placa: **AI Thinker ESP32-CAM**. La PSRAM y la partición grande ya vienen activadas en esta placa.
- Core **esp32 1.0.6** (el que tienes instalado) o 2.x.
- Librerías: **Adafruit SSD1306** y **Adafruit GFX Library**, desde el *Administrador de librerías*. Ya las tienes instaladas.
- Monitor serie a 115200 baudios.

### Ajustes (en `ESP32CAM_PIEDRA_PAPEL_TIJERAS.ino`)

| Constante | Significado |
|---|---|
| `AP_SSID` / `AP_PASSWORD` | Nombre y contraseña de la red propia |
| `PIN_BOTON`, `PIN_OLED_SDA`, `PIN_OLED_SCL` | Pines del pulsador (13) y de la pantalla (15 y 14) |
| `OLED_DIRECCION` | Dirección I2C de la pantalla (`0x3C` o `0x3D`) |
| `CUENTA_PASO_MS` | Duración de cada número de la cuenta regresiva |
| `FOTO_RETRASO_MS` | Tiempo entre que RetoBot muestra su jugada y la foto |
| `PUNTOS_PARA_GANAR` | Puntos para ganar la partida (5) |
| `JUGADA_BOT_MS` | Tiempo mínimo que la jugada de RetoBot se queda en pantalla antes del resultado |
| `RESULTADO_MS` | Cuánto tiempo se queda el resultado en pantalla |
| `CONFIANZA_MINIMA` | Por debajo de esta confianza la jugada cuenta como "no vi tu mano" |
| `FLASH_EN_FOTO` | `true` enciende el LED blanco al tomar la foto (si hay poca luz) |
| `MODELO_DEEPSEEK_DEFECTO` | Modelo inicial; luego se cambia desde la web |

## 5. Primer uso: conectar a internet

1. Alimenta la placa y conecta el celular o la PC a la red Wi-Fi **`RetoBotAI`** (contraseña `12345678`; cámbiala en `AP_PASSWORD`).
2. Abre **http://192.168.4.1/** en el navegador.
3. En **Conexión Wi-Fi** pulsa **Buscar redes**, toca la red de tu casa, escribe la contraseña y pulsa **Conectar**.
   - Al conectarse, la red RetoBotAI pasa al mismo canal que tu router, y el celular puede desconectarse un momento. Si ocurre, vuelve a conectarte a RetoBotAI.
   - La red queda guardada: al reiniciar la placa, se conecta sola.
   - Desde la red de casa también puedes entrar en la IP que muestra la página o en **http://retobot.local/**.
4. Con **Olvidar red** borras la red guardada.

> La configuración se guarda en el mismo espacio de memoria que ZombiLaser AI. Si esta placa ya tenía configurados el Wi-Fi y la clave API de ese proyecto, se conservan y no tienes que volver a escribirlos.

## 6. Configurar la IA (DeepSeek u OpenRouter)

1. Consigue una clave API. Cada foto analizada se cobra.
   - **DeepSeek directo:** **platform.deepseek.com**, en *API keys*. La clave empieza con `sk-`. Modelo: `deepseek-flash`.
   - **OpenRouter:** **openrouter.ai**, en *Keys*. La clave empieza con `sk-or-`. Modelo: `deepseek/deepseek-v4.1-flash` u otro con visión.
   - El **Proveedor** se elige solo al pegar la clave.
2. En la página, en **Inteligencia artificial**, pega la **Clave API** y pulsa **Guardar**.
   - Queda guardada en la placa y la página nunca vuelve a mostrarla.
   - Cualquiera con acceso físico a la placa podría extraerla. Usa una clave dedicada a este proyecto.
3. El cuadro de progreso muestra los 4 pasos de cada consulta: preparar la foto, conectar, enviar y recibir.

**Qué recibe la IA:** la foto de 320×240 y la instrucción de responder solo con `{"mano":"piedra|papel|tijera|nada","p":confianza,"d":"descripcion"}`. La conexión es HTTPS y verifica el certificado del servidor.

## 7. Página web

- **Marcador:** tus puntos, los de RetoBot y los empates de la partida (a 5), las partidas ganadas por cada uno y el botón **Reiniciar todo**. En el centro aparece la cuenta regresiva y luego el resultado. El botón **JUGAR** hace lo mismo que el pulsador.
- **Cámara:** video en vivo para acomodar la cámara y la mano, con las casillas *Voltear vertical* y *Espejo horizontal*. Si la cámara se ve de cabeza, activa las dos.
- **Última jugada:** la foto que se le mandó a la IA, tu jugada, la de RetoBot y lo que describió la IA con su confianza.
- **Conexión Wi-Fi** e **Inteligencia artificial:** como se explica en las secciones 5 y 6.
- **Partida:** estado de la pantalla OLED.
- **Historial:** cada ronda, cada consulta a la IA y cada error, con hora. Se puede copiar o descargar.

## 8. Rutas web

| Ruta | Función |
|---|---|
| `/` | Aplicación web |
| `/estado` | JSON con el juego, el marcador, el Wi-Fi y la IA |
| `/control?var=jugar&val=1` | Empieza una ronda (igual que el pulsador) |
| `/control?var=reiniciar&val=1` | Borra todo: marcador, rondas y partidas ganadas |
| `/control?var=vflip\|hmirror&val=0\|1` | Voltear la imagen |
| `/foto` | Foto de la última jugada (JPEG) |
| `/captura` | Último cuadro de la cámara (JPEG); la página lo pide una y otra vez para el video en vivo |
| `/redes` (`?nuevo=1`) | Busca y lista las redes Wi-Fi |
| `/wifi` (POST `ssid`, `pass`) | Guarda la red de casa y se conecta |
| `/olvidar` (POST) | Borra la red guardada |
| `/ia` (POST `clave`, `modelo`, `prov`, `borrar`) | Configura la IA |
| `/log` | Historial |

## 9. Grabar el binario completo

`ESP32CAM_PIEDRA_PAPEL_TIJERAS_completo.bin` trae todo en un solo archivo: bootloader, particiones y programa.

1. En Arduino IDE usa **Programa → Exportar binario compilado**.
2. Ejecuta `crear_bin_completo.bat`.
3. Grábalo en la dirección `0x0`:
   ```
   esptool --chip esp32 --port COM5 --baud 460800 write_flash 0x0 ESP32CAM_PIEDRA_PAPEL_TIJERAS_completo.bin
   ```
   Pon IO0 a GND antes de dar corriente; después quítalo y pulsa RESET.

## 10. Problemas comunes

| Problema | Solución |
|---|---|
| La OLED no enciende | Revisa VCC a 3V3, GND, SDA a IO15 y SCL a IO14. En la página, *Partida* dice si la encontró. Prueba `OLED_DIRECCION = 0x3D` |
| El juego empieza solo o el botón no responde | Quita la resistencia de IO13 a GND. El botón debe unir IO13 con GND al presionarlo |
| La OLED dice "Sin internet" | Conecta el Wi-Fi de casa desde http://192.168.4.1/ |
| La OLED dice "Falta la clave API" | Pega la clave en *Inteligencia artificial* y pulsa Guardar |
| Siempre dice "No vi tu mano" | Usa *Ver cámara* para encuadrar la mano y pon buena luz o `FLASH_EN_FOTO = true`. Mantén la mano quieta al llegar a 0 |
| La imagen sale de cabeza | Activa *Voltear vertical* y *Espejo horizontal* |
| "UPS!" con "Sin saldo (402)" | Recarga saldo en tu cuenta de DeepSeek u OpenRouter |
