# Device Monitor en Blood

Recreación en [Blood](https://github.com/anomalyco/blood) (v0.0.19) del widget **Device Monitor**
que vive en `G:\Proyectos\_herramientas\WidgetRecursos` (Rust + egui): una app nativa de
Windows con la misma ventana, tarjetas, menús y funciones, más la CLI/agente HTTP que ya existía.

El código es el mismo para los dos sistemas; cambia el colector de métricas: en Windows se usan
los contadores nativos (`win_metrics.c`), en Linux `/proc` y `/sys`.

## Paquetes

`workspace.blood` tiene dos miembros.

### `pkg/devmon` (librería + CLI + agente, entry `devmon.main`)

| Archivo | Equivalente Rust | Contenido |
| --- | --- | --- |
| `model.blood` | `devmon-core/model.rs` | `Snapshot`, `Cpu`, `Memory`, `Gpu`, `Disk`, `Net`, `DiskIo`, `Power`, `Vps`, `Process`, `FormFactor` (mismo JSON camelCase que el agente Rust). |
| `format.blood` | `devmon-core/format.rs` | `bytes`, `pair_bytes`, `rate`, `uptime`, `temp` (°C/°F), `watts`, `pct`, `mhz`, `fixed`. |
| `power.blood` | `devmon-core/power.rs` | `cpu_tdp` y `estimate` (medido si hay sensor, si no por carga, PSU 88 %). |
| `config.blood` | `devmon-core/config.rs` | `Config`, `Layout` (ocultar/renombrar), `Source` (local/HTTP/SSH), `Range`, `normalize`, `load`/`save` con `write_atomic`. Ruta: `%APPDATA%\devmon-blood\config.json`. |
| `state.blood` | `devmon-widget/state.rs` | `DeviceState`, historial de `Sample` (tope 10 800), fallos consecutivos sin parpadeo, `is_stale`, subtítulos. |
| `text.blood` | `devmon-widget/text.rs` | Traducciones ES/EN (español por defecto) y oraciones armadas en runtime. |
| `http.blood` | `devmon-core/http.rs` | `parse_url`, `request`, `content_length`, `decode_chunked`, `parse_response`. |
| `netpoll.blood` | — | Cliente HTTP no bloqueante (connect + request con deadlines) para los equipos remotos. |
| `ssh.blood` | `devmon-widget` (`run_ssh`) | Sondeo por SSH con `ssh.exe` (oculto, timeout 12 s) y extracción del JSON. |
| `speed.blood` | `devmon-core/speed.rs` | Medidor de velocidad (descarga/subida contra los puertos de prueba). |
| `collect.blood` | `devmon-sys/*` | Colector Linux (`/proc`, `/sys`, `df`) y parte Windows (del lado C). |
| `win_metrics.c` | `devmon-sys/*` + tray/llm/instance | FFI nativo: colector Windows (CPU, memoria, GPU, discos, red, procesos, sensores), clipboard, SSH, bandeja, LLM local, instancia única, ventana (minimizar, topmost, resize por bordes). |
| `win.blood` | — | Envoltorios Blood del FFI anterior. |
| `agent.blood` | `devmon-agent/server.rs` | Respuestas HTTP del agente y chequeo del token. |
| `llm.blood` | `devmon-widget/llm.rs` | `running` (TCP a 127.0.0.1:8080), `start`, `stop`, etiqueta del menú. |
| `card.blood` | `devmon-widget/card.rs` (datos) | Filas de datos (`stats`), `details`, textos de red/velocidad. |
| `render.blood` | `devmon-widget/card.rs` + `widgets.rs` | La tarjeta como texto para la CLI. |
| `main.blood` | `devmon-widget/main.rs` | CLI y bucle del agente. |
| `*_tests.blood` | tests de cada crate | 64 tests. |

### `pkg/app` (entry `devmon.app.main`)

Ventana nativa de Windows con `pkg/ui` + `ui.app`, calcada del widget egui:

| Archivo | Qué hace |
| --- | --- |
| `main.blood` | Estado, mensajes, bucle de sondeo (local + HTTP + SSH no bloqueantes), ventana (`FloatingPanel`), titlebar (logo, nombre, "N de M equipos en línea", +, refrescar, layout, ajustes, minimizar, cerrar), bandeja e instancia única, atajos, `fit_compact`. |
| `cardview.blood` | Tarjeta: cabecera, tres medidores de 270° con pistas, leyenda, chip de rango, sparkline con crosshair + tooltip, grilla de datos, "Detalles" y sus filas. |
| `paint.blood` | Medidores (arcos), puntos y el gráfico de líneas con grilla y huecos; elección de la muestra bajo el cursor. |
| `popups.blood` | Menú de dispositivos, menú de la tarjeta (⋯), menú de rango. |
| `settings.blood` | Panel de ajustes (unidades, rango, intervalo, siempre visible, compacto, personalizar, idioma, equipos, ruta del config). |
| `editor.blood` | Editor de layout (mostrar/ocultar y renombrar cada parte de la tarjeta). |
| `processes.blood` | Modal de procesos: búsqueda, orden CPU/Memoria/Nombre, agrupar, terminar o abrir carpeta. |
| `form.blood` | Modal Agregar/Editar equipo (local, HTTP, SSH, probar conexión, copiar comando). |
| `widgets.blood`, `icons.blood`, `uix.blood`, `theme.blood` | Botones, interruptores, campos, iconos vectoriales, posicionamiento absoluto, paleta del tema. |

## Cómo compilar

**WSL (check, tests y CLI):**

```sh
wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh all
wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh run show --expanded
```

**Windows (app nativa):**

```bat
scripts\build-app-win.cmd    & rem -> build\devmon-app.exe
scripts\build-cli-win.cmd    & rem -> build\devmon-cli.exe
```

Los `.cmd` apuntan a las rutas de las herramientas en esta máquina (`G:\Dev\blood-win\src`,
clang y MSVC); ajustalas si cambian. El build pide `blood pkg lock && blood pkg fetch` y deja
`package.lock` como está en git.

## Verificado en esta máquina

- `blood check`: ok. `blood test`: 64/64.
- App Windows: ventana sin marco (esquinas redondeadas, borde 1 pt), arrastre por la barra de
  título, resize por los cuatro bordes y esquinas (con cursor, mínimo 340x400 pt), minimizar,
  ocultar a la bandeja con X/Alt+F4, instancia única (un segundo lanzamiento muestra la ventana
  existente en <1 s), "Siempre visible" (topmost), menú de la bandeja con icono propio y textos
  traducidos, encendido/apagado del LLM local.
- Tarjetas en vivo: local (Windows real) y remotas HTTP/SSH; medidores, sensores, sparkline con
  historial, crosshair y tooltip, grilla de datos, "Detalles", estados sin conexión y "visto hace".
- Menús, ajustes, editor de layout, modal de procesos (terminar y revelar), formulario de equipo
  (probar conexión), medidor de velocidad (`↓ N Mbps   ↑ M Mbps` en RED y en Detalles), atajos de
  teclado, scroll de la lista principal y modales.

- Sensores de CPU: temperatura y potencia medidas desde MSI Afterburner (`MAHMSharedMemory`), además de las mismas fuentes que el Rust (WMI `ROOT\LibreHardwareMonitor`/`ROOT\OpenHardwareMonitor`, memoria compartida `AIDA64_SensorValues` y driver `\\.\AIDA64Driver`). En esta máquina el Rust muestra "sin sensor" porque no hay AIDA64 ni LibreHardwareMonitor; la Blood muestra la temperatura que publica Afterburner (p. ej. 48 °C).

## Paridad con el Rust

| Área | Rust | Blood |
| --- | --- | --- |
| Ventana: tamaño, posición, arrastre, resize, minimizar, cerrar a bandeja, topmost | sí | sí |
| Titlebar: logo, nombre, contador, +, refrescar, layout, ajustes, minimizar, cerrar | sí | sí |
| Tarjeta: medidores, leyendas, chip de rango, sparkline + hover, datos, detalles | sí | sí |
| Modo compacto con selector de equipos y ajuste automático de alto | sí | sí |
| Menús (equipos, tarjeta, rango), ajustes, editor de layout, procesos, formulario | sí | sí |
| Equipos remotos HTTP y SSH (no bloqueante) | sí | sí |
| Medidor de velocidad | sí | sí |
| Bandeja, instancia única, LLM local | sí | sí |
| Colector local | Windows (sysinfo + WMI + NVML + AIDA + MSR) | Windows (contadores + NVML/NVAPI + WMI LHM/OHM + AIDA64 smem y driver MSR + MSI Afterburner MAHM) y Linux (`/proc`) |
| Tema, textos ES/EN, config compatible | sí | sí |

Diferencias que quedan (cosméticas):

- **Cursor**: `pkg/ui` 0.0.19 no expone cambiar el cursor de puntero; los botones y celdas
  clicables no muestran la mano (egui sí con `PointingHand`).
- El tooltip del gráfico se dibuja como nodos encima del chart (el canvas de `pkg/ui` no tiene
  texto ni rect relleno); se ve igual que el del painter de egui.

## Trampas de Blood que aparecieron

- `let mut` no existe: `let` ya es mutable hasta que lo prestás.
- `str + str` no existe: interpolación `"${a}${b}"`.
- `if let` no existe: `match`.
- Los parámetros son préstamos de lectura: para guardarlos en un struct hay que `.clone()` o `move`.
- Los structs con campos por defecto se escriben `pub campo: tipo = default`; sin imports.
- `needs { }` va antes de `fails { }`; el overflow de enteros es trap.
- `catch { e => ... }` funciona como catch-all con identificador.
- `provide { }` no acepta `std.sys.Net`: cada función declara `needs` y propaga.
- Un nodo con tamaño `Fixed` resta su `padding` del ancho disponible para los hijos: los textos con
  `Hug` miden 0 y desaparecen. Para desplazar un bloque de tamaño fijo, la posición va en un
  contenedor `Hug` por fuera (lo que hace `uix.at`).
- `v.text` sin tamaño fijo depende de la medición del shaper: si el nodo queda sin ancho, no se pinta.
- `std.sys.Net.Connect_finish` sobre un socket pendiente devuelve `Invalid argument` en Windows:
  tratarlo como pendiente.
- La ventana en Windows no debe usar `WS_THICKFRAME` con `pkg/ui`: `AdjustWindowRectExForDpi` agranda
  el marco; el resize propio va por subclass de `WM_NCHITTEST` + `SetWindowPos`.
- `GetDpiForWindow` no existe con `WINVER` 0x0601: cargarla dinámicamente con `GetProcAddress`.
- Los paquetes (`pkg/`) se montan en `.blood/pkgs`; sobre `/mnt/g` el mount no coincide con el
  lock -> correr en `~/devmon`.
- `pkg/ui` se valida por hash: no se parchea.
- La app Windows se compila como subsistema CONSOLA (abre una ventana de Windows Terminal): `build-app-win.cmd` llama a `scripts/gui-subsystem.ps1`, que cambia el campo `Subsystem` del PE de 3 a 2 (GUI).
- `ui.DragEvent` (`x`, `y`, `dx`, `dy`) viene en puntos relativos a la ventana: al mover la ventana el origen cambia y `win_x = drag_x + dx` realimenta el arrastre (la ventana se va ~3x más rápido que el cursor). Usar `ax + (x - start_x)` con `ax` = origen real (`devmon.win.logical_rect()`).
- Las interfaces COM en C usan el orden real de la vtable: `IEnumWbemClassObject::Next(en, timeout, count, objs, &ret)` (timeout antes de count) y `CoSetProxyBlanket` necesita `(IUnknown *)svc`.
