# Oil Monitor

Monitor autónomo de temperatura y presión de aceite basado en ESP32-S3 y una pantalla TFT ST7735 de 160 × 128 píxeles. Utiliza sensores propios: del vehículo solo necesita una alimentación de 12 V bajo llave (con fusible y conversión a 5 V) y masa. No depende de la ECU ni del OBD.

**Guía completa de construcción, fotografías y montaje:** https://rodal.pages.dev/projects/oil-monitor/

**Esquema eléctrico general (SVG ampliable):** https://rodal.pages.dev/projects/oil-monitor/esquemas/oil-monitor-general.svg

## Firmware

La versión de referencia de este repositorio es `E46_TFT_Recovery_v2/E46_TFT_Recovery_v2.ino`, conservada tal como se utiliza en el montaje. Tiene `PRESS_OFFSET_PSI = 0.0` (el comentario histórico inicial menciona los 10 PSI anteriores, pero la constante efectiva es cero), buzzer desactivado y recuperación periódica del estado del controlador de pantalla por software. El programa no puede detectar si la pantalla está en blanco ni garantizar su recuperación, y no puede apagar la retroiluminación con el cableado documentado.

## Compilación con Arduino IDE

1. Instala Arduino IDE y el paquete de placas **esp32 by Espressif Systems** desde el gestor de placas.
2. Desde el gestor de librerías, instala **Adafruit GFX Library** y **Adafruit ST7735 and ST7789 Library**, con las dependencias que solicite Arduino IDE (incluida Adafruit BusIO cuando corresponda).
3. Abre `E46_TFT_Recovery_v2/E46_TFT_Recovery_v2.ino`. Selecciona la placa ESP32-S3 y el puerto que correspondan a tu hardware.
4. Compila el sketch. Antes de cargarlo o alimentar el sistema, comprueba el esquema, las conexiones y la compatibilidad con los sensores y el módulo TFT. El monitor serie funciona a 115200 baudios.

El sketch utiliza `SPI.h` y `math.h` incluidos en el entorno. No se han fijado versiones exactas de las librerías, ya que las utilizadas en el equipo original no están documentadas. La v2 fue probada por su autor en el montaje, pero no se ha repetido una compilación completa de esta copia en el entorno de publicación.

## Conexiones de referencia

| Función | GPIO ESP32-S3 |
| --- | ---: |
| Temperatura (NTC 47 kΩ) | 4 |
| Presión (0–150 psi, salida 0,5–4,5 V a través del divisor) | 5 |
| TFT CS | 1 |
| TFT RESET | 2 |
| TFT DC | 40 |
| TFT MOSI | 41 |
| TFT SCK | 42 |
| Buzzer opcional (desactivado) | 16 |

Consulta el esquema completo para la alimentación regulada, divisores resistivos, condensadores y masa común. Los adaptadores de aceite, punto de alimentación y soporte de pantalla dependen del vehículo.

## Estado y límites

- Proyecto experimental y educativo, no un instrumento de seguridad homologado. Conservar el sistema original de aviso de presión de aceite.
- La lectura de presión está pendiente de contrastar con un manómetro mecánico independiente; no utilizar el monitor como única alarma ni considerar su indicación una medida validada.
- La protección frente a transitorios de la instalación eléctrica del automóvil no está validada. Comprobar la seguridad eléctrica y mecánica de cualquier instalación con un profesional.
- El montaje documentado en la guía es un ejemplo de integración en un BMW E46 con motor M54; la electrónica no depende de este vehículo.
