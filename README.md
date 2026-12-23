# Device Monitor en Blood

Recreación en [Blood](https://github.com/anomalyco/blood) (el lenguaje de Anomaly, v0.0.19 pre-alpha)
del widget **Device Monitor** que vive en `G:\Proyectos\_herramientas\WidgetRecursos` (Rust + egui).

Blood es pre-alpha y **no publica binario para Windows**: el compilador se corre en Linux
(WSL2 `archlinux` de esta máquina, con `blood 0.0.19` en `~/.blood/bin`). El código es el mismo;
solo cambia el colector de métricas, que acá lee `/proc` y `/sys` en vez de los contadores de Windows.

## Qué hace

| Comando | Qué es |
| --- | --- |
| `devmon show [--expanded] [--lang es\|en] [--units c\|f]` | Dibuja la tarjeta (medidores, datos, procesos, detalles) en la terminal. |
| `devmon json` | Muestra el `Snapshot` JSON tal como lo manda el agente. |
| `devmon serve [--port 7779] [--token T] [--once] [--max N]` | Agente HTTP: `GET /api/metrics` (con `Authorization: Bearer`), `GET /health`. |
| `devmon llm [status\|on\|off]` | Enciende / apaga el LLM local (puerto 8080, `start-inkling.ps1`, `taskkill llama-server.exe`). |
| `devmon config` | Ruta y contenido de `config.json` (en Linux `~/.config/devmon-widget`). |
| `devmon help\|version` | Ayuda y versión. |

## Paquetes

`workspace.blood` tiene dos miembros:

### `pkg/devmon` (librería + CLI, entry `devmon.main`)

| Archivo | Equivalente en Rust | Contenido |
| --- | --- | --- |
| `model.blood` | `devmon-core/model.rs` | `Snapshot`, `Cpu`, `Memory`, `Gpu`, `Disk`, `Net`, `DiskIo`, `Power`, `Vps`, `Process`, `FormFactor` con `@derive(std.Json)` y `@std.Json(rename_all: "camelCase")`; mismo formato de cable que el agente Rust. |
| `format.blood` | `devmon-core/format.rs` | `bytes`, `pair_bytes` ("27.6 / 60 GB"), `rate`, `uptime`, `temp` (°C/°F), `watts`, `pct`, `mhz`, `fixed`. |
| `power.blood` | `devmon-core/power.rs` | `cpu_tdp` y `estimate` (medido si hay sensor, si no estimado por carga, PSU 88 %). |
| `config.blood` | `devmon-core/config.rs` | `Config`, `Layout` (ocultar/renombrar), `Source` (local/HTTP/SSH), `Range`, `normalize`, `load`/`save` con `write_atomic`. |
| `state.blood` | `devmon-widget/state.rs` | `DeviceState`, historial de `Sample` (tope 10 800), fallos consecutivos sin parpadeo, `is_stale`, subtítulos, `short_cpu`/`short_gpu`. |
| `text.blood` | `devmon-widget/text.rs` | Traducciones ES/EN (español por defecto) y oraciones armadas en runtime. |
| `http.blood` | `devmon-core/http.rs` | `parse_url` (IPv4, IPv6, puerto, ruta; rechaza https), `request`, `content_length`, `decode_chunked`, `parse_response`. |
| `collect.blood` | `devmon-sys/*` + agente | Colector Linux: CPU total y por núcleo (`/proc/stat`), memoria (`/proc/meminfo`), uptime, red (`/proc/net/dev`), disco (`/proc/diskstats`), temperatura (thermal/hwmon), procesos con pico (`/proc/<pid>/stat`), discos (`df -kP`), SO y hostname. |
| `agent.blood` | `devmon-agent/server.rs` | Respuestas HTTP del agente y chequeo del token. |
| `llm.blood` | `devmon-widget/llm.rs` | `running` (TCP a 127.0.0.1:8080), `start`, `stop`, etiqueta del menú. |
| `render.blood` | `devmon-widget/card.rs` + `widgets.rs` | La tarjeta como texto: medidores con barra, filas de datos, procesos, detalles, extras de VPS. |
| `main.blood` | `devmon-widget/main.rs` | CLI y bucle del agente. |
| `*_tests.blood` | tests de cada crate | 64 tests: los mismos casos que los tests Rust más colector con `MemFs`. |

### `pkg/app` (entry `devmon.app.main`)

Ventana nativa con `pkg/ui` + `ui.app`: página oscura, tarjeta con los tres medidores, filas de
datos, lista de procesos, botones *Actualizar ahora / Detalles / Idioma / Unidades* y refresco cada
2 s con `cmds.after`. Usa `devmon.render` para los textos, así que la ventana y la CLI muestran lo mismo.

`blood check` valida el paquete completo (incluido `pkg/app`). **No se pudo linkear en esta
máquina**: el C de `pkg/ui` usa `__asm__(".section .deplibs")` y el clang 23 de Arch lo rechaza
("GNU-style inline assembly is disabled"), y además faltan `wgpu-native` y las libs de Wayland/XCB.

## Cómo correrlo (WSL)

```sh
wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh all
wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh run show --expanded
wsl -d archlinux -- sh /mnt/g/Proyectos/_herramientas/device-monitor-blood/scripts/wsl.sh run serve --port 7779 --token s3cret
```

El script sincroniza el proyecto a `~/devmon` (los paquetes de Blood no se montan bien sobre
`/mnt/g`: DrvFs), corre `blood check`, `blood test` y `blood build devmon.main` -> `~/devmon-bin/devmon`.
	exttt{pkg/app} necesita `blood pkg lock && blood pkg fetch` (ya está `package.lock`).

## Verificado en esta máquina

- `blood check`: ok (workspace completo).
- `blood test`: 64/64 en verde (`devmon.format`, `power`, `config`, `text`, `state`, `http`, `collect`, `render`, `agent`).
- `blood build devmon.main`: binario Linux de ~777 KB.
- `devmon show --expanded` sobre el WSL real: CPU, memoria, disco, procesos y detalles del equipo.
- `devmon serve`: 401 sin token, 200 con `Authorization: Bearer`, JSON válido con `hostname`, `cpu`, `memory`, `processes`.

## Lo que falta respecto del Rust

- **Colector Windows** (PDH/WMI/NVML/AIDA64 y sensores MSR): Blood en Windows es experimental y no hay
  ZIP de release; compilarlo pide un seed desde Linux/macOS + clang + MSVC Build Tools + Windows SDK,
  que esta máquina no tiene. El FFI de `std.os.Libc` ya está declarado (`ffi: Ffi {}`) para cuando exista.
- **GPU**: el colector Linux no lee NVML/`nvidia-smi`; `gpus` va vacío y la tarjeta dice "sin GPU".
- **Trazado de historial** (gráfico de líneas): el historial se guarda en `DeviceState`, pero no se dibuja.
- **Agente remoto por HTTP/SSH** del lado widget: el cliente existe en `http.blood` (parseo y respuesta),
  falta el `connect` con DNS; el agente servidor sí funciona.
- **Bandeja, instancia única, editor de layout, medidor de velocidad** y **modal de procesos**.

## Trampas de Blood que aparecieron

- `let mut` no existe: `let` ya es mutable hasta que lo prestás.
- Una interpolación `"$a b"` corta el identificador en el espacio: para pegar texto va `"${a}b"`.
- Los parámetros son préstamos de lectura: para guardarlos en un struct hay que `.clone()` o `move`.
- Un `catch` cuyo cuerpo no puede fallar es `unreachable_catch_arm` (error, no warning).
- `std.sys.MemFs` no crea directorios padres: hay que `make_dir_all("/proc/net")` antes de escribir.
- `std.os.Libc` (sockets) exige `ffi: Ffi {}` en `package.blood`.
- Escribir `\r\n` en un literal desde una herramienta que normaliza CRLF deja solo `\n`: el request HTTP
  y los tests tienen que usar la secuencia de escape en el mismo archivo.
- Los paquetes (`pkg/`) se montan en `.blood/pkgs`; sobre `/mnt/g` el mount no coincide con el lock -> correr en `~/devmon`.
