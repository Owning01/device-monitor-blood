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

## Rust vs Blood (medido en esta máquina)

Medición real, misma máquina (Windows 11; Blood en WSL2 archlinux; Rust con rustc 1.100, perfil release
con `lto = "thin"`, `codegen-units = 1`, `strip`, `panic = "abort"`). El widget Rust se midió sobre la
instancia que ya estaba corriendo; el agente Rust se ejecutó desde el build limpio.

| Medida | Rust (original) | Blood (recreación) |
| --- | --- | --- |
| Build release limpio | 253.6 s (4m14s) | 5.5 s |
| Rebuild tras tocar un archivo | 50–54 s | 0.59 s |
| Build sin cambios | 0.75 s | — |
| Dependencias | 431 paquetes (Cargo.lock) | ninguna (solo std de Blood 0.0.19) |
| Código | 10 166 líneas .rs (6 246 widget/UI, 1 609 sys, 1 143 core, 439 agent) | 3 534 líneas .blood (2 887 prod + 647 tests) |
| Tests | 36 | 64 (`blood test` 2.6 s, `blood check` 2.9 s) |
| Binario | widget 7.92 MB + agent 0.64 MB = 8.56 MB (ZIP 3.71 MB) | 0.77 MB (CLI + agente + LLM juntos) |
| Arranque | agent `--once`: 1 354 ms (mediana) | 0.5 ms (`version`); `json`/`show`: 260 ms (250 ms son la espera de la 2.ª muestra) |
| JSON del snapshot | 62 KB | 2.7 KB (sin GPU, menos discos/procesos) |
| Agente: memoria | 50.6 MB WS (35.1 MB privada), 9 hilos | 2.5 MB RSS, 1 hilo |
| Agente: latencia | `/api/metrics` 123 ms (p95 133), `/health` 24.6 ms | `/api/metrics` 3.8 ms (p95 4.7), `/health` 3.8 ms |
| Agente: CPU en reposo | 0.31 % de un núcleo | 0.0 % (0 ticks en 5 s) |
| Widget: memoria | 151.6 MB WS (130.5 MB privada, pico 152.5), 13 hilos | no linkeable (pkg/ui) |
| Widget: CPU en reposo | 1.56 % de un núcleo | — |

Lectura: Blood compila ~46× más rápido en limpio y ~90× en incremental (sin árbol de dependencias y
con std precompilado), pesa ~10× menos y su agente usa ~20× menos memoria y responde ~30× más rápido
(lee `/proc` directo en vez de refrescar sysinfo/WMI por request). A favor de Rust: el widget egui real
(existe y corre), colector Windows completo (NVML/WMI/AIDA/MSR), 4× más funcionalidad (medidor de
velocidad, editor de layout, bandeja, instancia única, modal de procesos, historial).

### Funcionalidad par a par

| Área | Rust | Blood |
| --- | --- | --- |
| model / format / power / config / state / text / http | sí | sí (con tests propios) |
| Colector local | Windows: sysinfo + WMI + NVML + AIDA + MSR (MSR, temps, energía) | Linux: `/proc` + `/sys` + `df`; sin GPU ni sensores |
| `--once` / `--serve` / `/api/metrics` / `/health` / token | sí | sí |
| `vps::enrich` y metadata de VPS | sí | modelo y render sí; enrich no |
| LLM local (start/stop/status) | sí | sí |
| HTTP cliente (widget remoto) | sí (`ureq`) | parseo y respuesta sí; falta conectar con DNS |
| Medidor de velocidad (`speed.rs`, puertos) | sí | no |
| UI: tarjeta, modos, tema, editor de layout, modal de procesos | sí (egui) | tarjeta en texto; ventana `pkg/ui` mínima que pasa `check` pero no se pudo linkear |
| Bandeja, instancia única, icono, arrastre de ventana | sí | no |
| Historial / gráfico de líneas | sí | historial en memoria sí; dibujo no |
