# Informe de corrección — Pruebas preliminares (plug-n-pray-pruebas)

Fecha: 13/06/2026 — Rama: `testing-scripts`

## Resultado de las pruebas

| Prueba | Resultado | Detalle |
|---|---|---|
| **Planificación Preliminar** (`PLANI_PRE_0.prc`, CMN + desalojo, 1 CPU) | ✅ PASA | Los 6 procesos (PID 0–5) finalizan con `SUCCESS`. Se observan desalojos por fin de quantum, desalojo entre colas por prioridad, y las 7 IOs SLEEP completas. |
| **Memoria Preliminar** (`MEMORIA_PRE_0.prc`, 1 stick de 256B, `SEGMENT_MAX_SIZE=128`) | ✅ PASA | PID 1 (`MEMORIA_PRE_3`) finaliza por `SEG_FAULT` **como espera la cátedra**; PIDs 0, 2 y 3 finalizan `SUCCESS`. La compactación se dispara con el `MEM_ALLOC 4 128` (libre=128, mayor hueco=48) y los datos sobreviven la reubicación (`BX=10, CX=10, DX=0` en PID 2). El ciclo STDIN → escritura en memoria → STDOUT imprime el texto ingresado (`HOLA1234`). |

Orden de arranque usado: `kernel_memory` → `kernel_scheduler` → `memory_stick` → `io` (SLEEP/STDIN/STDOUT) → `cpu`.

---

## Bugs encontrados y corregidos

### Bloqueantes (sin esto las pruebas no corren)

1. **CPU — `decode()` con instrucción desconocida es UB** (`cpu/src/ciclo/ciclo.c`)
   `inst.tipo` quedaba sin inicializar → `tabla_execute[basura]` = crash aleatorio. El script **oficial** `MEMORIA_PRE_1.prc` trae `MOT_OUT AX` (typo de la cátedra, 4 veces).
   *Fix:* `MOT_OUT` se interpreta como `MOV_OUT` (con warning); instrucción desconocida → `NOOP` con warning; línea vacía (PC fuera de rango) → `EXIT`. También se acota `num_params` a 4 para evitar overflow.

2. **CPU — `MOV_IN`/`MOV_OUT` con firma incorrecta** (`cpu/src/ciclo/ciclo.c`)
   Estaban implementadas con 2 parámetros (registro datos + registro dirección), pero el enunciado define **1 parámetro** y la dirección lógica sale de **SI** (MOV_IN) / **DI** (MOV_OUT). Los scripts usan la forma de 1 parámetro (`MOV_IN BX`, `MOV_OUT EAX`) → `params[1]` era basura → crash.
   *Fix:* reescritas según enunciado, usando SI/DI.

3. **CPU ↔ KM — protocolo `OP_TRADUCIR_DIRECCION` incompatible** (`cpu/src/ms_direct/ms_direct.c` vs `kernel_memory/src/atencion_cpu/atencion_cpu.c`)
   `cpu_traducir_dir()` esperaba `[int32 rc][ip][port][offset]` pero KM responde `[uint32 cant][tramos...]`. Con esto MOV_IN/MOV_OUT daban SEG_FAULT siempre (o deadlock si cant=0).
   *Fix:* MOV_IN/MOV_OUT usan `cpu_traducir_dir_multi()` (mismo protocolo que COPY_MEM). Soporta accesos que cruzan varios Memory Sticks. `cpu_traducir_dir()` quedó muerta — se puede borrar.

4. **Scheduler — no manejaba `OP_PROCESO_SEG_FAULT`** (`kernel_scheduler/src/servidor/servidor.c`)
   La CPU lo envía al detectar segfault, pero caía en el `default` ("Proceso desconocido") → el proceso quedaba huérfano, nunca pasaba a EXIT ni se liberaba en KM. `MEMORIA_PRE_3` depende de esto.
   *Fix:* nuevo case → `finalizar_proceso(pcb, "SEG_FAULT")` → log obligatorio + `OP_FINALIZACION_PROCESO` a KM.

5. **Scheduler — STDIN leía `tam` y `dir` invertidos** (`control_sc.c`, `manejar_retorno_proceso`)
   La CPU envía `[pid][dir][tam]` pero el scheduler leía `tam` primero → pedía leer 0 caracteres en la dirección 8.
   *Fix:* orden corregido (dir, tam).

6. **IO — STDIN rompía el protocolo de respuesta** (`io/src/operaciones_IO/operaciones.c`)
   Enviaba los datos crudos sin header y luego un `OP_FIN` extra; el scheduler espera `[OP_FIN_CON_DATOS][size][payload]` → desincronización total del stream.
   *Fix:* responde con `enviar_paquete(socket, OP_FIN_CON_DATOS, datos)` y sin `OP_FIN` extra. Además `fgets(buffer, tam, …)` leía `tam-1` chars y dejaba el `\n`: ahora se lee la línea completa con `getline`, se recorta el `\n`, se trunca a `tam` o se rellena con `\0` (como pide el enunciado).

