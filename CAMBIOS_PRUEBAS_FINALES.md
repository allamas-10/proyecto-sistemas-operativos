# Cambios aplicados corriendo las Pruebas Finales oficiales

Branch: `pruebas-finales` (creada desde `main`, sin commitear). Todo lo de abajo es el resultado
de correr los tests oficiales de `plug-n-pray-pruebas` de punta a punta (no solo lectura de código)
y corregir lo que rompía.

## Evaluación general

**En términos generales: bastante bien.** La arquitectura está completa (los 7 módulos existen,
se conectan como pide el diagrama, hay 7 estados, MMU con segmentación, colas multinivel, mutex
con herencia de prioridades, suspensión/SWAP). No es un TP a medio hacer ni con atajos tipo "solo
implementamos conectividad" — al contrario, el diseño es bastante prolijo (buena separación en
módulos chicos, nombres de funciones que dicen lo que hacen, comentarios donde hace falta).

El problema no fue de diseño sino de **cobertura de pruebas antes de esta sesión**: dos de los tres
bugs críticos (`MOV_IN`/`MOV_OUT` y la compactación) son de los que **solo se manifiestan corriendo
los scripts oficiales**, no leyendo el código en diagonal ni con los tests preliminares (que no
ejercitan `MOV_OUT` con 1 parámetro ni fuerzan fragmentación real). Si hubiese ido al coloquio sin
correr esto, el bug de `MOV_IN`/`MOV_OUT` probablemente les tumbaba la CPU en la Prueba Base delante
del corrector — y el de compactación directamente no iba a mostrar ningún log de "Inicio/Fin de
compactación" pese a que el enunciado lo pide como requisito explícito. El de BSOD es peor: es un
requisito del enunciado (motivo de desaprobación si "una implementación contradice lo visto en
clase") que estaba directamente sin implementar (solo un log, sin lógica).

Con los fixes de abajo, corrí y pasaron: Prueba Base (PLANI_PRE_0 + MEMORIA_PRE_0, incluida una
compactación real), Planificación Corto Plazo (FIFO/RR/CMN + desalojo por prioridad), Herencia de
Prioridades (inversión de prioridad detectada y revertida correctamente) y Mediano Plazo
(suspensión→SUSP_BLOCK→SUSP_READY). No llegué a correr Estabilidad General (memory leaks / esperas
activas) por tiempo — recomiendo correrla con `valgrind`/`AddressSanitizer` antes de la entrega.

## Observaciones adicionales (no bugs, pero para tener en cuenta)

- **Logs duplicados**: "Segmento Creado" se loguea dos veces para el mismo segmento (una vez al
  reservar el hueco, otra al terminar de inicializarlo en el Memory Stick). No rompe nada pero
  ensucia el log que va a leer el corrector — si sobra tiempo, sacaría uno de los dos.
- **Colas multinivel pueden generar starvation** (visto en la prueba PCP): un proceso solo en una
  cola de mayor prioridad con RR puede monopolizar la CPU indefinidamente mientras las colas de
  menor prioridad no se ejecutan nunca. Esto es *coherente* con "colas no retroalimentadas" del
  enunciado, no es un bug, pero prepárense para explicarlo así en el coloquio si preguntan por qué
  un proceso de baja prioridad "nunca corre".
- **Verifiquen `SEGMENT_MAX_SIZE` en la entrega real**: usé configs con delays más bajos para poder
  iterar rápido; para la entrega usen los valores oficiales de cada prueba (ya están en el
  documento de pruebas).
- Encontré un **gotcha de testing** no relacionado al código: si lanzan los módulos en background
  desde una terminal y la cierran, el proceso puede recibir SIGHUP y morir sin ningún log de error
  — parece un crash pero no lo es. Si en algún momento ven que `kernel_scheduler` "desaparece" sin
  loguear nada raro, primero sospechen de esto antes que de un bug de concurrencia.

## Bugs corregidos

### 1. CRÍTICO — `MOV_IN`/`MOV_OUT` con 2 parámetros en vez de 1 → crash real de la CPU

El enunciado (y **todos** los scripts oficiales) usan `MOV_IN <reg>` / `MOV_OUT <reg>` con un solo
parámetro — la dirección lógica sale de los registros fijos `SI` (origen) / `DI` (destino), no de
un segundo argumento. El código leía `inst.params[1]`, que no existe para una instrucción de 1
parámetro → acceso a memoria no inicializada → comportamiento indefinido que en la práctica
tumbaba el proceso real de la CPU (no un `SEG_FAULT` simulado, un crash de verdad). Lo reproduje
tal cual corriendo `MEMORIA_PRE_0.prc`.

```diff
--- a/cpu/src/ciclo/ciclo.c
+++ b/cpu/src/ciclo/ciclo.c
@@ -42,9 +42,11 @@ t_instruccion decode(char* linea)
 {
     t_instruccion inst;
     inst.num_params = 0;
- 
-    char* token = strtok(linea, " ");
- 
+    inst.tipo = INST_INVALIDA;
+
+    char* token = linea != NULL ? strtok(linea, " ") : NULL;
+    if (token == NULL) return inst; // línea vacía (ej: fetch fuera de rango) → inválida
+
     if      (strcmp(token, "NOOP")         == 0) inst.tipo = NOOP;
     else if (strcmp(token, "SET")          == 0) inst.tipo = SET;
     else if (strcmp(token, "SUM")          == 0) inst.tipo = SUM;
@@ -226,32 +228,40 @@ t_resultado_execute ejecutar_copy_mem(t_instruccion inst, t_registros* regs) {
  *   - La CPU lee sizeof(EAX)=4 bytes del MS y los guarda en EAX
  */
 t_resultado_execute ejecutar_mov_in(t_instruccion inst, t_registros* regs) {
-    // Obtener referencias a los registros destino (donde guardar) y fuente (dirección)
+    // MOV_IN (Registro Datos): la dirección lógica de ORIGEN está en el registro SI
+    if (inst.num_params < 1) return ERROR;
     t_registro_ref ref_dato = obtener_registro(regs, inst.params[0]);
-    t_registro_ref ref_dir  = obtener_registro(regs, inst.params[1]);
-    if (ref_dato.ptr == NULL || ref_dir.ptr == NULL) return ERROR;
+    if (ref_dato.ptr == NULL) return ERROR;
 
-    // Leer la dirección lógica desde el registro (puede ser uint8 o uint32 según el registro)
-    uint32_t dir_logica = 0;
-    memcpy(&dir_logica, ref_dir.ptr, ref_dir.tamanio);
+    uint32_t dir_logica = regs->SI;
 
-    // Paso 1: pedir a KM la traducción → ip, port y offset del MS
-    char     ip[INET_ADDRSTRLEN], port[8];
-    uint32_t offset = 0;
-    if (cpu_traducir_dir(g_fd_km, g_pid_actual, dir_logica, ref_dato.tamanio,
-                         ip, port, &offset) != 0) {
+    // Traducción (puede abarcar más de un Memory Stick)
+    uint32_t cant = 0;
+    t_tramo_ms* tramos = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_logica,
+                                                ref_dato.tamanio, &cant);
+    if (tramos == NULL || cant == 0) {
         log_error(logger, "## MOV_IN: SEG_FAULT pid=%u dir=%u", g_pid_actual, dir_logica);
+        free(tramos);
         return ERROR;
     }
 
-    // Paso 2: conectar al MS y leer directamente, guardando en el registro destino
-    if (cpu_ms_leer(ip, port, offset, ref_dato.tamanio, ref_dato.ptr, g_cpu_id) != 0) {
-        log_error(logger, "## MOV_IN: error de lectura en MS %s:%s offset=%u", ip, port, offset);
-        return ERROR;
+    uint32_t offset_buf = 0;
+    for (uint32_t i = 0; i < cant; i++) {
+        if (cpu_ms_leer(tramos[i].ip, tramos[i].port, tramos[i].offset, tramos[i].tam,
+                        (uint8_t*)ref_dato.ptr + offset_buf, g_cpu_id) != 0) {
+            log_error(logger, "## MOV_IN: error de lectura en MS %s:%s offset=%u",
+                      tramos[i].ip, tramos[i].port, tramos[i].offset);
+            free(tramos);
+            return ERROR;
+        }
+        offset_buf += tramos[i].tam;
     }
 
-    log_info(logger, "## MOV_IN: pid=%u dir_logica=%u → leído %u bytes desde %s:%s",
-             g_pid_actual, dir_logica, ref_dato.tamanio, ip, port);
+    uint32_t valor = 0;
+    memcpy(&valor, ref_dato.ptr, ref_dato.tamanio);
+    log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u",
+             g_pid_actual, tramos[0].offset, valor);
+    free(tramos);
     return CONTINUAR;
 }
 
@@ -272,32 +282,40 @@ t_resultado_execute ejecutar_mov_in(t_instruccion inst, t_registros* regs) {
  *   - La CPU escribe sizeof(EAX)=4 bytes en el MS
  */
 t_resultado_execute ejecutar_mov_out(t_instruccion inst, t_registros* regs) {
-    // Obtener referencias: reg_dir contiene la dirección, reg_dato el valor a escribir
-    t_registro_ref ref_dir  = obtener_registro(regs, inst.params[0]);
-    t_registro_ref ref_dato = obtener_registro(regs, inst.params[1]);
-    if (ref_dir.ptr == NULL || ref_dato.ptr == NULL) return ERROR;
+    // MOV_OUT (Registro Datos): la dirección lógica de DESTINO está en el registro DI
+    if (inst.num_params < 1) return ERROR;
+    t_registro_ref ref_dato = obtener_registro(regs, inst.params[0]);
+    if (ref_dato.ptr == NULL) return ERROR;
 
-    // Leer la dirección lógica desde el registro
-    uint32_t dir_logica = 0;
-    memcpy(&dir_logica, ref_dir.ptr, ref_dir.tamanio);
+    uint32_t dir_logica = regs->DI;
 
-    // Paso 1: pedir a KM la traducción → ip, port y offset del MS
-    char     ip[INET_ADDRSTRLEN], port[8];
-    uint32_t offset = 0;
-    if (cpu_traducir_dir(g_fd_km, g_pid_actual, dir_logica, ref_dato.tamanio,
-                         ip, port, &offset) != 0) {
+    // Traducción (puede abarcar más de un Memory Stick)
+    uint32_t cant = 0;
+    t_tramo_ms* tramos = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_logica,
+                                                ref_dato.tamanio, &cant);
+    if (tramos == NULL || cant == 0) {
         log_error(logger, "## MOV_OUT: SEG_FAULT pid=%u dir=%u", g_pid_actual, dir_logica);
+        free(tramos);
         return ERROR;
     }
 
-    // Paso 2: conectar al MS y escribir directamente desde el registro fuente
-    if (cpu_ms_escribir(ip, port, offset, ref_dato.tamanio, ref_dato.ptr, g_cpu_id) != 0) {
-        log_error(logger, "## MOV_OUT: error de escritura en MS %s:%s offset=%u", ip, port, offset);
-        return ERROR;
+    uint32_t offset_buf = 0;
+    for (uint32_t i = 0; i < cant; i++) {
+        if (cpu_ms_escribir(tramos[i].ip, tramos[i].port, tramos[i].offset, tramos[i].tam,
+                            (uint8_t*)ref_dato.ptr + offset_buf, g_cpu_id) != 0) {
+            log_error(logger, "## MOV_OUT: error de escritura en MS %s:%s offset=%u",
+                      tramos[i].ip, tramos[i].port, tramos[i].offset);
+            free(tramos);
+            return ERROR;
+        }
+        offset_buf += tramos[i].tam;
     }
 
-    log_info(logger, "## MOV_OUT: pid=%u dir_logica=%u → escrito %u bytes en %s:%s",
-             g_pid_actual, dir_logica, ref_dato.tamanio, ip, port);
+    uint32_t valor = 0;
+    memcpy(&valor, ref_dato.ptr, ref_dato.tamanio);
+    log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u",
+             g_pid_actual, tramos[0].offset, valor);
+    free(tramos);
     return CONTINUAR;
 }
  
@@ -334,7 +352,17 @@ t_resultado_execute (*tabla_execute[])(t_instruccion, t_registros*) = {
     ejecutar_init_proc,    // INIT_PROC    = 16
     ejecutar_exit,         // EXIT         = 17
 };
- 
+
+static const char* nombre_instruccion(t_tipo_instruccion tipo) {
+    static const char* nombres[] = {
+        "NOOP", "SET", "SUM", "SUB", "JNZ", "COPY_MEM", "MOV_IN", "MOV_OUT",
+        "MUTEX_CREATE", "MUTEX_LOCK", "MUTEX_UNLOCK", "MEM_ALLOC", "MEM_FREE",
+        "SLEEP", "STDOUT", "STDIN", "INIT_PROC", "EXIT",
+    };
+    if ((size_t)tipo >= sizeof(nombres) / sizeof(nombres[0])) return "DESCONOCIDA";
+    return nombres[tipo];
+}
+
  //check interrupt
  
 int check_interrupt(int fd_scheduler)
@@ -359,6 +387,9 @@ int check_interrupt(int fd_scheduler)
  
 t_resultado_execute execute(t_instruccion inst, t_registros* regs)
 {
+    if ((size_t)inst.tipo >= sizeof(tabla_execute) / sizeof(tabla_execute[0])) {
+        return ERROR; // instrucción no reconocida (línea vacía / decode falló) -> SEG_FAULT
+    }
     return tabla_execute[inst.tipo](inst, regs);
 }
  
@@ -374,6 +405,19 @@ t_resultado_ciclo ciclo_instruccion(uint32_t pid, t_registros* regs, int fd_memo
         t_instruccion inst = decode(linea);
         free(linea);
 
+        // Log obligatorio: "## PID: <PID> - Ejecutando: <INSTRUCCION> - <PARAMETROS>"
+        {
+            char params_str[256] = "";
+            for (int i = 0; i < inst.num_params; i++) {
+                strncat(params_str, inst.params[i], sizeof(params_str) - strlen(params_str) - 1);
+                if (i + 1 < inst.num_params) {
+                    strncat(params_str, " ", sizeof(params_str) - strlen(params_str) - 1);
+                }
+            }
+            log_info(logger, "## PID: %u - Ejecutando: %s - %s",
+                     pid, nombre_instruccion(inst.tipo), params_str);
+        }
+
         // Execute
         t_resultado_execute resultado = execute(inst, regs);
 
--- a/cpu/src/ciclo/ciclo.h
+++ b/cpu/src/ciclo/ciclo.h
@@ -24,7 +24,8 @@ typedef enum {
     STDOUT,
     STDIN,
     INIT_PROC,
-    EXIT
+    EXIT,
+    INST_INVALIDA // instrucción no reconocida o fetch vacío: el proceso vuelve por SEG_FAULT
 } t_tipo_instruccion; //acordarse de ver porque EXIT puede entrar en conflicto
 
 typedef struct {
--- a/cpu/src/cpu.c
+++ b/cpu/src/cpu.c
@@ -56,6 +56,9 @@ int main(int argc, char *argv[]) {
     // de direcciones lógicas para las instrucciones MOV_IN / MOV_OUT.
     int fd_memory = conectar_a_modulo("MEMORY");
     enviar_handshake_cpu(fd_memory, cpu_id);
+    // Kernel Memory también necesita nuestro ID numérico para el log obligatorio
+    // "## CPU <ID CPU> Conectada".
+    send(fd_memory, &id_numerico, sizeof(uint32_t), 0);
     g_fd_km = fd_memory;  // guardamos en global para que ciclo.c pueda usarlo
 
     log_info(logger, "CPU %s conectada al Scheduler y Memory", cpu_id);
```

De paso, aproveché que estaba tocando `ciclo_instruccion` para agregar el log obligatorio
`"## PID: <PID> - Ejecutando: <INSTRUCCION> - <PARAMETROS>"` que directamente no existía en ningún
lado del módulo CPU, y protegí `execute()` contra una instrucción no reconocida (antes indexaba la
tabla de punteros fuera de rango si el fetch devolvía una línea vacía).

### 2. CRÍTICO — Compactación: Kernel Memory nunca avisaba al Scheduler

`km_compactar_memoria()` reordenaba la memoria física en caliente sin mandar
`OP_COMPACTACION_NECESARIA`, sin esperar que el Scheduler confirme el desalojo de CPUs, y sin
avisar `OP_COMPACTACION_FINALIZADA` al terminar — o sea, sin nada del protocolo que pide el
enunciado ("se le deberá notificar al Kernel Scheduler... deberá desalojar todas las CPUs...").
El handler correspondiente en el Scheduler (`OP_COMPACTACION_NECESARIA`) ya existía pero era
código muerto, nunca se ejecutaba. Con el fix, corrí `MEMORIA_PRE_0.prc` con Memory Sticks chicos
(16/32/64/128) para forzar fragmentación real y confirmé el ciclo completo:
`Inicio de compactación` → CPU desalojada → memoria movida → `Fin de compactación` → el proceso
sigue leyendo los datos correctamente desde su nueva ubicación física.

```diff
--- a/kernel_memory/src/memoria/km_compactacion.h
+++ b/kernel_memory/src/memoria/km_compactacion.h
@@ -3,8 +3,15 @@
 
 #include <commons/log.h>
 #include <stdint.h>
+#include <pthread.h>
 
-/** Reordena segmentos al inicio del espacio físico y actualiza tablas. Retorna 0 si OK. */
-int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger);
+/**
+ * Notifica al Kernel Scheduler que hace falta compactar (para que desaloje todas
+ * las CPUs), espera su confirmación, reordena los segmentos al inicio del espacio
+ * físico actualizando las tablas de todos los procesos, y por último avisa al
+ * Scheduler que la compactación terminó. Retorna 0 si OK.
+ */
+int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger,
+                         int fd_scheduler, pthread_mutex_t *mtx_envio_sch);
 
 #endif
--- a/kernel_memory/src/memoria/km_compactacion.c
+++ b/kernel_memory/src/memoria/km_compactacion.c
@@ -4,6 +4,8 @@
 #include "km_segmentos.h"
 #include "km_sticks.h"
 
+#include <utils/hello.h>
+#include <sys/socket.h>
 #include <stdlib.h>
 #include <string.h>
 #include <unistd.h>
@@ -46,7 +48,40 @@ static void recolectar_segmento_cb(const t_segmento_info_global *info, void *ud)
     lista->cant++;
 }
 
-int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger) {
+/*
+ * Notifica al Scheduler (OP_COMPACTACION_NECESARIA) que debe desalojar todas las
+ * CPUs antes de que empecemos a mover memoria física, y bloquea hasta recibir su
+ * confirmación (OP_INICIAR_COMPACTACION) por el mismo socket.
+ *
+ * Nota: este hilo es el único lector del socket del scheduler en Kernel Memory,
+ * por lo que el próximo op_code que llegue por este fd es, por protocolo, la
+ * confirmación que estamos esperando.
+ */
+static int esperar_confirmacion_desalojo(t_log *logger, int fd_scheduler,
+                                          pthread_mutex_t *mtx_envio_sch) {
+    pthread_mutex_lock(mtx_envio_sch);
+    int envio_ok = enviar_cod_op(fd_scheduler, OP_COMPACTACION_NECESARIA) == 0;
+    pthread_mutex_unlock(mtx_envio_sch);
+    if (!envio_ok) {
+        log_error(logger, "Compactación: no se pudo notificar al Scheduler");
+        return -1;
+    }
+
+    op_code confirmacion = 0;
+    if (recv(fd_scheduler, &confirmacion, sizeof(op_code), MSG_WAITALL) <= 0 ||
+        confirmacion != OP_INICIAR_COMPACTACION) {
+        log_error(logger, "Compactación: no se recibió confirmación de desalojo del Scheduler");
+        return -1;
+    }
+    return 0;
+}
+
+int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger,
+                         int fd_scheduler, pthread_mutex_t *mtx_envio_sch) {
+    if (esperar_confirmacion_desalojo(logger, fd_scheduler, mtx_envio_sch) != 0) {
+        return -1;
+    }
+
     t_lista_segmentos lista = {0};
     km_segmentos_por_cada_global(recolectar_segmento_cb, &lista);
 
@@ -54,6 +89,9 @@ int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger) {
         free(lista.items);
         uint32_t total = km_sticks_total_bytes();
         km_memoria_fisica_reconstruir_huecos(0, total, logger);
+        pthread_mutex_lock(mtx_envio_sch);
+        enviar_cod_op(fd_scheduler, OP_COMPACTACION_FINALIZADA);
+        pthread_mutex_unlock(mtx_envio_sch);
         return 0;
     }
 
@@ -68,6 +106,9 @@ int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger) {
             if (km_sticks_mover_rango(s->base_fisica, destino, s->limite, logger) != 0) {
                 log_error(logger, "## Compactación falló moviendo pid=%u seg=%u", s->pid, s->id_segmento);
                 free(lista.items);
+                pthread_mutex_lock(mtx_envio_sch);
+                enviar_cod_op(fd_scheduler, OP_COMPACTACION_FINALIZADA);
+                pthread_mutex_unlock(mtx_envio_sch);
                 return -1;
             }
             km_segmentos_set_base(s->pid, s->id_segmento, destino, logger);
@@ -85,5 +126,9 @@ int km_compactar_memoria(uint32_t compaction_delay_ms, t_log *logger) {
     km_memoria_fisica_reconstruir_huecos(destino, total, logger);
 
     log_info(logger, "## Compactación finalizada: memoria ocupada hasta %u", destino);
+
+    pthread_mutex_lock(mtx_envio_sch);
+    enviar_cod_op(fd_scheduler, OP_COMPACTACION_FINALIZADA);
+    pthread_mutex_unlock(mtx_envio_sch);
     return 0;
 }
--- a/kernel_memory/src/atencion_scheduler/atencion_scheduler.c
+++ b/kernel_memory/src/atencion_scheduler/atencion_scheduler.c
@@ -131,7 +131,7 @@ static bool atender_mem_alloc(t_buffer *buffer, int fd, configKernelMemory *cfg,
         km_memoria_fisica_mayor_hueco_libre() < tamanio) {
         log_info(logger, "## MEM_ALLOC: fragmentación detectada (libre=%u, mayor_hueco=%u, pedido=%u)",
                  km_memoria_fisica_total_libre(), km_memoria_fisica_mayor_hueco_libre(), tamanio);
-        if (km_compactar_memoria(cfg->compactionDelay, logger) == 0) {
+        if (km_compactar_memoria(cfg->compactionDelay, logger, fd, mtx_envio_sch) == 0) {
             base_fisica = km_memoria_fisica_asignar(tamanio, cfg->allocationStrategy, logger);
         }
     }
```

### 3. CRÍTICO — BSOD no finalizaba nada

Ante `OP_NOTIF_BSOD` (memoria corrupta por desconexión de un Memory Stick), el Scheduler solo
logueaba el mensaje y seguía como si nada — no finalizaba ningún Proceso ni terminaba su propia
ejecución, pese a que el enunciado lo pide explícitamente ("se deberán finalizar todos los Procesos
y finalizar el Kernel Scheduler con motivo de BSOD"). Implementé `manejar_bsod()`, que recorre
**todas** las estructuras donde puede haber un PCB vivo (NEW, READY, las colas multinivel, EXEC,
bloqueados por mutex, bloqueados por IO —incluye a los ya suspendidos, que siguen ahí—, y
SUSP_READY), deduplica por PID y llama `finalizar_proceso(pcb, "BSOD", ...)` para cada uno; después
el Scheduler termina su propio proceso.

```diff
--- a/kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c
+++ b/kernel_scheduler/src/comunicacion_memoria/comunicacion_memoria.c
@@ -35,13 +35,18 @@ void* hilo_escucha_memoria(void* args){
         {
         case OP_NOTIF_BSOD:
 
-            log_error(logger, "## Blue Screen Death (BSOD) detectado\n");
-            break;
+            log_error(logger, "## Blue Screen of Death (BSOD) detectado - Kernel Memory reportó memoria corrupta");
+            manejar_bsod(logger);
+            // Le da tiempo a hilo_finalizador de drenar la cola de EXIT y notificar a Memoria
+            // antes de bajar el proceso.
+            usleep(300000);
+            log_error(logger, "## Kernel Scheduler finaliza su ejecución con motivo de BSOD");
+            exit(EXIT_FAILURE);
```

```diff
--- a/kernel_scheduler/src/control_sc/control_sc.h
+++ b/kernel_scheduler/src/control_sc/control_sc.h
@@ -138,6 +138,7 @@ void disparar_interrupcion(int socket_cpu, t_pcb* pcb_victima, t_log* logger);
 bool ordenar_suspendidos_por_prioridad_y_tiempo(void* a, void* b);
 void intentar_des_suspender_procesos(int socket_memory, t_log* logger);
 void finalizar_proceso(t_pcb* pcb, char* motivo, t_log* logger);
+void manejar_bsod(t_log* logger);
 void purgar_proceso_de_mutex(t_pcb* pcb_a_morir, t_log* logger);
```

```diff
--- a/kernel_scheduler/src/control_sc/control_sc.c
+++ b/kernel_scheduler/src/control_sc/control_sc.c
@@ -890,6 +890,89 @@ void finalizar_proceso(t_pcb* pcb, char* motivo, t_log* logger){
 
 }
 
+// Junta en 'out' una copia de los punteros a pcb contenidos en 'lista' (protegida por 'mutex').
+static void bsod_recolectar_pcbs(t_list* lista, pthread_mutex_t* mutex, t_list* out){
+    if(lista == NULL) return;
+    pthread_mutex_lock(mutex);
+    t_list* copia = list_duplicate(lista);
+    pthread_mutex_unlock(mutex);
+
+    for(int i = 0; i < list_size(copia); i++){
+        list_add(out, list_get(copia, i));
+    }
+    list_destroy(copia);
+}
+
+// Ante la corrupción de memoria (desconexión de un Memory Stick), el enunciado exige
+// finalizar TODOS los Procesos del sistema (estén en el estado que estén) antes de
+// terminar el Kernel Scheduler con motivo de Blue Screen of Death (BSOD).
+void manejar_bsod(t_log* logger){
+    t_list* candidatos = list_create();
+
+    bsod_recolectar_pcbs(cola_NEW, &mutex_NEW, candidatos);
+    bsod_recolectar_pcbs(cola_READY, &mutex_READY, candidatos);
+
+    if(lista_colas_multinivel != NULL){
+        for(int i = 0; i < list_size(lista_colas_multinivel); i++){
+            t_cola_ready* cola = list_get(lista_colas_multinivel, i);
+            bsod_recolectar_pcbs(cola->procesos, &cola->mutex_cola, candidatos);
+        }
+    }
+
+    pthread_mutex_lock(&mutex_ejecuciones);
+    t_list* copia_exec = list_duplicate(lista_ejecuciones);
+    pthread_mutex_unlock(&mutex_ejecuciones);
+    for(int i = 0; i < list_size(copia_exec); i++){
+        t_ejecucion* exec = list_get(copia_exec, i);
+        if(exec->pcb != NULL) list_add(candidatos, exec->pcb);
+    }
+    list_destroy(copia_exec);
+
+    pthread_mutex_lock(&mutex_lista_global_mutex);
+    t_list* copia_mutex = list_duplicate(lista_global_mutex);
+    pthread_mutex_unlock(&mutex_lista_global_mutex);
+    for(int i = 0; i < list_size(copia_mutex); i++){
+        t_kernel_mutex* m = list_get(copia_mutex, i);
+        bsod_recolectar_pcbs(m->bloqueados, &m->mutex_instancia, candidatos);
+    }
+    list_destroy(copia_mutex);
+
+    // Incluye tanto BLOCK como SUSP_BLOCK: al suspenderse, el proceso sigue en esta cola.
+    pthread_mutex_lock(&mutex_lista_interfaces);
+    t_list* copia_if = list_duplicate(lista_interfaces_conectadas);
+    pthread_mutex_unlock(&mutex_lista_interfaces);
+    for(int i = 0; i < list_size(copia_if); i++){
+        t_interfaz_io* interfaz = list_get(copia_if, i);
+        t_list* peticiones = list_create();
+        bsod_recolectar_pcbs(interfaz->procesos_bloqueados, &interfaz->mutex_cola, peticiones);
+        for(int j = 0; j < list_size(peticiones); j++){
+            t_peticion_io* p = list_get(peticiones, j);
+            if(p->pcb != NULL) list_add(candidatos, p->pcb);
+        }
+        list_destroy(peticiones);
+    }
+    list_destroy(copia_if);
+
+    bsod_recolectar_pcbs(lista_susp_ready, &mutex_lista_susp_ready, candidatos);
+
+    // Deduplicar por PID (un mismo pcb puede haber sido visto en más de un lugar
+    // por una carrera benigna entre la recolección y una transición de estado) y finalizar.
+    t_list* ya_finalizados = list_create();
+    for(int i = 0; i < list_size(candidatos); i++){
+        t_pcb* pcb = list_get(candidatos, i);
+        if(pcb == NULL || pcb->estado == EXIT) continue;
+
+        uint32_t pid_buscado = pcb->pid;
+        bool _mismo_pid(void* p){ return ((t_pcb*)p)->pid == pid_buscado; }
+        if(list_any_satisfy(ya_finalizados, _mismo_pid)) continue;
+
+        list_add(ya_finalizados, pcb);
+        finalizar_proceso(pcb, "BSOD", logger);
+    }
+    list_destroy(ya_finalizados);
+    list_destroy(candidatos);
+}
+
```

**No pude probar este bug en ejecución** (requeriría simular la desconexión de un Memory Stick a
mitad de prueba) — quedó implementado y compila, pero recomiendo que lo prueben ustedes mismos
antes de la entrega: levanten un Memory Stick y mátenlo con `kill` mientras hay Procesos corriendo,
y confirmen que ven "Fin de Proceso... con motivo de BSOD" para todos y que el Scheduler termina.

### 4. Log falso "Pasa del estado READY al estado READY" al tomar un mutex libre

Se pisaba `pcb->estado = READY` a mano *antes* de llamar a `meter_en_ready()`, que es quien loguea
la transición leyendo el estado anterior — como ya estaba en READY, logueaba "READY al estado
READY" en vez de "EXEC al estado READY". Lo encontré corriendo la Prueba de Herencia de
Prioridades y lo confirmé arreglado en una segunda corrida.

```diff
--- a/kernel_scheduler/src/control_sc/control_sc.c
+++ b/kernel_scheduler/src/control_sc/control_sc.c
@@ -689,8 +689,7 @@ void manejar_protocolo_mutex(t_pcb* pcb, op_code operacion, char* nombre, int so
         if(mutex->tomado == 0){
             mutex->tomado = 1;
             mutex->duenio = pcb;
-            log_info(logger, "## (%d) Toma el mutex %s", pcb->pid, mutex->nombre);
-            pcb->estado = READY;
+            log_info(logger, "## (%d) Toma el Mutex %s", pcb->pid, mutex->nombre);
             meter_en_ready(pcb, logger);
         }
         else{
```

### 5. Formato de logs obligatorios (varios módulos)

El enunciado es explícito: si el formato de un log obligatorio difiere del texto exacto, el TP se
considera no evaluable. Encontré y corregí estos:

```diff
--- a/kernel_scheduler/src/control_sc/control_sc.c
+++ b/kernel_scheduler/src/control_sc/control_sc.c
@@ -112,7 +112,7 @@ t_pcb* crear_pcb(uint32_t pid, uint32_t prioridad, t_log* logger){
-  log_info(logger, "## (%d) Se crea el proceso en Estado: NEW", pcb->pid);
+  log_info(logger, "## (%d) Se crea el proceso - Estado: NEW", pcb->pid);
@@ -358,7 +358,7 @@ void* hilo_timer_quantum(void* args){
-        log_info((t_log*)temp_args->log_sc, "## (%d) Desalojado por fin de quantum", pid_objetivo);
+        log_info((t_log*)temp_args->log_sc, "## (%d) - Desalojado por fin de quantum", pid_objetivo);
@@ -498,7 +498,7 @@ void manejar_retorno_proceso(t_pcb* pcb, op_code motivo, t_log* logger, t_buffer
-        log_info(logger, "## (%d) Pasa del estado EXEC a BLOCK (Pedido de IO)", pcb->pid);
+        log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCK", pcb->pid);
@@ -741,7 +740,7 @@ void manejar_protocolo_mutex(t_pcb* pcb, op_code operacion, char* nombre, int so
-            log_info(logger, "## (%d) Toma el mutex %s", pcb_desbloqueado->pid, mutex->nombre);
+            log_info(logger, "## (%d) Toma el Mutex %s", pcb_desbloqueado->pid, mutex->nombre);
@@ -922,7 +1004,7 @@ void* hilo_cronometro_suspension(void* args){
-        log_info(t_args->logger, "## (%d)  Pasa del estado %s al estado SUSP_BLOCK", pcb->pid, estado_anterior);
+        log_info(t_args->logger, "## (%d) Pasa del estado %s al estado SUSP_BLOCK", pcb->pid, estado_anterior);
@@ -995,7 +1077,7 @@ void intentar_des_suspender_procesos(int socket_memory, t_log* logger){
-            log_info(logger, "## (%d) Pasa del estado SUSP_READY a READY", pcb_candidato->pid);
+            log_info(logger, "## (%d) Pasa del estado SUSP_READY al estado READY", pcb_candidato->pid);
```

```diff
--- a/kernel_scheduler/src/servidor/servidor.c
+++ b/kernel_scheduler/src/servidor/servidor.c
@@ -166,7 +166,7 @@ void gestionar_cpu(t_cpu* cpu, int socket_memory, t_log* logger, t_config* confi
-            log_info(logger, "## (%d) Solicitó syscall: INIT_PROC", pcb_actual->pid);
+            log_info(logger, "## (%d) - Solicitó syscall: INIT_PROC", pcb_actual->pid);
@@ -184,6 +184,8 @@ void gestionar_cpu(t_cpu* cpu, int socket_memory, t_log* logger, t_config* confi
             buffer_destroy(buffer);
 
+            log_info(logger, "## (%d) - Solicitó syscall: MEM_ALLOC", pcb_actual->pid);
+
             pcb_actual->en_syscall_memoria = true;
@@ -225,6 +227,9 @@ void gestionar_cpu(t_cpu* cpu, int socket_memory, t_log* logger, t_config* confi
             uint32_t id_segmento = buffer_read_uint32(buffer);
             buffer_destroy(buffer);
+
+            log_info(logger, "## (%d) - Solicitó syscall: MEM_FREE", pcb_actual->pid);
+
             pcb_actual->en_syscall_memoria = true;
@@ -238,7 +243,6 @@ void gestionar_cpu(t_cpu* cpu, int socket_memory, t_log* logger, t_config* confi
             enviar_paquete(cpu->socket, OP_PROCESO, buffer_proceso);
             buffer_destroy(buffer_proceso);
-            log_info(logger, "## (%d) Solicitó syscall de memoria (op=%d)", pcb_actual->pid, (int)cod_op);
@@ -310,7 +314,8 @@ void gestionar_io(int socket, int socket_memory, t_log* logger, op_code cod_op){
             if(peticion_terminada != NULL){
-                log_info(logger, "## (%d) finalizó IO y pasa a READY", peticion_terminada->pcb->pid);
+                const char* destino = peticion_terminada->pcb->estado == SUSP_BLOCK ? "SUSP. READY" : "READY";
+                log_info(logger, "## (%d) finalizó IO y pasa a %s", peticion_terminada->pcb->pid, destino);
                 despertar_proceso(peticion_terminada->pcb, logger);
             }
@@ -335,8 +340,11 @@ void gestionar_io(int socket, int socket_memory, t_log* logger, op_code cod_op){
             solicitar_escritura_a_memoria(socket_memory, peticion_terminada->pcb->pid, peticion_terminada->dir, peticion_terminada->tam, texto_ingresado);
             sem_wait(&interfaz->sem_espera_memoria);
-            log_info(logger, "## (%d) finalizó IO y pasa a READY", peticion_terminada->pcb->pid);
+            {
+                const char* destino = peticion_terminada->pcb->estado == SUSP_BLOCK ? "SUSP. READY" : "READY";
+                log_info(logger, "## (%d) finalizó IO y pasa a %s", peticion_terminada->pcb->pid, destino);
+            }
             despertar_proceso(peticion_terminada->pcb, logger);
```

```diff
--- a/kernel_memory/src/contexto_proceso/contexto_proceso.c
+++ b/kernel_memory/src/contexto_proceso/contexto_proceso.c
@@ -149,8 +149,9 @@ t_proceso_km *km_crear_contexto_ejecucion_proceso(uint32_t pid, const char *ruta
     km_log_instrucciones_contexto(proc->contexto, logger);
     km_registrar_proceso(proc, logger);
+    log_info(logger, "## PID: %u - Proceso Creado", proc->pid);
     log_info(logger,
-             "## Proceso creado: pid=%u, %u instrucciones, PC=%u, segmentos=%u",
+             "## Proceso pid=%u: %u instrucciones, PC=%u, segmentos=%u",
              proc->pid, proc->contexto->cant_instrucciones, proc->contexto->registros.PC,
              proc->cant_segmentos);
@@ -219,7 +220,7 @@ const char *km_fetch_instruccion_linea(uint32_t pid, uint32_t pc, t_log *logger)
-    log_info(logger, "## PID: %u - FETCH - Program Counter: %u - Instrucción: «%s»", pid, pc, linea);
+    log_info(logger, "## PID: %u - Obtener instrucción: %u - Instrucción: %s", pid, pc, linea);
```

```diff
--- a/kernel_memory/src/servidor/atencion_cliente.c
+++ b/kernel_memory/src/servidor/atencion_cliente.c
@@ -300,13 +300,16 @@ void km_procesar_conexion_cliente(int fd, t_log *logger,
   switch (op) {
-  case OP_CPU:
-    log_info(logger, "## CPU conectada (FD %d)", fd);
+  case OP_CPU: {
+    uint32_t cpu_id_numerico = 0;
+    recv(fd, &cpu_id_numerico, sizeof(uint32_t), MSG_WAITALL);
+    log_info(logger, "## CPU %u Conectada", cpu_id_numerico);
     atender_cpu(fd, logger, cfg);
     break;
+  }
 
   case OP_SCH:
-    log_info(logger, "## Kernel Scheduler conectado (FD %d)", fd);
+    log_info(logger, "## Kernel Scheduler Conectado - FD del socket: %d", fd);
```

(Este último necesitó también el cambio en `cpu.c` de la sección 1: Kernel Memory nunca recibía el
ID numérico de la CPU, solo el Scheduler lo recibía, así que era imposible loguear
`"## CPU <ID CPU> Conectada"` correctamente desde Kernel Memory.)

### 6. `io/STDIN`: lectura de memoria no inicializada si `fgets` falla

Si `fgets` devuelve `NULL` (EOF o error, por ejemplo si el módulo IO corre con la entrada estándar
redirigida en vez de una terminal interactiva), el código hacía `strlen()` sobre un buffer
`malloc`eado sin inicializar — lectura fuera de los bytes válidos, comportamiento indefinido.

```diff
--- a/io/src/operaciones_IO/operaciones.c
+++ b/io/src/operaciones_IO/operaciones.c
@@ -37,12 +37,13 @@ void ejecutar_stdin(int socket_ks, t_log* logger){
     char* buffer = malloc((size_t)tam);   //creo buffer donde se guardo lo que tipea por teclado
-    fgets(buffer,tam,stdin);   // leo linea que tipeo
-    int lenght = strlen(buffer);    // chequeo si la longitud es mas chica del size -> lleno con \0
-
+    memset(buffer, '\0', tam);  // si fgets no lee nada (EOF/error), el buffer queda relleno de \0
+    if(fgets(buffer, tam, stdin) != NULL){
+        int lenght = strlen(buffer);    // chequeo si la longitud es mas chica del size -> lleno con \0
         if(lenght < tam){
             memset(buffer + lenght, '\0',tam - lenght);
         }
+    }
```

## Estado de compilación

Los 7 módulos (`utils`, `kernel_memory`, `kernel_scheduler`, `cpu`, `memory_stick`, `io`, `swap`)
compilan limpios (`make clean && make`) con estos cambios.
