# 🎓 Guion de Defensa — TP «Plug & Pray» (SO 1C2026 — Infinite Code 2)

> Documento de estudio para el coloquio. Generado a partir de la **lectura completa del código**
> (commit `e0e567a`, ~8.500 líneas entre los 7 módulos) contrastada línea por línea con el
> enunciado v1.0. Todas las referencias `archivo:línea` apuntan al estado actual del repo:
> si tocan el código, revisen que sigan valiendo.
>
> ⚠️ **Leer sí o sí la Sección 6 (Puntos débiles)**: hay bugs de integración reales que un
> ayudante puede encontrar en 5 minutos de prueba. Mejor conocerlos nosotros primero.

---

## Índice

- [0. Cómo levantar el sistema](#0-cómo-levantar-el-sistema)
- [1. Arquitectura general](#1-arquitectura-general)
- [2. Módulo por módulo](#2-módulo-por-módulo)
  - [2.1 utils](#21-utils--biblioteca-compartida)
  - [2.2 Kernel Scheduler](#22-kernel-scheduler)
  - [2.3 Kernel Memory](#23-kernel-memory)
  - [2.4 CPU](#24-cpu)
  - [2.5 Memory Stick](#25-memory-stick)
  - [2.6 SWAP](#26-swap)
  - [2.7 IO](#27-io)
- [3. Enunciado ↔ Código, punto por punto](#3-enunciado--código-punto-por-punto)
- [4. Guion oral sugerido](#4-guion-oral-sugerido)
- [5. Preguntas probables con respuesta modelo](#5-preguntas-probables-con-respuesta-modelo)
- [6. Puntos débiles y bugs conocidos](#6-puntos-débiles-y-bugs-conocidos)
- [7. Machete final para repasar antes de entrar](#7-machete-final-para-repasar-antes-de-entrar)

---

## 0. Cómo levantar el sistema

Orden de arranque (respeta las dependencias del enunciado: las flechas del diagrama
indican "necesita que esté levantado"):

```bash
# 1. Kernel Memory (servidor central de memoria, puerto 3000)
cd kernel_memory && make && ./bin/kernel_memory kernel_memory.config

# 2. Memory Stick(s) (se conectan a KM e informan su tamaño; escuchan CPUs en LISTEN_PORT)
cd memory_stick && make && ./bin/memory_stick memory_stick.config 4096

# 3. SWAP (se conecta a KM e informa tamaño de archivo y de bloque)
cd swap && make && ./bin/swap swap.config

# 4. Kernel Scheduler (se conecta a KM, escucha CPUs e IO en puerto 8000)
cd kernel_scheduler && make && ./bin/kernel_scheduler kernel_scheduler.config proceso_inicial.txt

# 5. IO (uno por tipo que se necesite)
cd io && make && ./bin/io io.config STDOUT     # o STDIN / SLEEP

# 6. CPU(s)
cd cpu && make && ./bin/cpu cpu.config 0
```

Puertos según los `.config` actuales: **KM = 3000**, **Scheduler = 8000**, **Stick = 7654**.
El path del proceso inicial es **relativo a `SCRIPTS_BASEPATH`** de KM (hoy `/home/utnso/`).

> 🔴 Antes de la entrega: `SUSPENSION_TIMEOUT` está **vacío** en
> [kernel_scheduler.config](kernel_scheduler/kernel_scheduler.config) → `config_get_int_value`
> devuelve 0 → los procesos se suspenden **inmediatamente** al bloquearse. Ponerle un valor.

---

## 1. Arquitectura general

### 1.1 Qué es cada módulo

| Módulo | Binario | Rol en una frase |
|---|---|---|
| **Kernel Scheduler** | `kernel_scheduler [config] [path proceso inicial]` | Planifica Procesos en el modelo de 7 estados; gestiona syscalls, mutex e IO. Es el cerebro. |
| **Kernel Memory** | `kernel_memory [config]` | Guarda contextos de ejecución e instrucciones; administra la memoria de usuario con **segmentación pura** distribuida entre Memory Sticks; maneja SWAP y compactación. |
| **CPU** | `cpu [config] [id]` | Ciclo Fetch–Decode–Execute–Check Interrupt. La MMU delega la traducción en KM y accede **directo** al Memory Stick. |
| **Memory Stick** | `memory_stick [config] [tamaño]` | Un `malloc(tamaño)` detrás de un servidor: lee y escribe bytes físicos. |
| **SWAP** | `swap [config]` | Archivo dividido en bloques; lee/escribe bloques completos bajo pedido de KM. Sin estructura administrativa propia. |
| **IO** | `io [config] [SLEEP\|STDIN\|STDOUT]` | Simula la interfaz de E/S del tipo indicado por argumento. |
| **utils** | (biblioteca) | Protocolo de sockets, serialización, op_codes, helpers de hilos. Compartida por todos. |

### 1.2 Topología: quién habla con quién (verificado en el código)

```
                        ┌──────────────┐
        OP_IO           │              │          OP_CPU (PID a ejecutar,
   ┌───────────────────▶│    KERNEL    │◀──────── syscalls, interrupted, exit)
   │                    │  SCHEDULER   │                    ▲
┌──┴──┐                 │  (pto 8000)  │                    │
│ IO  │  OP_FIN /       └──────┬───────┘               ┌────┴────┐
└─────┘  OP_FIN_CON_DATOS      │ OP_SCH                │   CPU   │
                               │ (crear ctx, alloc,    └──┬───┬──┘
                               │  free, leer, escribir,   │   │ OP_MS_LEER /
                               │  suspender, check,       │   │ OP_MS_ESCRIBIR
                               │  des-suspender, exit)    │   │ (directo, por tramo)
                               ▼                          │   ▼
                        ┌──────────────┐   OP_CPU     ┌───────────────┐
                        │    KERNEL    │◀─────────────┤  MEMORY STICK │
                        │    MEMORY    │  fetch, ctx, │  (pto 7654)   │
                        │  (pto 3000)  │  traducción  └───────▲───────┘
                        └──┬────────┬──┘                      │
                  OP_SWAP  │        │ OP_STICK (tamaño+puerto)│
                           ▼        └─────────────────────────┘
                       ┌──────┐       (KM también se conecta al stick
                       │ SWAP │        "haciéndose pasar por CPU" para
                       └──────┘        inicializar/mover segmentos)
```

Detalles no obvios que conviene saber decir:

- **La CPU tiene 2 sockets permanentes** (Scheduler y KM) y abre **conexiones efímeras** a los
  Memory Sticks por cada `MOV_IN`/`MOV_OUT`/`COPY_MEM` ([ms_direct.c:42](cpu/src/ms_direct/ms_direct.c#L42)).
- **KM también actúa como cliente de los sticks**: cuando necesita inicializar un segmento en 0,
  suspender, des-suspender o compactar, se conecta al stick con el mismo handshake que una CPU
  ([km_sticks.c:129](kernel_memory/src/memoria/km_sticks.c#L129)).
- **KM guarda un fd global del Scheduler** (`g_fd_sch`) para poder mandarle notificaciones
  asíncronas (más memoria, contexto creado) desde cualquier hilo
  ([atencion_cliente.c:23-43](kernel_memory/src/servidor/atencion_cliente.c#L23-L43)).

### 1.3 El protocolo de comunicación

Dos convenciones conviven (saberlo, porque lo pueden preguntar):

1. **Paquete estándar** — `enviar_paquete(fd, op, buffer)` serializa
   `[op_code (4B)][payload_size (4B)][payload]` ([hello.c:205](utils/src/utils/hello.c#L205)).
   Lo usan casi todas las operaciones Scheduler↔KM, Scheduler↔CPU, Scheduler↔IO, CPU↔Stick.
2. **Secuencia cruda** — para operaciones muy frecuentes de la CPU contra KM
   (`OP_FETCH_INSTRUCCION`, `OP_CPU_PIDE_CONTEXTO`, `OP_TRADUCIR_DIRECCION`) se mandan
   los campos uno por uno con `enviar_cod_op` + `enviar_uint32`, sin el sobre completo.

La serialización usa `t_buffer {size, offset, stream}` con lecturas/escrituras **posicionales**
(`buffer_add_uint32`, `buffer_read_string`, etc. — [protocolos.c:14-95](utils/src/utils/protocolos.c#L14-L95)).
Los strings viajan con **longitud prefijada** (`[len][bytes]`).

**Handshake**: el cliente manda su op_code identificatorio (`OP_CPU`, `OP_SCH`, `OP_STICK`,
`OP_SWAP`, `OP_IO`) y espera un `int32` de ack. El servidor rutea la conexión según ese código.
Robustez: `enviar_todo`/`recibir_todo` loopean `send`/`recv` con `MSG_WAITALL` hasta completar
los bytes ([hello.c:6-30](utils/src/utils/hello.c#L6-L30)).

### 1.4 Flujo end-to-end: vida de un Proceso

1. **Arranque**: KM levanta su servidor multihilo. Se conectan sticks (informan tamaño → KM los
   concatena al espacio físico y notifica `OP_NOTIF_MEMORIA` al Scheduler) y SWAP (informa
   tamaño total y de bloque → KM arma un bitmap de bloques).
2. **Scheduler**: se conecta a KM con reintentos cada 5 s, hace handshake `OP_SCH`, loguea
   `## Conectado a Kernel Memory`, abre su servidor y crea el **PID 0** con prioridad máxima
   ([main.c:89](kernel_scheduler/src/main.c#L89)): manda `OP_CREAR_CONTEXTO_PROCESO` a KM y
   encola el PCB en NEW.
3. **KM crea el contexto**: concatena `SCRIPTS_BASEPATH` + ruta relativa, carga el pseudocódigo
   línea a línea (saltea vacías, trimea `\n`), registra el `t_ctx` con registros en 0 y responde
   `OP_NOTIF_CONTEXTO_CREADO` ([contexto_proceso.c:180-207](kernel_memory/src/contexto_proceso/contexto_proceso.c#L180-L207)).
4. **Largo plazo**: `hilo_largo_plazo` saca de NEW y llama `meter_en_ready` (sin restricción,
   porque los Procesos nacen sin memoria) ([control_sc.c:235](kernel_scheduler/src/control_sc/control_sc.c#L235)).
5. **Corto plazo**: `hilo_corto_plazo` espera `sem_procesos_ready` **y** `sem_cpus_libres`,
   elige Proceso según el algoritmo, lo pasa a EXEC, registra el par (CPU, PCB) en
   `lista_ejecuciones` y manda `OP_PROCESO` con el PID
   ([control_sc.c:253-307](kernel_scheduler/src/control_sc/control_sc.c#L253-L307)).
   Si corresponde (RR, o CMN con cola RR) lanza el hilo de quantum.
6. **CPU ejecuta**: pide contexto a KM, corre el ciclo de instrucción. Cada `FETCH` va a KM
   (que espera `INSTRUCTION_DELAY` antes de responder). Ante acceso a memoria pide traducción
   a KM y opera directo contra el stick.
7. **Syscall / interrupción / exit**: la CPU **actualiza el contexto en KM** y recién después
   avisa al Scheduler con el op correspondiente ([cpu.c:100-243](cpu/src/cpu.c#L100-L243)).
8. **El Scheduler resuelve**: IO → BLOCK y despacha a la interfaz; mutex → toma/bloquea/hereda;
   `MEM_ALLOC/FREE` → reenvía a KM y espera confirmación (⚠️ ver bug B1); `EXIT` → cola EXIT.
9. **Finalización**: `hilo_finalizador` manda `OP_FINALIZACION_PROCESO`; KM guarda el estado
   final en `procesos_terminados.log` (timestamp, registros, tabla de segmentos), libera
   segmentos físicos/bloques de swap y destruye el contexto
   ([contexto_proceso.c:315-369](kernel_memory/src/contexto_proceso/contexto_proceso.c#L315-L369)).

Los logs reales del repo ([kernel_scheduler.log](kernel_scheduler.log)) muestran este circuito
completo con PID 0 haciendo `STDOUT` + `EXIT` con éxito.

---

## 2. Módulo por módulo

### 2.1 utils — biblioteca compartida

**Objetivo**: que todos los módulos hablen exactamente el mismo idioma de red.

| Archivo | Qué contiene |
|---|---|
| [protocolos.h](utils/src/utils/protocolos.h) / [.c](utils/src/utils/protocolos.c) | `t_registros`, `t_ctx`, `t_buffer` y sus operaciones, carga de pseudocódigo |
| [hello.h](utils/src/utils/hello.h) / [.c](utils/src/utils/hello.c) | `op_code` (≈50 códigos documentados), sockets, handshake, `enviar_paquete` |
| [hilos.h](utils/src/utils/hilos.h) / [.c](utils/src/utils/hilos.c) | `crear_hilo_detach` / `crear_hilo_join` con logging |

**Estructuras clave**:

```c
typedef struct {                    // t_registros — protocolos.h:10
  uint32_t PC;
  uint8_t  AX, BX, CX, DX;          // 1 byte, como pide el enunciado
  uint32_t EAX, EBX, ECX, EDX, SI, DI;
} t_registros;

typedef struct {                    // t_ctx — contexto en KM
  uint32_t pid;
  t_registros registros;
  char **instrucciones;             // array dinámico, una línea por instrucción
  uint32_t cant_instrucciones;
} t_ctx;
```

**Decisiones para justificar**:
- *Un solo enum de op_codes para todo el sistema*: agregar una operación = agregar una línea;
  imposible que dos módulos interpreten distinto el mismo número.
- *`recibir_todo` con `MSG_WAITALL` en loop*: TCP puede entregar fragmentado; así garantizamos
  mensajes completos sin protocol framing extra.
- *Carga de pseudocódigo con `getline` + array que duplica capacidad*
  ([protocolos.c:137-207](utils/src/utils/protocolos.c#L137-L207)): O(1) amortizado por línea,
  y el fetch posterior es O(1) por índice (`instrucciones[pc]`).

---

### 2.2 Kernel Scheduler

**Objetivo**: modelo de **7 estados** (NEW, READY, EXEC, BLOCK, EXIT, SUSP_READY, SUSP_BLOCK
— enum en [control_sc.h:46](kernel_scheduler/src/control_sc/control_sc.h#L46)) con
planificación de largo, mediano y corto plazo, mutex con herencia de prioridades y gestión de IO.

**Archivos**:
- [main.c](kernel_scheduler/src/main.c) — arranque, señales, lanzamiento de hilos.
- [control_sc.c](kernel_scheduler/src/control_sc/control_sc.c) (994 líneas) — toda la lógica de
  planificación. Es EL archivo del coloquio.
- [servidor.c](kernel_scheduler/src/servidor/servidor.c) — un hilo por CPU (`gestionar_cpu`) y
  por interfaz de IO (`gestionar_io`).
- [comunicacion_memoria.c](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c) —
  envíos a KM + `hilo_escucha_memoria` (el ÚNICO hilo que lee del socket de KM).

**La PCB** ([control_sc.h:48](kernel_scheduler/src/control_sc/control_sc.h#L48)):

```c
typedef struct {
    uint32_t pid;
    bool en_syscall_memoria;       // si true, no se lo puede interrumpir ahora
    bool interrupcion_pendiente;   // interrupción diferida hasta terminar la syscall
    bool interrupcion_enviada;     // evita doble OP_INTERRUPT a la misma CPU
    uint32_t id_bloqueo_actual;    // "número de versión" del bloqueo (ver mediano plazo)
    time_t tiempo_en_susp_ready;   // para desempatar en la des-suspensión
    t_estado estado;
    uint32_t prioridad_original;   // la de nacimiento
    uint32_t prioridad_actual;     // puede subir por herencia (menor número = más prioridad)
    sem_t sem_espera_memoria;      // el hilo que pidió algo a KM duerme acá
    pthread_mutex_t mutex_interrupcion;
    bool entra_en_memoria;         // respuesta del check de des-suspensión
} t_pcb;
```

**Modelo de concurrencia — el argumento fuerte del coloquio**. Un hilo por responsabilidad,
coordinados por semáforos contadores:

| Hilo | Espera | Hace |
|---|---|---|
| `hilo_largo_plazo` | `sem_procesos_new` | NEW → READY |
| `hilo_corto_plazo` | `sem_procesos_ready` **y** `sem_cpus_libres` | READY → EXEC + dispatch |
| `hilo_finalizador` | `sem_procesos_exit` | Avisa a KM y libera el PCB |
| `hilo_escucha_memoria` | `recv` del socket KM | Demultiplexa respuestas asíncronas y hace `sem_post` a quien esperaba |
| `gestionar_cpu` (×N) | `recv` del socket de su CPU | Procesa el retorno del Proceso (syscall/int/exit) |
| `gestionar_io` (×N) | `recv` del socket de su IO | `OP_FIN` → despierta al primero de la cola |
| `hilo_timer_quantum` (efímero) | `usleep(RR_QUANTUM)` | Si el PID sigue en esa CPU → interrupción |
| `hilo_cronometro_suspension` (efímero) | `usleep(SUSPENSION_TIMEOUT)` | Si sigue BLOCK con el mismo `id_bloqueo` → SUSP_BLOCK |

Cada estructura compartida tiene su propio `pthread_mutex_t` (`mutex_NEW`, `mutex_READY` o el
de cada cola multinivel, `mutex_EXIT`, `mutex_lista_cpus`, `mutex_ejecuciones`,
`mutex_lista_interfaces`, `mutex_lista_global_mutex`, `mutex_lista_susp_ready`, `mutex_pid`) y
**todos los envíos al socket de KM pasan por `mutex_socket_memoria`** para que dos hilos no
intercalen bytes de paquetes distintos.

**El patrón pedido→respuesta con KM** (clave para explicar): como las respuestas de KM llegan
por el mismo socket en cualquier orden, el hilo que pide algo NO lee la respuesta; hace
`sem_wait` sobre un semáforo (del PCB o de la interfaz de IO) y `hilo_escucha_memoria`, al
recibir la respuesta, busca al dueño (por PID) y hace `sem_post`. Ejemplos:
`OP_RESPUESTA_LECTURA` → `interfaz->sem_espera_memoria`
([comunicacion_memoria.c:69-110](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c#L69-L110));
`OP_OK_MEM_ALLOC` → `pcb->sem_espera_memoria`
([comunicacion_memoria.c:184-212](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c#L184-L212)).

**Interrupciones — 3 reglas** ([disparar_interrupcion](kernel_scheduler/src/control_sc/control_sc.c#L884)):
1. Nunca dos veces a la misma víctima (`interrupcion_enviada`).
2. Nunca durante una syscall de memoria (`en_syscall_memoria` → se marca
   `interrupcion_pendiente` y se dispara cuando la syscall vuelve).
3. Siempre bajo el `mutex_interrupcion` del PCB.

**Decisión de diseño**: toda syscall que no sea de memoria **desaloja** al Proceso (vuelve por
READY o BLOCK y la CPU queda libre). `MEM_ALLOC`/`MEM_FREE` en cambio **no desalojan**: el hilo
`gestionar_cpu` espera la confirmación de KM y le re-manda `OP_PROCESO` a **la misma CPU**
([servidor.c:177-245](kernel_scheduler/src/servidor/servidor.c#L177-L245)) — el Proceso sigue
lógicamente en EXEC. Por eso en ese caso no se borra la entrada de `lista_ejecuciones` ni se
libera la CPU.

---

### 2.3 Kernel Memory

**Objetivo**: contextos + memoria de usuario con **segmentación pura** repartida entre N
Memory Sticks, con SWAP y compactación.

**Arquitectura interna en capas**:

```
servidor.c ──▶ atencion_cliente.c ──▶ atender_cpu()            (fetch/ctx/traducción)
 (poll +          (handshake y          atender_kernel_scheduler() ──▶ atencion_scheduler.c
  1 hilo           ruteo por            atender_memory_stick_...()      (alloc/free/leer/
  por cliente)     op_code)             registro de SWAP                 escribir/susp/etc.)

Dominio:  contexto_proceso.c   km_segmentos.c   km_memoria_fisica.c
          km_sticks.c          km_swap.c        km_suspension.c   km_compactacion.c
```

**Las 4 estructuras de datos centrales**:

1. **Tabla global de segmentos** — `t_segmento {pid, id_segmento, base_fisica, limite,
   swap_primer_bloque, swap_cant_bloques}` en una lista con mutex
   ([km_segmentos.c:11-21](kernel_memory/src/memoria/km_segmentos.c#L11-L21)).
   Si `base_fisica == KM_BASE_EN_SWAP` (= `UINT32_MAX`), el segmento vive en SWAP.
2. **Lista de huecos** — `t_hueco {base, tam, libre}`
   ([km_memoria_fisica.c:10-14](kernel_memory/src/memoria/km_memoria_fisica.c#L10-L14)):
   se ordena por base y se **fusionan huecos libres adyacentes** (coalescing) en cada
   liberación. BEST/WORST fit se eligen recorriéndola.
3. **Registro de sticks** — `t_stick_entry {base, size, ip, port}`
   ([km_sticks.c:27-32](kernel_memory/src/memoria/km_sticks.c#L27-L32)). La memoria física
   global es la **concatenación** de los sticks en orden de llegada: el stick nuevo recibe
   `base = base_último + size_último`. Cumple "añadir al final de la lista ampliando el
   tamaño máximo" del enunciado.
4. **Bitmap de SWAP** — `bool g_bitmap[total_bloques]`
   ([km_swap.c:110-146](kernel_memory/src/memoria/km_swap.c#L110-L146)): asignación first-fit
   de `cant` bloques **consecutivos** por segmento → un bloque jamás mezcla dos segmentos.

**Traducción (la "MMU real" vive acá)** — [km_segmentos_traducir](kernel_memory/src/memoria/km_segmentos.c#L75):

```
id_segmento     = dir_logica / SEGMENT_MAX_SIZE
desplazamiento  = dir_logica % SEGMENT_MAX_SIZE
SEG_FAULT si: el segmento no existe para ese PID,
              está en SWAP (proceso suspendido),
              o desplazamiento + tam_acceso > limite
dir_fisica      = base_fisica + desplazamiento
```

Exactamente la fórmula del enunciado, en decimal.

**Accesos multi-stick**: como un rango físico puede cruzar sticks,
`km_sticks_descomponer_rango` lo parte en **tramos** `{ip, port, offset_local, tam}`
([km_sticks.c:222-286](kernel_memory/src/memoria/km_sticks.c#L222-L286)). Ese mismo formato se
le devuelve a la CPU en `OP_TRADUCIR_DIRECCION` ([atencion_cpu.c:44-72](kernel_memory/src/atencion_cpu/atencion_cpu.c#L44-L72)):
`[cant_tramos][por tramo: ip(16B) port(8B) offset tam]`, con `cant=0` = SEG_FAULT.

**MEM_ALLOC completo** ([atender_mem_alloc](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L101)):
1. Valida `0 < tam ≤ SEGMENT_MAX_SIZE` y que el proceso exista.
2. `km_memoria_fisica_asignar(tam, BEST|WORST)`.
3. Si falla pero `total_libre ≥ tam` y `mayor_hueco < tam` → **fragmentación externa** →
   `km_compactar_memoria` y reintenta.
4. Registra el segmento (dir lógica = `id * SEGMENT_MAX_SIZE`).
5. **Inicializa el segmento en cero en el stick real** (escribe `calloc(tam)`), para que las
   primeras lecturas sean deterministas.

**Suspensión** ([km_suspension.c:128](kernel_memory/src/memoria/km_suspension.c#L128)): por
cada segmento del PID → calcular `ceil(limite / BLOCK_SIZE)` bloques → reservar consecutivos →
leer del stick → escribir bloque a bloque en SWAP → **liberar la memoria física recién cuando
la copia terminó** (orden que exige el enunciado) → marcar el segmento como en-SWAP.
La des-suspensión es el camino inverso, reasignando con BEST/WORST y regenerando las bases.

**Check "¿entra sin compactar?"** ([km_memoria_fisica_caben_asignaciones](kernel_memory/src/memoria/km_memoria_fisica.c#L279)):
copia los huecos libres y **simula** las asignaciones de todos los segmentos del candidato en
orden, sin tocar el estado real. Esta simulación honesta (con la misma estrategia BEST/WORST
que usaría de verdad) es lo que responde `OP_CHECK_ESPACIO_DES_SUSPENSION`.

**Compactación** ([km_compactar_memoria](kernel_memory/src/memoria/km_compactacion.c#L49)):
recolecta todos los segmentos residentes, los ordena por base física (`qsort`), y los va
moviendo al principio del espacio con `km_sticks_mover_rango` (leer→escribir, puede cruzar
sticks), actualizando cada base en la tabla. Espera `COMPACTION_DELAY` y reconstruye la lista
de huecos como un único hueco al final. ⚠️ Se dispara **internamente** desde `MEM_ALLOC`, sin
coordinar el desalojo de CPUs con el Scheduler (ver bug B2).

**Estado final del proceso**: al finalizar, KM appendea a `procesos_terminados.log` un dump con
timestamp, registros finales y la tabla de segmentos completa
([contexto_proceso.c:315-358](kernel_memory/src/contexto_proceso/contexto_proceso.c#L315-L358)).
Buen material para mostrar en la corrección.

---

### 2.4 CPU

**Objetivo**: interpretar el pseudocódigo simulando el ciclo de instrucción.

**Archivos**: [cpu.c](cpu/src/cpu.c) (loop principal + reporte al Scheduler),
[ciclo.c](cpu/src/ciclo/ciclo.c) (las 4 etapas + las 18 instrucciones),
[ms_direct.c](cpu/src/ms_direct/ms_direct.c) (traducción + acceso directo al stick),
[actualizar_registros.c](cpu/src/actualizar_registros/actualizar_registros.c) (contexto).

**El ciclo** ([ciclo_instruccion](cpu/src/ciclo/ciclo.c#L367)):

```
while (1) {
    linea = fetch(pid, PC)            // OP_FETCH_INSTRUCCION a KM (con INSTRUCTION_DELAY)
    inst  = decode(linea)             // strtok + strdup de parámetros
    res   = execute(inst)             // tabla de punteros a función indexada por el enum
    if (res != CONTINUAR_SIN_PC) PC++ // JNZ/SET PC omiten el ++ (footnote 2 del enunciado)
    if (check_interrupt())  return MOTIVO_INTERRUPCION   // select() no bloqueante
    if (res == ERROR)       return MOTIVO_SEG_FAULT
    if (res == SYSCALL)     return MOTIVO_EXIT | MOTIVO_SYSCALL
}
```

- **Fetch**: pide a KM la instrucción por `(pid, PC)`; KM la sirve desde el array en RAM.
- **Decode**: mapea el token a un enum; los parámetros se guardan como strings duplicados.
- **Execute**: `tabla_execute[inst.tipo](inst, regs)`
  ([ciclo.c:317-336](cpu/src/ciclo/ciclo.c#L317-L336)). Las instrucciones "de CPU"
  (NOOP/SET/SUM/SUB/JNZ/COPY_MEM/MOV_IN/MOV_OUT) se resuelven localmente; las 10 syscalls
  devuelven `SYSCALL` y el main las serializa hacia el Scheduler con su payload específico.
- **Check Interrupt**: `select` con timeout 0 sobre el socket del Scheduler
  ([ciclo.c:340-356](cpu/src/ciclo/ciclo.c#L340-L356)); si hay `OP_INTERRUPT`, se corta el
  ciclo, se actualiza el contexto en KM y se devuelve `OP_PROCESO_INTERRUPTED` — el orden
  exacto que pide el enunciado.

**Acceso a memoria**:
- `obtener_registro(nombre)` devuelve `{ptr, tamaño}` — así `SET AX 6` escribe 1 byte y
  `SET EAX 6` escribe 4, sin castear a mano ([ciclo.c:80-99](cpu/src/ciclo/ciclo.c#L80-L99)).
- `MOV_IN reg, reg_dir` / `MOV_OUT reg_dir, reg`: piden traducción a KM
  (`cpu_traducir_dir`) y leen/escriben **directo** en el stick (`cpu_ms_leer/escribir`).
  ⚠️ usan el formato de respuesta de un solo tramo, que ya no coincide con lo que KM manda
  (ver bug B4).
- `COPY_MEM reg_tam`: traduce SI y DI con la variante **multi-tramo**
  (`cpu_traducir_dir_multi`), lee todos los tramos de origen a un buffer y los escribe en los
  tramos de destino ([ciclo.c:153-209](cpu/src/ciclo/ciclo.c#L153-L209)). Esta sí matchea el
  protocolo actual de KM.

**Decisiones para justificar**:
- *Globals `g_fd_km`, `g_pid_actual`, `g_cpu_id`* ([cpu.h:30-32](cpu/src/cpu.h#L30-L32)):
  las funciones execute tienen firma fija `(t_instruccion, t_registros*)`; como la CPU es
  monoproceso (ejecuta un solo Proceso a la vez), las globals no generan carreras y evitan
  enhebrar el contexto por toda la tabla de funciones. Está documentado en el propio header.
- *Un log por CPU* (`cpu_<id>.log`), como exige el enunciado ([cpu.c:37-40](cpu/src/cpu.c#L37-L40)).
- Existe un hilo alternativo de escucha ([interrupciones.c](cpu/src/interrupciones/interrupciones.c))
  que **no se usa**: se prefirió `select` para no compartir el socket entre dos hilos lectores.

---

### 2.5 Memory Stick

**Objetivo**: simular un chip de RAM. [memory_stick.c](memory_stick/src/memory_stick.c).

- `main` recibe el tamaño por argv y hace **`malloc(tamaño)`** (literal del enunciado) +
  `memset` a 0 ([main.c:22-29](memory_stick/src/main.c#L22-L29)).
- Se conecta a KM (`OP_STICK`), informa **tamaño** y **puerto de escucha** — este último es un
  agregado nuestro para que KM pueda decirle a las CPUs dónde encontrarlo (el enunciado permite
  añadir información extra).
- Servidor **multihilo**: un hilo por CPU conectada
  ([iniciar_servidor_memory_stick](memory_stick/src/memory_stick.c#L116)).
- `OP_MS_LEER [dir][tam]` → valida rango contra `tam_total`, espera `MEMORY_DELAY`, responde
  los bytes. `OP_MS_ESCRIBIR [dir][tam][datos]` → valida, espera, `memcpy` al buffer y responde
  `OP_MS_OK_ESCRITURA` (la confirmación que pide el enunciado).
- Las direcciones que recibe **siempre empiezan en 0 para este stick** — la resta
  `dir_global - base_stick` la hizo KM al armar el tramo. Cumple "las direcciones físicas
  arrancarán en 0 para el Memory Stick en cuestión".
- Extra útil para el coloquio: loguea un **preview hexadecimal** de cada lectura/escritura
  ([log_hex_preview](memory_stick/src/memory_stick.c#L24)).

### 2.6 SWAP

**Objetivo**: persistir segmentos de procesos suspendidos. [swap/src/main.c](swap/src/main.c).

- Archivo único: `open(SWAP_FILE_PATH, O_RDWR|O_CREAT)` + `ftruncate(SWAP_FILE_SIZE)`.
- Al conectar a KM (`OP_SWAP`) informa **tamaño total y tamaño de bloque** — como exige el
  enunciado, para que KM administre los bloques.
- **Cero estructura administrativa**: solo sabe leer/escribir el bloque N con
  `pread/pwrite(fd, ..., nro_bloque * BLOCK_SIZE)` ([main.c:48-118](swap/src/main.c#L48-L118)).
  `pread/pwrite` son atómicos respecto del offset → no hay carreras de `lseek`.
- Valida `nro_bloque` contra el tamaño del archivo con aritmética de 64 bits para evitar
  overflow ([bloque_valido](swap/src/main.c#L44)).
- Responde `OP_SWAP_OK` a escrituras y el bloque completo a lecturas; `OP_ERROR` ante pedido
  inválido.

### 2.7 IO

**Objetivo**: simular SLEEP / STDIN / STDOUT según el argumento. [io/src/main.c](io/src/main.c),
[operaciones.c](io/src/operaciones_IO/operaciones.c).

- Handshake: `OP_IO` + tipo (`io_tipo`). El Scheduler crea una `t_interfaz_io` con su propia
  cola de bloqueados y su mutex.
- **SLEEP**: recibe `[pid][ms]`, loguea `Inicio de IO` y `Haciendo sleep por N milisegundos.`,
  hace `usleep(ms * 1000)` (la conversión ms→µs de la nota al pie del enunciado) y responde
  `OP_FIN`.
- **STDOUT**: recibe `[pid][tam][datos]` (el Scheduler ya le trajo los bytes desde KM),
  imprime por pantalla y al log (`## PID: %d - %.*s`), responde `OP_FIN`.
- **STDIN**: recibe `[pid][tam]`, pide por teclado (`Ingrese N caracteres:`), lee con `fgets`
  y **rellena con `\0`** hasta `tam` si el input fue más corto, y devuelve los bytes
  (⚠️ el formato de esta respuesta no coincide con lo que espera el Scheduler — bug B5).

---

## 3. Enunciado ↔ Código, punto por punto

### ✔️ Checklist rápido

| Requisito del enunciado | Estado | Dónde |
|---|---|---|
| Scheduler: conexión a KM + servidor multihilo siempre a la escucha | ✅ | [main.c:43-122](kernel_scheduler/src/main.c#L43-L122), [servidor.c:5](kernel_scheduler/src/servidor/servidor.c#L5) |
| Proceso inicial PID 0 con prioridad máxima | ✅ | [crear_proceso_inicial](kernel_scheduler/src/control_sc/control_sc.c#L161) (`crear_pcb(0, 0, …)`) |
| CPUs conectables/desconectables en caliente | ✅ | alta en [servidor.c:59-73](kernel_scheduler/src/servidor/servidor.c#L59-L73), baja en [servidor.c:94-112](kernel_scheduler/src/servidor/servidor.c#L94-L112) |
| Largo plazo NEW→READY sin restricción | ✅ | [hilo_largo_plazo](kernel_scheduler/src/control_sc/control_sc.c#L235) |
| BSOD ante corrupción de memoria | ❌ | KM nunca envía `OP_NOTIF_BSOD`; el handler solo loguea (bug B3) |
| Mediano plazo: BLOCK→SUSP_BLOCK por timeout | ✅ | [hilo_cronometro_suspension](kernel_scheduler/src/control_sc/control_sc.c#L906) |
| Des-suspensión por prioridad + antigüedad, sin disparar compactación | ✅ | [intentar_des_suspender_procesos](kernel_scheduler/src/control_sc/control_sc.c#L956) + simulación en KM |
| Corto plazo FIFO / RR / CMN por config | ✅ | [planificar_segun_algoritmo](kernel_scheduler/src/control_sc/control_sc.c#L312) |
| CMN: una cola por prioridad, algoritmo por cola, sin retroalimentación | ✅ | [iniciar_estructuras](kernel_scheduler/src/control_sc/control_sc.c#L71) |
| Desalojo entre colas (QUEUE_PREEMPTION) | ✅ | [meter_en_ready](kernel_scheduler/src/control_sc/control_sc.c#L796) |
| Desalojo por compactación (protocolo KM↔KS) | ⚠️ | El lado Scheduler existe ([comunicacion_memoria.c:147-182](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c#L147-L182)) pero KM nunca lo dispara (bug B2) |
| Desalojados por compactación al **principio** de READY | ✅ (código) | `list_add_in_index(cola, 0, pcb)` en [manejar_retorno_proceso](kernel_scheduler/src/control_sc/control_sc.c#L458-L478) |
| Mutex CREATE/LOCK/UNLOCK con colas | ✅ | [manejar_protocolo_mutex](kernel_scheduler/src/control_sc/control_sc.c#L643) |
| Herencia de prioridades + restauración | ✅ | [control_sc.c:703-727](kernel_scheduler/src/control_sc/control_sc.c#L703-L727) |
| IO: EXEC→BLOCK + despachar otro Proceso | ✅ | [manejar_retorno_proceso](kernel_scheduler/src/control_sc/control_sc.c#L483) |
| STDOUT: KS pide bytes a KM y los manda a la IO | ✅ | [enviar_peticion_a_io_externo](kernel_scheduler/src/control_sc/control_sc.c#L615-L631) |
| STDIN: IO devuelve bytes y KS los escribe en KM | ⚠️ | El circuito existe pero IO y KS no coinciden en el formato (bug B5) |
| KM: contexto por PID, registros en 0 | ✅ | [ctx_crear](utils/src/utils/protocolos.c#L114) + [km_crear_contexto…](kernel_memory/src/contexto_proceso/contexto_proceso.c#L124) |
| KM: archivo de pseudocódigo por PID, path relativo a SCRIPTS_BASEPATH | ✅ | [contexto_proceso.c:180-207](kernel_memory/src/contexto_proceso/contexto_proceso.c#L180-L207) |
| KM: enviar/recibir contexto con la CPU | ✅ | [atencion_cliente.c:163-204](kernel_memory/src/servidor/atencion_cliente.c#L163-L204) |
| Segmentación pura: tabla por PID con base y límite | ✅ | [km_segmentos.c](kernel_memory/src/memoria/km_segmentos.c) |
| Sticks: informan tamaño, se agregan al final, amplían memoria, notifican a KS | ✅ | [atencion_cliente.c:319-349](kernel_memory/src/servidor/atencion_cliente.c#L319-L349) |
| Desconexión de stick → notificar corrupción | ❌ | Notifica delta negativo de memoria, no corrupción/BSOD (bug B3) |
| MEM_ALLOC: pid + id + tamaño; BEST/WORST por config | ✅ | [atender_mem_alloc](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L101), [elegir_hueco](kernel_memory/src/memoria/km_memoria_fisica.c#L91) |
| Compactación cuando hay espacio no contiguo | ⚠️ | Existe y funciona, pero interna a KM (bug B2) |
| MEM_FREE: eliminar entrada + marcar espacio libre | ✅ | [atender_mem_free](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L172) |
| Suspensión: mover de a 1 segmento, liberar después de copiar | ✅ | [mover_segmento_a_swap](kernel_memory/src/memoria/km_suspension.c#L43) |
| Bloques de SWAP exclusivos por segmento | ✅ | bitmap + bloques consecutivos ([km_swap.c:110](kernel_memory/src/memoria/km_swap.c#L110)) |
| Des-suspensión: restaurar segmentos y regenerar tabla | ✅ | [restaurar_segmento_desde_swap](kernel_memory/src/memoria/km_suspension.c#L90) |
| Finalización: liberar todo | ✅ | [km_proceso_finalizar](kernel_memory/src/contexto_proceso/contexto_proceso.c#L360) |
| Lectura/Escritura de datos con traducción | ✅ | [atender_leer/escribir_memoria](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L348-L445) |
| CPU: ciclo completo F-D-E-CI | ✅ | [ciclo.c](cpu/src/ciclo/ciclo.c) |
| CPU: 18 instrucciones del enunciado | ✅ (MOV_IN/OUT con bug de protocolo B4) | [ciclo.c:103-314](cpu/src/ciclo/ciclo.c#L103-L314) |
| PC+1 salvo modificación previa | ✅ | [ciclo.c:381-383](cpu/src/ciclo/ciclo.c#L381-L383) |
| MMU con fórmula decimal + SEG_FAULT | ✅ | [km_segmentos_traducir](kernel_memory/src/memoria/km_segmentos.c#L75) |
| Peticiones que cruzan sticks: dividir y consolidar | ✅ | [km_sticks_descomponer_rango](kernel_memory/src/memoria/km_sticks.c#L222) + COPY_MEM |
| Devolver Proceso a KS con SEG_FAULT | ⚠️ | CPU lo manda (`OP_PROCESO_SEG_FAULT`) pero el Scheduler no lo finaliza (bug B6) |
| Memory Stick completo | ✅ | [memory_stick.c](memory_stick/src/memory_stick.c) |
| SWAP completo | ✅ | [swap/src/main.c](swap/src/main.c) |
| IO: 3 tipos, recorte/relleno STDIN | ✅ (formato STDIN→KS con bug B5) | [operaciones.c](io/src/operaciones_IO/operaciones.c) |
| Config sin recompilar (todos los campos del enunciado) | ✅ | los 6 `.config` |
| Logs mínimos y obligatorios | ⚠️ | Mayoría presentes; faltan/difieren algunos formatos (ver §6, bug B7) |

### Flujos distribuidos completos (para contar de memoria)

**A. INIT_PROC (creación de proceso en runtime)**
1. CPU ejecuta `INIT_PROC archivo prioridad` → syscall → `OP_INIT_PROC [pid][path][prio]` al KS.
2. KS ([servidor.c:163-176](kernel_scheduler/src/servidor/servidor.c#L163-L176)): toma un PID
   nuevo bajo `mutex_pid`, crea el PCB con esa prioridad, manda `OP_CREAR_CONTEXTO_PROCESO` a
   KM, encola en NEW (`sem_post new`) **y devuelve al proceso creador a READY**.
3. KM arma la ruta absoluta, carga instrucciones, registra contexto, responde
   `OP_NOTIF_CONTEXTO_CREADO`.

**B. STDOUT (el flujo estrella para explicar, porque cruza 4 módulos)**
1. CPU: `STDOUT AX BX` → syscall → lee dirección y tamaño **de los registros** y manda
   `OP_STDOUT [pid][dir][tam]` al KS ([cpu.c:131-144](cpu/src/cpu.c#L131-L144)).
2. KS: proceso EXEC→BLOCK, `id_bloqueo_actual++`, arranca cronómetro de suspensión, elige la
   interfaz STDOUT **con menor cola** y encola la petición. Si es la primera, la despacha ya.
3. Despacho ([control_sc.c:615-631](kernel_scheduler/src/control_sc/control_sc.c#L615-L631)):
   KS manda `OP_LEER_MEMORIA [pid][dir][tam]` a KM y duerme en
   `interfaz->sem_espera_memoria`.
4. KM: traduce lógica→física (SEG_FAULT ⇒ devuelve ceros), lee del/los stick(s) por tramos,
   responde `OP_RESPUESTA_LECTURA [pid][len][bytes]`.
5. `hilo_escucha_memoria` del KS: busca la interfaz STDOUT cuyo primer bloqueado sea ese PID,
   deja los bytes en `dato_compartido` y hace `sem_post`.
6. KS manda `[pid][tam][datos]` a la IO; la IO imprime y responde `OP_FIN`.
7. `gestionar_io`: saca la petición, loguea `finalizó IO y pasa a READY`, `despertar_proceso`
   (READY o SUSP_READY según cómo lo encontró el timeout), y despacha la siguiente petición
   de la cola si la hay.

**C. Suspensión completa (mediano plazo)**
1. Al entrar a BLOCK se lanzó un cronómetro con el par (pcb, `id_bloqueo`).
2. Vence `SUSPENSION_TIMEOUT`: si `estado == BLOCK` **y** `id_bloqueo_actual` no cambió
   (o sea: sigue siendo *este* bloqueo y no uno posterior) → SUSP_BLOCK +
   `OP_SUSPENDER_PROCESO [pid]` a KM.
3. KM mueve cada segmento a SWAP (leer stick → escribir bloques → liberar físico → marcar).
4. Cuando la IO termina, `despertar_proceso` lo ve SUSP_BLOCK → SUSP_READY, timestamp, a
   `lista_susp_ready`.
5. Ante `OP_NOTIF_MEMORIA` (se conectó un stick) el KS ordena `lista_susp_ready` por
   **prioridad y luego antigüedad** ([ordenar_suspendidos…](kernel_scheduler/src/control_sc/control_sc.c#L945)),
   y por cada candidato pregunta `OP_CHECK_ESPACIO_DES_SUSPENSION`; KM **simula** las
   asignaciones sobre una copia de los huecos. Si entra sin compactar →
   `OP_DES_SUSPENDER_PROCESO` + READY.

**D. MEM_ALLOC (y dónde se rompe hoy)**
1. CPU → `OP_MEM_ALLOC [pid][id][tam]` al KS.
2. KS marca `en_syscall_memoria = true` (bloquea interrupciones sobre él), reenvía a KM y
   duerme en `pcb->sem_espera_memoria`.
3. KM asigna (con compactación interna si hace falta), registra el segmento y lo inicializa
   en cero en el stick. **Debería** responder `OP_OK_MEM_ALLOC [pid]`… **pero no lo envía
   nunca** (bug B1) → el `sem_wait` del paso 2 no despierta jamás.
4. (Cuando se arregle) el KS re-manda `OP_PROCESO` a la misma CPU — el proceso no pierde la
   CPU por una syscall de memoria — y dispara la interrupción pendiente si hubo alguna
   durante la syscall.

### Tabla de configuración (los 6 archivos cumplen el enunciado)

| Módulo | Campos del enunciado | Extras nuestros (permitidos) |
|---|---|---|
| Scheduler | LOG_LEVEL, PLANIFICATION_ALGORITHM, QUEUES_ALGORITHMS, RR_QUANTUM, QUEUE_PREEMPTION, SUSPENSION_TIMEOUT | IP/PORT_KERNELMEMORY, PORT |
| Kernel Memory | LOG_LEVEL, SEGMENT_MAX_SIZE, ALLOCATION_STRATEGY, INSTRUCTION_DELAY, COMPACTION_DELAY, SCRIPTS_BASEPATH | PORT |
| CPU | LOG_LEVEL | IP/PUERTO_SCHEDULER, IP/PUERTO_MEMORY |
| Memory Stick | LOG_LEVEL, MEMORY_DELAY | KERNEL_MEMORY_IP/PORT, LISTEN_PORT |
| SWAP | LOG_LEVEL, SWAP_FILE_PATH, SWAP_FILE_SIZE, BLOCK_SIZE | KERNEL_MEMORY_IP/PORT |
| IO | LOG_LEVEL | IP/PUERTO_KERNEL_SCHEDULER |

---

## 4. Guion oral sugerido

*(Está escrito para decirlo, no para leerlo. Repartir los bloques entre los 5.)*

**[Apertura — 1 min]**
«Nuestro TP implementa el sistema distribuido del enunciado con siete módulos en C que se
comunican por sockets TCP. Lo primero que decidimos fue centralizar todo el protocolo en una
biblioteca compartida: cada mensaje viaja como código de operación, tamaño y payload, y la
serialización se hace con un buffer posicional. Esa decisión nos ahorró la clase de bugs más
común en un TP distribuido: dos módulos interpretando distinto el mismo mensaje.»

**[Scheduler y concurrencia — 3 min]**
«El Kernel Scheduler implementa el modelo de siete estados. El diseño de concurrencia es *un
hilo por responsabilidad*: un hilo de largo plazo que mueve de NEW a READY, uno de corto plazo
que despacha a las CPUs, uno finalizador, un hilo por cada CPU conectada, uno por cada interfaz
de IO, y un único hilo que escucha las respuestas asíncronas de Memory. La sincronización es
con semáforos contadores: el corto plazo espera "hay procesos en READY" **y** "hay CPUs
libres", que es literalmente la condición de despacho. Y como las respuestas de Memory llegan
en cualquier orden por un único socket, el hilo que pide algo se duerme en un semáforo de su
PCB y el hilo escucha lo despierta cuando llega su respuesta — un patrón pedido/respuesta
asíncrono clásico.»

**[Corto plazo — 2 min]**
«Soportamos FIFO, RR y Colas Multinivel por archivo de configuración. En multinivel hay una
cola por prioridad, cada una con su propio algoritmo interno, y siempre atendemos la cola no
vacía de mayor prioridad. El quantum lo implementa un hilo que duerme y, al despertar,
verifica que *ese* PID siga en *esa* CPU antes de interrumpir — si el proceso ya salió por
otra razón, la interrupción no se manda. El desalojo entre colas compara al recién llegado con
el peor proceso en ejecución y lo desaloja si corresponde. Y las interrupciones tienen dos
reglas: nunca dos veces a la misma víctima, y nunca en medio de una syscall de memoria — en
ese caso queda pendiente y se dispara al volver.»

**[Mediano plazo y mutex — 2 min]**
«Por cada bloqueo lanzamos un cronómetro con un *número de versión* del bloqueo: si al vencer
el timeout el proceso sigue bloqueado por esa misma causa, pasa a suspendido y Memory manda
sus segmentos a SWAP. Para volver, ordenamos por prioridad y antigüedad y le preguntamos a
Memory si el proceso entra *sin* disparar compactación: Memory lo responde simulando las
asignaciones sobre una copia de sus huecos libres, sin tocar el estado real. Los mutex viven
en el Scheduler con herencia de prioridades: si un proceso más prioritario se bloquea
esperando un mutex tomado, el dueño hereda esa prioridad —y en multinivel lo reubicamos de
cola— hasta que libera, donde recupera la original.»

**[Memoria — 3 min]**
«Kernel Memory implementa segmentación pura. La memoria física es la concatenación de todos
los Memory Sticks en orden de llegada: cada stick nuevo amplía el espacio y se notifica al
Scheduler, que aprovecha para intentar des-suspender procesos — eso es el *hot-plug* del
título del TP. Un acceso puede cruzar sticks, así que toda lectura o escritura se descompone
en tramos, uno por stick, y se consolida el resultado. Los huecos libres se administran con
Best o Worst Fit por configuración, con fusión de huecos adyacentes al liberar. La traducción
usa la fórmula del enunciado en decimal: segmento = dirección dividido tamaño máximo, offset =
resto, y Segmentation Fault si el offset más el tamaño del acceso supera el límite. Cuando un
ALLOC no encuentra hueco contiguo pero el espacio total alcanza, detectamos fragmentación
externa y compactamos: ordenamos los segmentos por base y los corremos al principio,
actualizando todas las tablas.»

**[CPU y periféricos — 2 min]**
«La CPU hace Fetch a Memory —que responde con un delay configurable—, Decode con tokenizado,
Execute con una tabla de punteros a función, y Check Interrupt con un select no bloqueante.
Decisión importante: para MOV_IN, MOV_OUT y COPY_MEM la CPU le pide a Memory solo la
*traducción* y accede directo al Memory Stick; Memory no hace de proxy de datos, así no se
vuelve cuello de botella. El Memory Stick es un malloc con un servidor multihilo y latencia
simulada. El SWAP es un archivo por bloques con pread/pwrite, sin estructura administrativa,
como pide el enunciado. Y el módulo IO cambia de comportamiento según el argumento: SLEEP
duerme, STDOUT imprime, STDIN lee de teclado recortando o rellenando con ceros.»

**[Cierre honesto — 1 min]**
«El circuito completo de planificación con IO funciona de punta a punta y está en los logs.
Somos conscientes de que quedaron tres puntos de integración a cerrar: la confirmación de
MEM_ALLOC de Memory al Scheduler, la coordinación del desalojo de CPUs antes de compactar
—hoy la compactación es interna a Memory, y el protocolo del lado del Scheduler está escrito
pero sin disparar— y el BSOD ante desconexión de un stick. Sabemos exactamente dónde va cada
pieza y podemos explicar cómo se cierra cada una.»

---

## 5. Preguntas probables con respuesta modelo

### Arquitectura y comunicación

**P1. ¿Por qué el Scheduler necesita que Memory esté levantado antes?**
Porque crear cualquier Proceso —incluido el PID 0 del arranque— requiere que Memory arme su
contexto de ejecución. Por eso [main.c:43-51](kernel_scheduler/src/main.c#L43-L51) reintenta
la conexión cada 5 segundos antes de abrir siquiera su propio servidor. Es la dependencia que
dibuja la flecha KS→KM del enunciado.

**P2. ¿Cómo identifican qué tipo de módulo se les conecta?**
Por el primer op_code del handshake: `OP_CPU`, `OP_SCH`, `OP_STICK`, `OP_SWAP`, `OP_IO`.
El servidor responde un ack y rutea a la función de atención correspondiente
([atencion_cliente.c:302](kernel_memory/src/servidor/atencion_cliente.c#L302) en KM,
[atender_cliente](kernel_scheduler/src/servidor/servidor.c#L35) en KS).

**P3. ¿Qué viaja exactamente en un mensaje?**
El formato estándar es `[op_code 4B][tamaño 4B][payload]` armado por `enviar_paquete`. El
payload se serializa campo a campo con `t_buffer` (enteros crudos little-endian, strings con
longitud prefijada). Para el camino caliente CPU→KM (fetch, contexto, traducción) usamos
secuencias de campos sin el sobre, por simplicidad.

**P4. ¿Por qué la CPU accede directo al Memory Stick en vez de pasar por Memory?**
Para que Memory no sea proxy de datos en cada acceso. Memory hace solo lo que le es propio
—la traducción con la tabla de segmentos— y devuelve `ip:puerto:offset` por tramo; la CPU
abre la conexión al stick y transfiere. Con varias CPUs, los datos viajan en paralelo
directo a los sticks en vez de serializarse por Memory.

**P5. ¿Cómo soportan el "hot-plug" de memoria que da nombre al TP?**
Un stick puede conectarse en cualquier momento: informa su tamaño, KM lo registra al final
del espacio físico (base = suma de los anteriores), agrega el hueco libre y notifica
`OP_NOTIF_MEMORIA` al Scheduler, que dispara el intento de des-suspensión
([atencion_cliente.c:319-349](kernel_memory/src/servidor/atencion_cliente.c#L319-L349)).

**P6. ¿Y si un stick se desconecta?**
KM detecta el cierre del socket, quita su rango del espacio físico y de la lista de sticks, y
notifica al Scheduler con delta negativo. *Autocrítica que conviene adelantar*: el enunciado
pide notificar **corrupción** y terminar con BSOD; hoy solo restamos memoria y el handler de
BSOD del Scheduler únicamente loguea (bug B3).

### Concurrencia y sincronización

**P7. ¿Cómo evitan que dos hilos escriban mezclado en el socket de Memory?**
Todo `enviar_paquete` hacia KM está envuelto en `mutex_socket_memoria`. Y solo **un** hilo lee
de ese socket (`hilo_escucha_memoria`), así que no hay carreras de lectura.

**P8. Si las respuestas de Memory son asíncronas, ¿cómo sabe cada hilo cuál es la suya?**
Toda respuesta lleva el PID. El hilo que pidió duerme en un semáforo propio
(`pcb->sem_espera_memoria` o `interfaz->sem_espera_memoria`); `hilo_escucha_memoria` busca
al dueño por PID y hace `sem_post`. Es un patrón de *future* casero con semáforos.

**P9. ¿Por qué semáforos contadores y no variables de condición?**
Porque modelan exactamente recursos contables: cantidad de procesos en NEW/READY/EXIT y
cantidad de CPUs libres. `sem_wait(ready); sem_wait(cpus_libres);` en el corto plazo es la
condición de despacho escrita literalmente, sin spurious wakeups ni predicados.

**P10. ¿Qué pasa si llega una interrupción mientras el proceso hace MEM_ALLOC?**
No se envía: `disparar_interrupcion` ve `en_syscall_memoria` y marca `interrupcion_pendiente`
([control_sc.c:893-896](kernel_scheduler/src/control_sc/control_sc.c#L893-L896)). Cuando la
syscall vuelve, `gestionar_cpu` la dispara ([servidor.c:211-214](kernel_scheduler/src/servidor/servidor.c#L211-L214)).
Así el contexto nunca se desaloja a mitad de una operación de memoria.

**P11. ¿Cómo evitan interrumpir dos veces a la misma CPU?**
Flag `interrupcion_enviada` protegida por el `mutex_interrupcion` del PCB; se resetea recién
cuando el proceso vuelve a despacharse. Sin esto, quantum y desalojo por prioridad podrían
mandar dos `OP_INTERRUPT` y el segundo desincronizaría el stream de la CPU.

**P12. El quantum vence pero el proceso ya salió de la CPU, ¿qué pasa?**
Nada, y es a propósito: `hilo_timer_quantum` verifica con `existe_en_lista(socket, pid)` que
*ese* PID siga en *esa* CPU antes de interrumpir ([control_sc.c:339-358](kernel_scheduler/src/control_sc/control_sc.c#L339-L358)).
El timer no se cancela; se vuelve inofensivo.

**P13. ¿Y el análogo para la suspensión?**
El `id_bloqueo_actual` del PCB: se incrementa en **cada** entrada a BLOCK. El cronómetro
captura el valor al arrancar y al despertar exige `estado == BLOCK && id_bloqueo_actual ==
capturado` ([control_sc.c:912](kernel_scheduler/src/control_sc/control_sc.c#L912)). Así un
timeout viejo no puede suspender un bloqueo nuevo.

**P14. ¿Granularidad de locks: por qué un mutex por cola y no uno global?**
Para que el largo plazo, el corto plazo y N hilos de CPU trabajen en paralelo sin
serializarse entre sí. Cada lista tiene su mutex y las secciones críticas son de pocas
líneas; los deadlocks se evitan porque casi nunca se toman dos locks anidados.

### Planificación

**P15. Expliquen el recorrido exacto del algoritmo CMN.**
`lista_colas_multinivel[i]` es la cola de prioridad `i` (0 = máxima), construida desde
`QUEUES_ALGORITHMS` en el config. `planificar_segun_algoritmo` recorre `i = 0..n` y toma el
primer proceso de la primera cola no vacía ([control_sc.c:314-326](kernel_scheduler/src/control_sc/control_sc.c#L314-L326)).
No hay retroalimentación: la cola de un proceso solo cambia si cambia su prioridad (herencia).

**P16. ¿Cómo funciona el desalojo entre colas?**
Al entrar un proceso a READY con CMN y `QUEUE_PREEMPTION=TRUE`, si todas las CPUs están
ocupadas se busca el proceso en EXEC de **peor** prioridad; si es peor que el que llegó, se
lo interrumpe con el log obligatorio ([control_sc.c:796-832](kernel_scheduler/src/control_sc/control_sc.c#L796-L832)).
Elegimos a la peor víctima, no a cualquiera, para minimizar la inversión.

**P17. ¿En FIFO y RR la prioridad influye?**
No: hay una única `cola_READY` y se sirve por orden de llegada; en RR se suma solo el
quantum. Es exactamente lo que pide el enunciado ("en FIFO y RR la prioridad no tendrá
injerencia alguna").

**P18. ¿Por qué un proceso interrumpido durante la compactación va al *principio* de READY?**
Requisito explícito del enunciado: los desalojados por compactación se recolocan al frente
para que no pierdan su turno por una causa ajena a ellos. Está implementado con
`list_add_in_index(cola, 0, pcb)` en el caso `OP_PROCESO_INTERRUPTED` con
`compactacion_en_curso` ([control_sc.c:460-478](kernel_scheduler/src/control_sc/control_sc.c#L460-L478)).

**P19. ¿Qué pasa tras un MEM_ALLOC: el proceso vuelve a READY?**
No: sigue en EXEC. `gestionar_cpu` espera la confirmación y re-manda `OP_PROCESO` a la misma
CPU. Decisión de diseño: una syscall de memoria es corta y desalojar implicaría pagar dos
cambios de contexto; el enunciado no obliga a replanificar ahí. Las demás syscalls sí
desalojan.

### Mutex y prioridades

**P20. Muestren la herencia de prioridades en el código.**
En `MUTEX_LOCK` sobre mutex tomado: si `pcb->prioridad_actual < duenio->prioridad_actual`
(número menor = más prioritario), el dueño hereda: `duenio->prioridad_actual =
pcb->prioridad_actual`, log de cambio de prioridad, y en CMN `actualizar_en_colas_ready` lo
muda de cola ([control_sc.c:703-711](kernel_scheduler/src/control_sc/control_sc.c#L703-L711)).
En `MUTEX_UNLOCK` se restaura `prioridad_original`.

**P21. ¿Qué pasa al liberar un mutex con procesos esperando?**
FIFO: el primero de `mutex->bloqueados` se convierte en dueño directamente (el mutex nunca
queda "libre" si hay cola — evita que un tercero se lo robe) y se lo despierta con
`despertar_proceso`, que decide READY o SUSP_READY según si el timeout de suspensión lo
alcanzó ([control_sc.c:729-740](kernel_scheduler/src/control_sc/control_sc.c#L729-L740)).

**P22. ¿`MUTEX_LOCK` de un mutex inexistente?**
Finalizamos el proceso con motivo `INVALID_RESOURCE`
([control_sc.c:669-673](kernel_scheduler/src/control_sc/control_sc.c#L669-L673)): pedir un
recurso que no existe es un error del programa, análogo al SEG_FAULT en memoria.

**P23. ¿Los mutex del TP y los `pthread_mutex_t` son lo mismo?**
No, y es una distinción que seguro preguntan: los `t_kernel_mutex` son **objetos de
planificación** para los Procesos simulados (bloquean PCBs, tienen cola FIFO, herencia). Los
`pthread_mutex_t` protegen las estructuras internas del propio Scheduler (por ejemplo, cada
`t_kernel_mutex` tiene un `mutex_instancia` de pthread para que dos hilos de CPU no procesen
LOCK/UNLOCK del mismo mutex a la vez).

### Memoria

**P24. ¿Cómo representan la memoria física si está repartida en varios sticks?**
Espacio global lineal = concatenación de sticks: cada stick registra `base` (suma de tamaños
anteriores) y `size` ([km_sticks.c:69-76](kernel_memory/src/memoria/km_sticks.c#L69-L76)).
Los huecos libres viven en otra estructura ([km_memoria_fisica.c](kernel_memory/src/memoria/km_memoria_fisica.c)).
Separar "dónde están los bytes" (sticks) de "qué está libre" (huecos) simplifica la
compactación y la desconexión.

**P25. Best Fit vs Worst Fit: dónde y cómo.**
`elegir_hueco` recorre los huecos libres que alcanzan y se queda con el más chico (BEST,
minimiza sobrante) o el más grande (WORST, deja sobrantes útiles)
([km_memoria_fisica.c:91-113](kernel_memory/src/memoria/km_memoria_fisica.c#L91-L113)).
Al asignar, el hueco se recorta corriendo su base; al liberar, se agrega y se fusiona con
adyacentes.

**P26. ¿Cómo detectan que hace falta compactar?**
Condición exacta de fragmentación externa: la asignación falló **pero**
`total_libre ≥ pedido` **y** `mayor_hueco < pedido`
([atencion_scheduler.c:125-133](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L125-L133)).
Si el total no alcanza, no hay nada que compactar y el alloc falla de verdad.

**P27. Cuenten el algoritmo de compactación.**
Se recolectan todos los segmentos residentes del sistema, se ordenan por base física con
`qsort`, y se recorre manteniendo un puntero `destino` que arranca en 0: cada segmento cuya
base difiera del destino se mueve (`km_sticks_mover_rango`: leer origen → escribir destino,
tolerando cruces de stick) y se actualiza su base en la tabla; `destino += limite`. Al final,
un único hueco libre `[destino..total)` ([km_compactacion.c:49-89](kernel_memory/src/memoria/km_compactacion.c#L49-L89)).
Recorrer en orden de base garantiza que el destino nunca pisa un segmento aún no movido.

**P28. ¿Qué garantiza que un bloque de SWAP no mezcle dos segmentos?**
La asignación es **por segmento**: `km_swap_asignar_bloques(ceil(limite/BLOCK_SIZE))` marca
bloques consecutivos exclusivos en el bitmap; el último bloque puede quedar con relleno
interno, pero jamás compartido ([km_swap.c:110-146](kernel_memory/src/memoria/km_swap.c#L110-L146)).

**P29. ¿Cómo responden "¿entra sin compactar?" sin romper nada?**
`km_memoria_fisica_caben_asignaciones` **duplica** la lista de huecos libres y simula las
asignaciones de todos los segmentos del proceso, en orden y con la estrategia real
([km_memoria_fisica.c:279-305](kernel_memory/src/memoria/km_memoria_fisica.c#L279-L305)).
Estado real intacto; respuesta fiel porque usa el mismo algoritmo de elección.

**P30. ¿Qué pasa con la memoria del proceso al finalizar?**
`km_proceso_finalizar`: dump del estado final a `procesos_terminados.log`, liberación de cada
rango físico (o de los bloques de swap si estaba suspendido) vía callback, y destrucción del
contexto ([contexto_proceso.c:360-369](kernel_memory/src/contexto_proceso/contexto_proceso.c#L360-L369)).

### CPU

**P31. Recorran el ciclo de instrucción con `SUM AX BX`.**
Fetch: `OP_FETCH_INSTRUCCION(pid, PC)` a KM → «SUM AX BX». Decode: tipo `SUM`, params
`["AX","BX"]`. Execute: `obtener_registro` da punteros y tamaños (1 byte cada uno), se copian
a temporales de 32 bits, se suma, se copia de vuelta al tamaño del destino. `PC++` porque no
es `CONTINUAR_SIN_PC`. Check Interrupt: `select` a 0; si no hay nada, siguiente vuelta.

**P32. ¿Por qué `JNZ` devuelve `CONTINUAR_SIN_PC`?**
Porque ya escribió el PC y el enunciado (nota al pie 2) dice que si una instrucción modifica
el PC se omite el +1 final. `SET PC 5` cae en el caso general de SET… que devuelve
`CONTINUAR` — detalle fino: con `SET PC` el código actual igual haría PC++ después de
asignarlo. Es un caso borde conocido para revisar (ver B8-e).

**P33. ¿Cómo se materializa un SEG_FAULT?**
KM detecta la violación en la traducción y responde error (`cant=0`); en la CPU el execute
devuelve `ERROR`, el ciclo corta con `MOTIVO_SEG_FAULT`, se actualiza el contexto y se envía
`OP_PROCESO_SEG_FAULT` al Scheduler ([cpu.c:231-237](cpu/src/cpu.c#L231-L237)).
*Autocrítica*: hoy el Scheduler no tiene case para ese código y el proceso no se finaliza
(bug B6) — sabemos que falta el `finalizar_proceso(pcb, "SEG_FAULT")` en ese case.

**P34. ¿Cómo maneja la CPU un acceso que cruza dos Memory Sticks?**
Con la traducción multi-tramo: KM responde N tramos `{ip, port, offset, tam}` y la CPU los
lee/escribe en orden consolidando en un buffer único — está implementado en `COPY_MEM`
([ciclo.c:153-209](cpu/src/ciclo/ciclo.c#L153-L209)). Cumple el requisito del enunciado de
dividir la petición por sticks y consolidar el resultado como una sola operación.

**P35. ¿Qué hace exactamente Check Interrupt y por qué `select`?**
Consulta si el Scheduler mandó `OP_INTERRUPT`, sin bloquearse (`timeout {0,0}`). Elegimos
`select` sobre un hilo receptor dedicado para que el socket del Scheduler tenga **un solo
lector** y no haga falta sincronizar el estado "hay interrupción" entre hilos. El chequeo es
una vez por ciclo, que es la granularidad que pide el enunciado.

### IO y varios

**P36. ¿Cómo eligen a qué interfaz mandar una IO si hay varias del mismo tipo?**
`buscar_interfaz_por_tipo` recorre las conectadas del tipo y elige la de **menor cantidad de
bloqueados** — balanceo de carga simple ([control_sc.c:572-597](kernel_scheduler/src/control_sc/control_sc.c#L572-L597)).

**P37. ¿Por qué en STDOUT el Scheduler lee de Memory *antes* de hablar con la IO?**
Porque el enunciado define a la IO STDOUT como tonta: recibe bytes y los imprime. El
intermediario de datos entre Memory y la IO es el Scheduler ("deberá pedirle esta información
al Kernel Memory para luego enviársela a la IO"). Además la petición se despacha de a una por
interfaz: la cola de la interfaz serializa el uso del dispositivo, como un driver.

**P38. ¿Cómo cierran el sistema ordenadamente?**
`SIGINT` con `sigaction` sin `SA_RESTART`: el handler pone `seguir_corriendo = 0` y el
`accept` bloqueante retorna con error, saliendo del loop; `SIGPIPE` ignorada para que la
caída de un módulo remoto no mate al proceso ([main.c:20-29](kernel_scheduler/src/main.c#L20-L29)).
En KM el aceptador usa `poll` con timeout de 200 ms para poder mirar el flag periódicamente
([servidor.c:82-141](kernel_memory/src/servidor/servidor.c#L82-L141)).

---

## 6. Puntos débiles y bugs conocidos

> Esta sección es **interna del grupo**. Son hallazgos verificados en el código, con la
> gravedad, la evidencia y cómo defenderlo/arreglarlo. Los IDs (B1…) se citan en el resto
> del documento.

| ID | Gravedad | Resumen |
|----|----------|---------|
| B1 | 🔴 Bloqueante | KM nunca responde `OP_OK_MEM_ALLOC` / `OP_OK_MEM_FREE` → el hilo de esa CPU en el Scheduler queda dormido para siempre |
| B2 | 🔴 Enunciado | La compactación es interna a KM: nunca se pide el desalojo de CPUs al Scheduler (el protocolo del lado KS es código muerto) |
| B3 | 🔴 Enunciado | BSOD inexistente: la desconexión de un stick no dispara `OP_NOTIF_BSOD`, y el handler del KS solo loguea |
| B4 | 🔴 Funcional | `MOV_IN`/`MOV_OUT` usan el protocolo de traducción de 1 tramo; KM responde el formato multi-tramo → se interpreta mal y desincroniza el socket |
| B5 | 🔴 Funcional | STDIN roto en dos puntos: KS lee `[tam][dir]` pero la CPU manda `[dir][tam]`; y la IO responde datos crudos + `OP_FIN` cuando el KS espera `OP_FIN_CON_DATOS [len][datos]` → lo tipeado nunca se escribe en memoria |
| B6 | 🔴 Funcional | El Scheduler no tiene case para `OP_PROCESO_SEG_FAULT` → el proceso con segfault queda huérfano (nunca pasa a EXIT) |
| B7 | 🟡 Evaluable | Logs obligatorios: falta el log `Ejecutando: <INSTRUCCION>` en CPU; varios formatos difieren del enunciado; KM no conoce el ID de la CPU |
| B8 | 🟡 Menores | Colección de detalles: timeouts, carreras finas, strings sin `\0`, etc. |

### B1 — MEM_ALLOC/FREE sin confirmación (deadlock)

- **Evidencia**: el Scheduler hace `sem_wait(&pcb->sem_espera_memoria)` esperando
  `OP_OK_MEM_ALLOC` ([servidor.c:194](kernel_scheduler/src/servidor/servidor.c#L194));
  esos op_codes **no aparecen en ninguna línea de kernel_memory/** (verificado con grep).
  `atender_mem_alloc` termina con `return true` sin responder nada.
- **Por qué no explotó en las pruebas**: el script probado hacía solo STDOUT+EXIT
  (0 menciones de alloc en `kernel_scheduler.log`).
- **Fix conceptual** (chico): al final de `atender_mem_alloc`/`atender_mem_free`, armar
  `t_buffer` con el pid y `enviar_respuesta_scheduler(fd, OP_OK_MEM_ALLOC, resp, mtx)` —
  la infraestructura (`enviar_respuesta_scheduler`, el handler del KS que hace `sem_post`)
  **ya existe de ambos lados**; falta literalmente el envío.

### B2 — Compactación sin desalojo coordinado

- **Evidencia**: `km_compactar_memoria` se invoca solo desde `atender_mem_alloc`
  ([atencion_scheduler.c:130](kernel_memory/src/atencion_scheduler/atencion_scheduler.c#L130));
  `OP_COMPACTACION_NECESARIA` no se envía desde ningún lado. Todo el case del Scheduler
  (poner `compactacion_en_curso`, interrumpir a todos los EXEC, esperar
  `sem_cpus_desalojadas` N veces, mandar `OP_INICIAR_COMPACTACION`)
  ([comunicacion_memoria.c:147-176](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c#L147-L176))
  está escrito pero **nunca se ejecuta**.
- **Riesgo real**: compactar mientras una CPU lee/escribe un stick puede mover los bytes
  debajo de un acceso en vuelo.
- **Cómo defenderlo**: «El protocolo completo está implementado del lado del Scheduler
  —desalojo de todas las CPUs con interrupciones, espera con semáforo, procesos al principio
  de READY, replanificación al finalizar—; lo que falta es que Memory, en vez de compactar
  inline, envíe `OP_COMPACTACION_NECESARIA`, espere `OP_INICIAR_COMPACTACION` y responda
  `OP_COMPACTACION_FINALIZADA`. Es un cambio localizado en `atender_mem_alloc`.»

### B3 — BSOD ausente

- **Evidencia**: al desconectarse un stick, KM notifica `OP_NOTIF_MEMORIA` negativa
  ([atencion_cliente.c:273-284](kernel_memory/src/servidor/atencion_cliente.c#L273-L284));
  `OP_NOTIF_BSOD` no se envía nunca. En el Scheduler, el case solo hace `log_error`
  ([comunicacion_memoria.c:36-39](kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c#L36-L39)).
- **Fix conceptual**: en `atender_memory_stick_hasta_desconexion`, si el stick tenía
  segmentos residentes → `OP_NOTIF_BSOD`; en el KS, el case debe finalizar todos los PCBs
  (recorrer colas → EXIT) y terminar con motivo BSOD.

### B4 — MOV_IN/MOV_OUT vs protocolo multi-tramo

- **Evidencia**: KM responde SIEMPRE `[uint32 cant][tramos…]`
  ([atencion_cpu.c:16-42](kernel_memory/src/atencion_cpu/atencion_cpu.c#L16-L42)); pero
  `cpu_traducir_dir` (usado por MOV_IN/MOV_OUT) espera `[int32 resultado==0][ip][port][offset]`
  ([ms_direct.c:10-30](cpu/src/ms_direct/ms_direct.c#L10-L30)). Con 1 tramo exitoso, la CPU
  lee `cant=1` como "resultado=1 ≠ 0" → devuelve error (falso SEG_FAULT) **y deja los 32
  bytes del tramo sin leer en el socket**, desincronizando el siguiente fetch. En el caso
  contrario (SEG_FAULT real, `cant=0`), lo lee como éxito y se cuelga esperando bytes que no
  llegan.
- **Fix conceptual**: reescribir `MOV_IN`/`MOV_OUT` sobre `cpu_traducir_dir_multi` (que ya
  matchea el formato — COPY_MEM es la referencia) o borrar la variante vieja.

### B5 — STDIN roto en dos eslabones

1. **Parámetros invertidos KS↔CPU**: la CPU manda `[pid][dir][tam]`
   ([cpu.c:146-157](cpu/src/cpu.c#L146-L157)) y el Scheduler lee `tam` primero y `dir`
   después ([control_sc.c:498-502](kernel_scheduler/src/control_sc/control_sc.c#L498-L502))
   → usa la dirección como tamaño y viceversa.
2. **Formato IO→KS**: la IO envía los datos **crudos** y después `OP_FIN`
   ([operaciones.c:48-56](io/src/operaciones_IO/operaciones.c#L48-L56)); el Scheduler espera
   `OP_FIN_CON_DATOS` + `[len][datos]` ([servidor.c:317-343](kernel_scheduler/src/servidor/servidor.c#L317-L343)).
   Resultado: el KS consume el input de a 4 bytes como op_codes desconocidos y al llegar al
   `OP_FIN` despierta al proceso **sin escribir nada en memoria**.
- **Fix conceptual**: en la IO, enviar `OP_FIN_CON_DATOS` + `[len][datos]` (y en el KS,
  corregir el orden `dir/tam` del case STDIN).

### B6 — SEG_FAULT no finaliza el proceso

- **Evidencia**: el `switch` de `gestionar_cpu` no tiene case `OP_PROCESO_SEG_FAULT`; cae en
  `default` («Proceso desconocido») ([servidor.c:246-249](kernel_scheduler/src/servidor/servidor.c#L246-L249)).
  El PCB queda con estado EXEC, fuera de toda cola, y KM nunca libera sus recursos.
- **Fix conceptual**: `case OP_PROCESO_SEG_FAULT: finalizar_proceso(pcb_actual, "SEG_FAULT", logger); break;`
  — la función ya existe y hace todo (EXIT + hilo finalizador + KM).

### B7 — Logs obligatorios a repasar (¡son eliminatorios!)

| Log del enunciado | Estado en el código |
|---|---|
| CPU: `## PID - Ejecutando: <INSTRUCCION> - <PARAMETROS>` | **FALTA** (no hay log en `execute`) |
| CPU: `PID - Acción: LEER/ESCRIBIR - Dirección Física - Valor` | Parcial: MOV_IN/OUT loguean dir lógica y bytes, no "Acción/Valor" |
| KM: `## CPU <ID> Conectada` | Sale `(FD %d)` — la CPU no le manda su ID a KM |
| KM: `## Kernel Scheduler Conectado - FD del socket: <FD>` | Formato distinto (`conectado (FD n)`) |
| KM: `## PID: <PID> - Proceso Creado` | Formato distinto (`## Proceso creado: pid=…`) |
| KM: `## PID - Obtener instrucción: <PC> - Instrucción: …` | Dice `FETCH - Program Counter` |
| KS: `## (<PID>) Se crea el proceso - Estado: NEW` | Dice `…el proceso en Estado: NEW` |
| KS: `Pasa del estado EXEC al estado BLOCK` | Dice `EXEC a BLOCK (Pedido de IO)` |
| KS: `## (<PID>) - Desalojado por fin de quantum` | Falta el ` - ` |
| KS: `finalizó IO y pasa a READY / SUSP. READY` | Siempre dice READY aunque vaya a SUSP_READY |
| KS: `Inicio/Fin de compactación` | Solo se loguearía en el case muerto de B2 |

**Acción**: una pasada de 30 minutos igualando strings al enunciado + agregar el log
`Ejecutando` en `execute()` + que la CPU mande su ID a KM en el handshake.

### B8 — Menores (mencionar solo si preguntan)

- **a.** `SUSPENSION_TIMEOUT` vacío en el config actual → suspensión a los 0 ms.
- **b.** Des-suspensión solo se dispara con `OP_NOTIF_MEMORIA` (conexión de stick): KM no
  notifica cuando se **libera** memoria por `MEM_FREE`/finalización → un SUSP_READY puede
  esperar indefinidamente. (Y `OP_COMPACTACION_FINALIZADA` nunca llega por B2.)
- **c.** Carrera CPU-desconexión: `gestionar_cpu` hace `sem_wait(sem_cpus_libres)` **dentro**
  de `mutex_lista_cpus` ([servidor.c:97-108](kernel_scheduler/src/servidor/servidor.c#L97-L108));
  y si el corto plazo ya pasó su `sem_wait`, `obtener_cpu_libre` puede devolver `NULL` →
  deref nulo en `registrar_ejecucion`.
- **d.** `buffer_read_string` no agrega `\0`; los strings de MUTEX_* e INIT_PROC viajan
  **sin** el terminador (la CPU manda `strlen` sin +1) → `strcmp` sobre memoria no terminada
  (funciona de casualidad si el heap viene en 0).
- **e.** `SET PC n` hace PC++ igual después (solo `JNZ` usa `CONTINUAR_SIN_PC`).
- **f.** `pcb->estado` se lee/escribe entre hilos sin lock propio; lo cubre en la práctica el
  `id_bloqueo_actual`, pero no es hermético.
- **g.** El corto plazo hace busy-wait (`usleep(1000)`) sobre `compactacion_en_curso`.
- **h.** Conexión TCP nueva al stick por cada operación (costo de `connect`; correcto pero
  no óptimo). `interrupciones.c` en CPU es código muerto (se optó por `select`).
- **i.** `pid_global` arranca en 1 y nunca se reusa: simple y sin colisiones.

---

## 7. Machete final para repasar antes de entrar

**Los 7 estados**: NEW → READY → EXEC → (BLOCK → SUSP_BLOCK → SUSP_READY → READY) → EXIT.
Transiciones dueñas: largo plazo (NEW→READY), corto plazo (READY→EXEC), retorno de CPU
(EXEC→BLOCK/READY/EXIT), cronómetro (BLOCK→SUSP_BLOCK), fin de IO (BLOCK→READY o
SUSP_BLOCK→SUSP_READY), check de espacio (SUSP_READY→READY).

**Los 5 semáforos**: `new`, `ready`, `cpus_libres`, `exit`, `cpus_desalojadas`.
Despacho = `wait(ready) + wait(cpus_libres)`.

**Frases que hay que poder soltar sin dudar**:
- «Un hilo por responsabilidad; las respuestas asíncronas de Memory las demultiplexa un único
  hilo lector que hace `sem_post` al semáforo del PCB que esperaba.»
- «Menor número = mayor prioridad; la cola multinivel `i` es la prioridad `i`.»
- «El `id_bloqueo_actual` es un número de versión del bloqueo: un timeout viejo no puede
  suspender un bloqueo nuevo.»
- «La memoria física es la concatenación de los sticks; todo acceso se descompone en tramos
  y se consolida.»
- «Fragmentación externa = libre total alcanza pero el mayor hueco no ⇒ compactar.»
- «La des-suspensión se decide simulando las asignaciones sobre una copia de los huecos.»
- «SEG_FAULT: `offset + tamaño > límite`, con `offset = dir % SEGMENT_MAX_SIZE`.»
- «Las syscalls de memoria no desalojan; las demás sí. Durante una syscall de memoria las
  interrupciones quedan pendientes.»
- «Los desalojados por compactación van al principio de READY.»

**Números del TP**: registros AX–DX de 1 byte, EAX–EDX/SI/DI/PC de 4; `SEGMENT_MAX_SIZE=256`;
dir lógica de un segmento = `id × 256`; SWAP de 2048 B en bloques de 64 → 32 bloques.

**Qué mostrar si piden demo**: `kernel_scheduler.log` (ciclo completo con STDOUT+EXIT),
`procesos_terminados.log` (dump de registros y segmentos), preview hexadecimal en
`memory_stick.log`.

**Prioridad de arreglos antes de la entrega** (si hay tiempo): B1 (3 líneas) → B6 (3 líneas)
→ B5 (formato IO) → B7 (strings de logs) → B4 → B2 → B3.

---

*Generado el 05/07/2026 sobre el commit `e0e567a`. Si el código cambia, actualizar las
referencias de línea.*