7. **Scheduler — deadlock en `OP_FIN_CON_DATOS`** (`servidor.c`, `gestionar_io`)
   Se removía la petición de `procesos_bloqueados` **antes** de esperar el `OP_OK_ESCRITURA`, pero el handler de ese OK busca la petición **en esa cola** para hacer el `sem_post` → nunca la encontraba → `sem_wait` eterno y el proceso quedaba en BLOCK para siempre (lo reprodujimos: PID 3 colgado).
   *Fix:* se consulta con `list_get` y se remueve recién después de confirmada la escritura.

8. **Scheduler ↔ KM — `MEM_ALLOC`/`MEM_FREE` eran fire-and-forget** (`servidor.c`, `comunicacion_memoria.c`, `atencion_scheduler.c`, `hello.h`)
   El scheduler reenviaba el alloc y metía el proceso en READY al instante. Si el alloc disparaba **compactación** (caso real de `MEMORIA_PRE_1`: 30 s de `COMPACTION_DELAY`), el proceso seguía ejecutando y usaba el segmento **antes de que existiera** → SEG_FAULT espurio (lo reprodujimos).
   *Fix:* nuevo op `OP_RESPUESTA_MEM` (KM → scheduler con `pid` + resultado). El proceso queda en una lista de espera (`lista_espera_memoria`) y recién pasa a READY cuando KM confirma. Con esto el proceso esperó la compactación y la prueba pasó.

9. **utils — `buffer_read_string()` devolvía strings sin `\0`** (`utils/src/utils/protocolos.c`)
   La CPU manda paths de INIT_PROC y nombres de mutex con `strlen` **sin** incluir el NUL; el receptor hacía `strlen`/`strcmp`/`strdup` leyendo fuera del buffer (UB, paths corruptos intermitentes).
   *Fix:* siempre malloc `len+1` y NUL-terminar.

10. **Config — `SUSPENSION_TIMEOUT=` vacío** (`kernel_scheduler.config`) → ahora `60000` (RESULTADOS.md pide > 20000 para no suspender en la prueba).
    **Config — `SEGMENT_MAX_SIZE=256`** → ahora **128** (lo exige RESULTADOS.md; con 256 las direcciones 128/256/384 del script caen mal y todo segfaultea).

### Correcciones de comportamiento (no bloqueantes pero incorrectas)

11. **Quantum: timers viejos desalojaban antes de tiempo** (`control_sc.c`)
    El timer valida `(socket, pid)`, pero si el mismo PID se re-despachaba en la misma CPU, un timer de un dispatch anterior lo desalojaba a mitad de quantum (observado en PID 5: "desalojos" cada ~300 ms con quantum de 1500).
    *Fix:* cada dispatch lleva un `seq_dispatch` incremental; el timer solo interrumpe si `(socket, pid, seq)` siguen vigentes.

12. **Interrupciones sin PID** (`control_sc.c`, `cpu/src/ciclo/ciclo.c`, `cpu/src/cpu.c`)
    El enunciado pide chequear si la interrupción es *para el PID en ejecución*. Se enviaba solo el op → una interrupción tardía podía desalojar al proceso siguiente.
    *Fix:* `OP_INTERRUPT` ahora viaja con el PID objetivo (un solo `send` para no partir el mensaje); la CPU lo compara con `g_pid_actual` y descarta interrupciones viejas (también en el loop principal, consumiendo el payload para no desalinear el stream).

13. **KM cortaba la conexión del scheduler ante cualquier error de operación** (`atencion_scheduler.c`)
    Un `MEM_FREE` de un segmento inexistente o un alloc sin espacio mataban el enlace scheduler↔memoria (y con eso todo el TP).
    *Fix:* se loguea y se sigue atendiendo (el payload ya se consumió completo, el stream queda alineado).

14. **Scheduler — prioridad fuera de rango en CMN** (`control_sc.c`, `meter_en_ready`)
    `list_get(lista_colas_multinivel, prioridad)` sin validar → crash si un script crea un proceso con prioridad ≥ cantidad de colas.
    *Fix:* se valida y el proceso se finaliza con `INVALID_PRIORITY` (enunciado: "no se deberán planificar Procesos fuera del rango").

15. **Scheduler — `gestionar_io`**: `OP_FIN` con cola vacía hacía `list_remove(…, 0)` sobre lista vacía; payload de `OP_FIN_CON_DATOS` se descartaba sin consumir si no había petición. Ambos endurecidos.

### Configs ajustados para correr las pruebas localmente

- `INSTRUCTION_DELAY=100` (estaba 500 — con 500 la prueba tarda >10 min; la cátedra define el valor por prueba).
- `MEMORY_DELAY=100` (estaba 1500).
- `COMPACTION_DELAY=2000` (estaba 30000). **Ojo:** para la entrega usar los valores que defina el documento de pruebas de la cátedra.

---

## Pendientes / qué falta (documentado, no implementado)

