@echo off
setlocal
rem =====================================================================
rem  RetoBot AI - Une todos los binarios en ESP32CAM_PIEDRA_PAPEL_TIJERAS_completo.bin
rem  (se graba en la direccion 0x0 de la ESP32-CAM)
rem
rem  Antes: en Arduino IDE usa  Programa > Exportar binario compilado
rem  (crea la carpeta build\esp32.esp32.esp32cam\ junto al .ino)
rem =====================================================================

cd /d "%~dp0"

set "NOMBRE=ESP32CAM_PIEDRA_PAPEL_TIJERAS"
set "CORE=%LOCALAPPDATA%\Arduino15\packages\esp32\hardware\esp32\1.0.6"
set "BUILD=build\esp32.esp32.esp32cam"
set "SALIDA=%NOMBRE%_completo.bin"

rem Configuracion por defecto de la placa "AI Thinker ESP32-CAM" (core 1.0.6)
set "MODO=dio"
set "FRECUENCIA=80m"
set "TAMANO=4MB"
set "BOOTLOADER=%CORE%\tools\sdk\bin\bootloader_qio_80m.bin"
set "BOOTAPP=%CORE%\tools\partitions\boot_app0.bin"
set "APP=%BUILD%\%NOMBRE%.ino.bin"
set "PARTICIONES=%BUILD%\%NOMBRE%.ino.partitions.bin"

rem Buscar esptool (el mas nuevo que tenga merge_bin)
set "ESPTOOL="
for /d %%V in ("%LOCALAPPDATA%\Arduino15\packages\esp32\tools\esptool_py\*") do (
  if exist "%%V\esptool.exe" set "ESPTOOL=%%V\esptool.exe"
)

echo.
echo  ===== RetoBot AI: crear binario completo =====
echo.

if not defined ESPTOOL (
  echo  ERROR: no encontre esptool.exe en %LOCALAPPDATA%\Arduino15\packages\esp32\tools\esptool_py\
  goto :fallo
)
for %%F in ("%BOOTLOADER%" "%BOOTAPP%") do if not exist %%F (
  echo  ERROR: falta %%F
  echo  Revisa que tengas instalado el core esp32 1.0.6.
  goto :fallo
)
if not exist "%APP%" (
  echo  ERROR: falta %APP%
  echo  En Arduino IDE usa: Programa ^> Exportar binario compilado
  goto :fallo
)
if not exist "%PARTICIONES%" (
  echo  ERROR: falta %PARTICIONES%
  echo  En Arduino IDE usa: Programa ^> Exportar binario compilado
  goto :fallo
)

for %%F in ("%APP%") do echo  Programa compilado: %%~tF  (%%~zF bytes)
echo  esptool: %ESPTOOL%
echo.

"%ESPTOOL%" --chip esp32 merge_bin -o "%SALIDA%" --flash_mode %MODO% --flash_freq %FRECUENCIA% --flash_size %TAMANO% ^
  0x1000 "%BOOTLOADER%" ^
  0x8000 "%PARTICIONES%" ^
  0xe000 "%BOOTAPP%" ^
  0x10000 "%APP%"
if errorlevel 1 goto :fallo

echo.
for %%F in ("%SALIDA%") do echo  LISTO: %%~fF  (%%~zF bytes)
echo.
echo  Grabalo en la direccion 0x0, por ejemplo:
echo    esptool --chip esp32 --port COM5 --baud 460800 write_flash 0x0 %SALIDA%
echo  (IO0 a GND antes de dar corriente; despues quitalo y pulsa RESET)
echo.
pause
exit /b 0

:fallo
echo.
echo  No se creo el archivo.
echo.
pause
exit /b 1
