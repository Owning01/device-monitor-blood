# Device Monitor

Widget de escritorio para Windows que muestra en vivo el estado de tu PC y de los equipos que le sumes (por HTTP o SSH): CPU, GPU, memoria, discos, red, temperatura, consumo y procesos, en tarjetas con un gráfico de historial.

Escrito en [Blood](https://github.com/anomalyco/blood) (UI con `pkg/ui`) y C para los contadores de Windows. Un solo `.exe` de ~2,5 MB, sin instalador ni dependencias externas.

![Device Monitor](docs/screenshot-main.png)

## Qué hace

- **Una tarjeta por equipo**: medidores de CPU, GPU (uso y VRAM) y memoria, leyenda con temperatura, gráfico de historial con crosshair y tooltip, grilla de datos (CPU, consumo, GPU, VRAM, red, disco) y panel **Detalles**.
- **Sensores**: temperatura y potencia de CPU (MSI Afterburner, AIDA64 o LibreHardwareMonitor), punto caliente y memoria de GPU, ventiladores (RPM) y reparto del consumo.
- **Varios equipos**: el local, remotos por HTTP (con token) o por SSH, y un medidor de velocidad de red.
- **Procesos**: los más pesados por CPU o memoria, con opción de agrupar, terminar o abrir la carpeta.
- **Ventana**: sin marco, se arrastra desde la barra de título, se redimensiona desde los bordes, modo compacto, siempre visible, bandeja del sistema e instancia única.
- **Ajustes**: °C/°F, rango del gráfico (10 min, 60 min o 6 h), intervalo de sondeo, español/inglés, y mostrar/ocultar/renombrar cada parte de la tarjeta.
- **CLI y agente HTTP** (`devmon-cli.exe`) para consultar las métricas desde la terminal o compartirlas con otro equipo.

## Capturas

| Detalles | Procesos |
| --- | --- |
| ![Detalles](docs/screenshot-details.png) | ![Procesos](docs/screenshot-processes.png) |

## Descargar

Windows 10/11 de 64 bits. Bajá **DeviceMonitorBlood.exe** desde [Releases](https://github.com/Owning01/device-monitor-blood/releases) y abrilo: no hace falta instalarlo. La configuración se guarda en `%APPDATA%\devmon-blood\config.json`.

También está `devmon-cli.exe` (CLI y agente HTTP) en la misma descarga.

## Compilar

Requiere [Blood](https://github.com/anomalyco/blood) 0.0.19 y, en Windows, clang + MSVC Build Tools (los `scripts\*.cmd` traen las rutas de mi máquina; ajustalas a las tuyas).

```bat
scripts\build-app-win.cmd   :: widget -> build\devmon-app.exe
scripts\build-cli-win.cmd   :: CLI + agente -> build\devmon-cli.exe
```

En Linux/WSL (check, tests y CLI):

```sh
sh scripts/wsl.sh all
```

## Estructura

- `pkg/app`: interfaz nativa con `pkg/ui` (tarjetas, gráfico, menús, ajustes, editor de layout, procesos, formulario y tema).
- `pkg/devmon`: modelo, colector, historial, configuración, agente HTTP, CLI y el colector de Windows (`win_metrics.c`).