1. **Desalojo por compactación (enunciado, obligatorio para entrega final).** Hoy KM compacta "puertas adentro": no le pide al scheduler desalojar todas las CPUs, no espera confirmación, y no se replanifica poniendo los desalojados *al principio* de READY. Mitigado con el `OP_RESPUESTA_MEM` (el proceso que alloca espera), pero **otro** proceso podría hacer MOV_IN/MOV_OUT mientras KM mueve segmentos → carrera de datos. Falta el flujo: KM → `pedido_desalojo` → scheduler interrumpe todas las CPUs y frena el corto plazo → confirma → KM compacta → `fin_compactación` → scheduler replanifica. Faltan además los logs obligatorios "## Inicio de compactación"/"## Fin de compactación" **en el scheduler**.
2. **Planificación de mediano plazo completa**: `SUSPENSION_TIMEOUT` no se usa todavía (no hay BLOCK→SUSP.BLOCK, ni SUSP.READY, ni swap de proceso). El módulo SWAP existe pero no está integrado (suspensión/des-suspensión de procesos en KM tampoco).
3. **BSOD**: el scheduler loguea la notificación de memoria corrupta pero no finaliza todos los procesos ni termina con motivo BSOD.
4. **`MEM_ALLOC` fallido**: hoy el proceso vuelve a READY con un log de error; el grupo debería definir (y defender en coloquio) si corresponde finalizarlo (p. ej. `OUT_OF_MEMORY`) o reintentarlo.
5. **Motivo de finalización en KM**: `procesos_terminados.log` siempre dice "SUCCESS" aunque el proceso haya muerto por SEG_FAULT (PID 1). Convendría enviar el motivo en `OP_FINALIZACION_PROCESO`.
6. **Herencia de prioridades**: en `MUTEX_UNLOCK`, `actualizar_en_colas_ready(mutex->duenio)` se llama cuando el dueño es el propio `pcb` que está en EXEC (no está en ninguna cola) — revisar; y al heredar prioridad el proceso *en ejecución* no se desaloja/reubica. No lo cubren las pruebas preliminares.
7. **Envíos concurrentes al socket de KM**: `hilo_finalizador`, `gestionar_cpu` y los pedidos de lectura/escritura escriben el mismo fd sin mutex de envío (cada `enviar_paquete` es un solo `send`, en la práctica anda, pero en teoría dos sends grandes pueden intercalarse). Sugerencia: un `pthread_mutex` de envío a memoria como ya hace KM (`g_mtx_envio_sch`).
8. **`enviar_paquete` con buffer NULL/size 0** manda 4 bytes de basura como tamaño (hoy nadie lo invoca así, pero es una mina).
9. **Logs obligatorios — formato exacto**: revisar contra el enunciado antes de la entrega:
   - "## (<PID>) Se crea el proceso - Estado: NEW" (hoy: "Se crea el proceso en Estado: NEW").
   - "## (<PID>) Toma el Mutex <NOMBRE>" (hoy "el mutex" en minúscula).
   - "Fin de IO": el enunciado pide "## (<PID>) finalizó IO y pasa a READY / SUSP. READY".
   - CPU: falta el log "## PID: <PID> - Ejecutando: <INSTRUCCION> - <PARAMETROS>" en cada execute.
   - Memory Stick: "## Lectura de <CANTIDAD> bytes" ✓, pero el enunciado dice "Conectada" para CPU (revisar género/textos exactos).
10. **`cpu_traducir_dir()` muerta** en `ms_direct.c`: borrarla para no confundir (su doc describe un protocolo que ya no existe).
11. **Los 3 módulos IO comparten `io.log`** si se lanzan desde la misma carpeta; convendría incluir el tipo en el nombre (`io_STDIN.log`) como hace la CPU con su ID.
12. **`interrupciones.c` (CPU) es código muerto** — el hilo `escuchar_scheduler` no se usa (el diseño actual usa `select()` en `check_interrupt`). Borrar o migrar a ese diseño.

---

## Cómo repetir las pruebas

```bash
# compilar todo
for m in utils kernel_memory kernel_scheduler cpu memory_stick io swap; do (cd $m && make all); done

# PLANI: en 5 terminales (en este orden)
cd kernel_memory    && ./bin/kernel_memory kernel_memory.config
cd kernel_scheduler && ./bin/kernel_scheduler kernel_scheduler.config PLANI_PRE_0.prc
cd memory_stick     && ./bin/memory_stick memory_stick.config 256
cd io               && ./bin/io io.config SLEEP
cd cpu              && ./bin/cpu cpu.config 0

# MEMORIA: igual pero con MEMORIA_PRE_0.prc y además
cd io && ./bin/io io.config STDIN    # (tipear 8 caracteres cuando lo pida)
cd io && ./bin/io io.config STDOUT
```

Criterio de éxito: en `kernel_scheduler.log`, PLANI termina con 6 × "finalizó su ejecución con motivo de SUCCESS"; MEMORIA termina con PID 1 en `SEG_FAULT` y PIDs 0/2/3 en `SUCCESS`, y el módulo STDOUT imprime el texto ingresado por STDIN.
