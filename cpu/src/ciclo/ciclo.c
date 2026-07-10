/*
 * ciclo.c — implementa el ciclo de instrucción Fetch → Decode → Execute
 * de la CPU simulada.
 *
 * Las instrucciones de acceso a memoria (MOV_IN, MOV_OUT) necesitan conectarse
 * directamente a un Memory Stick. Para eso usan ms_direct.h, que se encarga de:
 *   1. Pedir a Kernel Memory la traducción de dirección lógica → ip:port:offset
 *   2. Conectarse al Memory Stick correspondiente y hacer la operación
 *
 * Las globals g_fd_km, g_pid_actual y g_cpu_id (definidas en cpu.c) son la
 * forma de pasar esa info a las funciones execute sin cambiar su firma.
 */
#include "ciclo.h"
#include "../ms_direct/ms_direct.h"
#include "../cpu.h"
#include <utils/hello.h>
#include <string.h>
#include <stdlib.h>
 
 // Fetchear
char* fetch(uint32_t pid, t_registros* regs, int fd_memory)
{
    log_info(logger, "## PID: %d - FETCH - Program Counter: %d", pid, regs->PC);
    enviar_cod_op(fd_memory, OP_FETCH_INSTRUCCION);
    enviar_uint32(fd_memory, pid);
    enviar_uint32(fd_memory, regs->PC);
 
    uint32_t size;
    recibir_uint32(fd_memory, &size);
 
    t_buffer* buffer = buffer_create(size);
    recv(fd_memory, buffer->stream, size, MSG_WAITALL);
 
    char* instruccion = buffer_read_string(buffer);
    buffer_destroy(buffer);
 
    return instruccion;
}
 
 //Decode cada instrucción
t_instruccion decode(char* linea)
{
    t_instruccion inst;
    inst.num_params = 0;
    inst.tipo = INST_INVALIDA;

    char* token = linea != NULL ? strtok(linea, " ") : NULL;
    if (token == NULL) return inst; // línea vacía (ej: fetch fuera de rango) → inválida

    if      (strcmp(token, "NOOP")         == 0) inst.tipo = NOOP;
    else if (strcmp(token, "SET")          == 0) inst.tipo = SET;
    else if (strcmp(token, "SUM")          == 0) inst.tipo = SUM;
    else if (strcmp(token, "SUB")          == 0) inst.tipo = SUB;
    else if (strcmp(token, "JNZ")          == 0) inst.tipo = JNZ;
    else if (strcmp(token, "COPY_MEM")     == 0) inst.tipo = COPY_MEM;
    else if (strcmp(token, "MOV_IN")       == 0) inst.tipo = MOV_IN;
    else if (strcmp(token, "MOV_OUT")      == 0) inst.tipo = MOV_OUT;
    else if (strcmp(token, "MUTEX_CREATE") == 0) inst.tipo = MUTEX_CREATE;
    else if (strcmp(token, "MUTEX_LOCK")   == 0) inst.tipo = MUTEX_LOCK;
    else if (strcmp(token, "MUTEX_UNLOCK") == 0) inst.tipo = MUTEX_UNLOCK;
    else if (strcmp(token, "MEM_ALLOC")    == 0) inst.tipo = MEM_ALLOC;
    else if (strcmp(token, "MEM_FREE")     == 0) inst.tipo = MEM_FREE;
    else if (strcmp(token, "SLEEP")        == 0) inst.tipo = SLEEP;
    else if (strcmp(token, "STDOUT")       == 0) inst.tipo = STDOUT;
    else if (strcmp(token, "STDIN")        == 0) inst.tipo = STDIN;
    else if (strcmp(token, "INIT_PROC")    == 0) inst.tipo = INIT_PROC;
    else if (strcmp(token, "EXIT")         == 0) inst.tipo = EXIT;
 
    // Avanzar al primer parámetro real (saltear el nombre de la instrucción)
    token = strtok(NULL, " ");
    while (token != NULL) {
        inst.params[inst.num_params] = strdup(token); // copia propia, hay que liberar después (el strdop hace malloc y strcpy que copia el string todo en uno)
        inst.num_params++;
        token = strtok(NULL, " ");
    }
 
    return inst;
}
 


t_registro_ref obtener_registro(t_registros* regs, char* nombre)
{
    t_registro_ref ref;
 
    if      (strcmp(nombre, "AX")  == 0) { ref.ptr = &regs->AX;  ref.tamanio = sizeof(uint8_t);  return ref; }
    else if (strcmp(nombre, "BX")  == 0) { ref.ptr = &regs->BX;  ref.tamanio = sizeof(uint8_t);  return ref; }
    else if (strcmp(nombre, "CX")  == 0) { ref.ptr = &regs->CX;  ref.tamanio = sizeof(uint8_t);  return ref; }
    else if (strcmp(nombre, "DX")  == 0) { ref.ptr = &regs->DX;  ref.tamanio = sizeof(uint8_t);  return ref; }
    else if (strcmp(nombre, "PC")  == 0) { ref.ptr = &regs->PC;  ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "EAX") == 0) { ref.ptr = &regs->EAX; ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "EBX") == 0) { ref.ptr = &regs->EBX; ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "ECX") == 0) { ref.ptr = &regs->ECX; ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "EDX") == 0) { ref.ptr = &regs->EDX; ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "SI")  == 0) { ref.ptr = &regs->SI;  ref.tamanio = sizeof(uint32_t); return ref; }
    else if (strcmp(nombre, "DI")  == 0) { ref.ptr = &regs->DI;  ref.tamanio = sizeof(uint32_t); return ref; }
 
    ref.ptr = NULL;
    ref.tamanio = 0;
    return ref;
}
 
//funciones execute
 
t_resultado_execute ejecutar_noop(t_instruccion inst, t_registros* regs)
{
    return CONTINUAR;
}
 
t_resultado_execute ejecutar_set(t_instruccion inst, t_registros* regs)
{
    t_registro_ref ref = obtener_registro(regs, inst.params[0]);
    if (ref.ptr == NULL) return ERROR;
    uint32_t valor = (uint32_t)atoi(inst.params[1]);
    memcpy(ref.ptr, &valor, ref.tamanio);
    // Si la instrucción modificó el PC (SET PC n), NO hay que sumarle 1 al final
    // del ciclo (nota al pie del enunciado). Sin esto, "SET PC 0" deja el PC en 1
    // en vez de 0 y, bajo desalojos por quantum, el loop se desincroniza y el PC
    // se va de rango (los procesos de puro NOOP terminan en SEG_FAULT).
    if (strcmp(inst.params[0], "PC") == 0) {
        return CONTINUAR_SIN_PC;
    }
    return CONTINUAR;
}
 
t_resultado_execute ejecutar_sum(t_instruccion inst, t_registros* regs)
{
    t_registro_ref ref_dst = obtener_registro(regs, inst.params[0]);
    t_registro_ref ref_src = obtener_registro(regs, inst.params[1]);
    uint32_t dst = 0, src = 0;
    memcpy(&dst, ref_dst.ptr, ref_dst.tamanio);
    memcpy(&src, ref_src.ptr, ref_src.tamanio);
    uint32_t resultado = dst + src;
    memcpy(ref_dst.ptr, &resultado, ref_dst.tamanio);
    return CONTINUAR;
}
 
t_resultado_execute ejecutar_sub(t_instruccion inst, t_registros* regs)
{
    t_registro_ref ref_dst = obtener_registro(regs, inst.params[0]);
    t_registro_ref ref_src = obtener_registro(regs, inst.params[1]);
    uint32_t dst = 0, src = 0;
    memcpy(&dst, ref_dst.ptr, ref_dst.tamanio);
    memcpy(&src, ref_src.ptr, ref_src.tamanio);
    uint32_t resultado = dst - src;
    memcpy(ref_dst.ptr, &resultado, ref_dst.tamanio);
    return CONTINUAR;
}
 
t_resultado_execute ejecutar_jnz(t_instruccion inst, t_registros* regs)
{
    t_registro_ref ref = obtener_registro(regs, inst.params[0]);
    uint32_t valor = 0;
    memcpy(&valor, ref.ptr, ref.tamanio);
    if (valor != 0) {
        regs->PC = (uint32_t)atoi(inst.params[1]);
        return CONTINUAR_SIN_PC;
    }
    return CONTINUAR;
}
 
t_resultado_execute ejecutar_copy_mem(t_instruccion inst, t_registros* regs) { 
     
    // 1. Obtener tamaño desde params[0] 
    t_registro_ref ref_tam = obtener_registro(regs, inst.params[0]);
    if (ref_tam.ptr == NULL) return ERROR; // Chequeo si hay algun problema
    uint32_t tam = 0;
    memcpy(&tam, ref_tam.ptr, ref_tam.tamanio);
    

    uint32_t dir_origen = regs->SI;
    uint32_t dir_destino = regs->DI;
    
    // 2. Buffer temporal
    void* buffer = malloc(tam);
    

    // 3. Leer desde SI
    uint32_t cant_origen = 0;
    t_tramo_ms* tramos_origen = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_origen, tam, &cant_origen);
    if (tramos_origen == NULL) {
        free(buffer);
        return ERROR;
    }
    uint32_t offset_buffer_origen = 0;
        for (uint32_t i = 0; i < cant_origen; i++) {
            if (cpu_ms_leer(tramos_origen[i].ip, tramos_origen[i].port, tramos_origen[i].offset, tramos_origen[i].tam,
                    buffer + offset_buffer_origen, g_cpu_id) != 0) {
                            free(buffer);
                            free(tramos_origen);
                            return ERROR;
    }
        offset_buffer_origen += tramos_origen[i].tam;
}

    // 4. Escribir en DI
    uint32_t cant_destino = 0;
    t_tramo_ms* tramos_destino = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_destino, tam, &cant_destino);
    if (tramos_destino == NULL) {
        free(buffer);
        free(tramos_origen);
        return ERROR;
    }
    uint32_t offset_buffer_destino = 0;
        for (uint32_t i = 0; i < cant_destino; i++) {
            if (cpu_ms_escribir(tramos_destino[i].ip, tramos_destino[i].port, tramos_destino[i].offset, tramos_destino[i].tam,
                    buffer + offset_buffer_destino, g_cpu_id) != 0) {
                            free(buffer);
                            free(tramos_destino);
                            return ERROR;
    }
        offset_buffer_destino += tramos_destino[i].tam;
}
    free(buffer);
    free(tramos_origen);
    free(tramos_destino);
    return CONTINUAR;
}
/*
 * MOV_IN reg_dato, reg_dir
 *
 * Lee sizeof(reg_dato) bytes desde la dirección lógica contenida en reg_dir
 * y los guarda en reg_dato. La CPU accede al Memory Stick directamente:
 *
 *   1. Le pide a KM que traduzca la dirección lógica → ip:port:offset del MS.
 *      KM usa la tabla de segmentos del proceso para hacer la traducción.
 *
 *   2. Se conecta al MS indicado y envía OP_MS_LEER con el offset y tamaño.
 *
 *   3. Guarda los bytes recibidos en el registro destino.
 *
 * Ejemplo: MOV_IN EAX, EBX
 *   - EBX contiene la dirección lógica 0x100
 *   - KM traduce 0x100 → MS en 127.0.0.1:9000, offset 256
 *   - La CPU lee sizeof(EAX)=4 bytes del MS y los guarda en EAX
 */
t_resultado_execute ejecutar_mov_in(t_instruccion inst, t_registros* regs) {
    // MOV_IN (Registro Datos): la dirección lógica de ORIGEN está en el registro SI
    if (inst.num_params < 1) return ERROR;
    t_registro_ref ref_dato = obtener_registro(regs, inst.params[0]);
    if (ref_dato.ptr == NULL) return ERROR;

    uint32_t dir_logica = regs->SI;

    // Traducción (puede abarcar más de un Memory Stick)
    uint32_t cant = 0;
    t_tramo_ms* tramos = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_logica,
                                                ref_dato.tamanio, &cant);
    if (tramos == NULL || cant == 0) {
        log_error(logger, "## MOV_IN: SEG_FAULT pid=%u dir=%u", g_pid_actual, dir_logica);
        free(tramos);
        return ERROR;
    }

    uint32_t offset_buf = 0;
    for (uint32_t i = 0; i < cant; i++) {
        if (cpu_ms_leer(tramos[i].ip, tramos[i].port, tramos[i].offset, tramos[i].tam,
                        (uint8_t*)ref_dato.ptr + offset_buf, g_cpu_id) != 0) {
            log_error(logger, "## MOV_IN: error de lectura en MS %s:%s offset=%u",
                      tramos[i].ip, tramos[i].port, tramos[i].offset);
            free(tramos);
            return ERROR;
        }
        offset_buf += tramos[i].tam;
    }

    uint32_t valor = 0;
    memcpy(&valor, ref_dato.ptr, ref_dato.tamanio);
    log_info(logger, "PID: %u - Acción: LEER - Dirección Física: %u - Valor: %u",
             g_pid_actual, tramos[0].offset, valor);
    free(tramos);
    return CONTINUAR;
}

/*
 * MOV_OUT reg_dir, reg_dato
 *
 * Escribe sizeof(reg_dato) bytes del valor de reg_dato en la dirección
 * lógica contenida en reg_dir. La CPU accede al Memory Stick directamente:
 *
 *   1. Le pide a KM que traduzca la dirección lógica → ip:port:offset del MS.
 *
 *   2. Se conecta al MS indicado y envía OP_MS_ESCRIBIR con offset, tamaño y datos.
 *
 * Ejemplo: MOV_OUT EBX, EAX
 *   - EBX contiene la dirección lógica 0x100
 *   - EAX contiene el valor a escribir
 *   - KM traduce 0x100 → MS en 127.0.0.1:9000, offset 256
 *   - La CPU escribe sizeof(EAX)=4 bytes en el MS
 */
t_resultado_execute ejecutar_mov_out(t_instruccion inst, t_registros* regs) {
    // MOV_OUT (Registro Datos): la dirección lógica de DESTINO está en el registro DI
    if (inst.num_params < 1) return ERROR;
    t_registro_ref ref_dato = obtener_registro(regs, inst.params[0]);
    if (ref_dato.ptr == NULL) return ERROR;

    uint32_t dir_logica = regs->DI;

    // Traducción (puede abarcar más de un Memory Stick)
    uint32_t cant = 0;
    t_tramo_ms* tramos = cpu_traducir_dir_multi(g_fd_km, g_pid_actual, dir_logica,
                                                ref_dato.tamanio, &cant);
    if (tramos == NULL || cant == 0) {
        log_error(logger, "## MOV_OUT: SEG_FAULT pid=%u dir=%u", g_pid_actual, dir_logica);
        free(tramos);
        return ERROR;
    }

    uint32_t offset_buf = 0;
    for (uint32_t i = 0; i < cant; i++) {
        if (cpu_ms_escribir(tramos[i].ip, tramos[i].port, tramos[i].offset, tramos[i].tam,
                            (uint8_t*)ref_dato.ptr + offset_buf, g_cpu_id) != 0) {
            log_error(logger, "## MOV_OUT: error de escritura en MS %s:%s offset=%u",
                      tramos[i].ip, tramos[i].port, tramos[i].offset);
            free(tramos);
            return ERROR;
        }
        offset_buf += tramos[i].tam;
    }

    uint32_t valor = 0;
    memcpy(&valor, ref_dato.ptr, ref_dato.tamanio);
    log_info(logger, "PID: %u - Acción: ESCRIBIR - Dirección Física: %u - Valor: %u",
             g_pid_actual, tramos[0].offset, valor);
    free(tramos);
    return CONTINUAR;
}
 
// Syscalls
t_resultado_execute ejecutar_mutex_create(t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_mutex_lock  (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_mutex_unlock(t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_mem_alloc   (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_mem_free    (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_sleep       (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_stdout      (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_stdin       (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_init_proc   (t_instruccion inst, t_registros* regs) { return SYSCALL; }
t_resultado_execute ejecutar_exit        (t_instruccion inst, t_registros* regs) { return SYSCALL; }
 
// Tabla de punteros a funciones de execute
t_resultado_execute (*tabla_execute[])(t_instruccion, t_registros*) = {
    ejecutar_noop,         // NOOP         = 0
    ejecutar_set,          // SET          = 1
    ejecutar_sum,          // SUM          = 2
    ejecutar_sub,          // SUB          = 3
    ejecutar_jnz,          // JNZ          = 4
    ejecutar_copy_mem,     // COPY_MEM     = 5
    ejecutar_mov_in,       // MOV_IN       = 6
    ejecutar_mov_out,      // MOV_OUT      = 7
    ejecutar_mutex_create, // MUTEX_CREATE = 8
    ejecutar_mutex_lock,   // MUTEX_LOCK   = 9
    ejecutar_mutex_unlock, // MUTEX_UNLOCK = 10
    ejecutar_mem_alloc,    // MEM_ALLOC    = 11
    ejecutar_mem_free,     // MEM_FREE     = 12
    ejecutar_sleep,        // SLEEP        = 13
    ejecutar_stdout,       // STDOUT       = 14
    ejecutar_stdin,        // STDIN        = 15
    ejecutar_init_proc,    // INIT_PROC    = 16
    ejecutar_exit,         // EXIT         = 17
};

static const char* nombre_instruccion(t_tipo_instruccion tipo) {
    static const char* nombres[] = {
        "NOOP", "SET", "SUM", "SUB", "JNZ", "COPY_MEM", "MOV_IN", "MOV_OUT",
        "MUTEX_CREATE", "MUTEX_LOCK", "MUTEX_UNLOCK", "MEM_ALLOC", "MEM_FREE",
        "SLEEP", "STDOUT", "STDIN", "INIT_PROC", "EXIT",
    };
    if ((size_t)tipo >= sizeof(nombres) / sizeof(nombres[0])) return "DESCONOCIDA";
    return nombres[tipo];
}

 //check interrupt
 
int check_interrupt(int fd_scheduler)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd_scheduler, &set);
 
    struct timeval tv = {0, 0}; // no bloqueante
    int retorno = select(fd_scheduler + 1, &set, NULL, NULL, &tv);
    if (retorno > 0) {
        op_code cod_op;
        recv(fd_scheduler, &cod_op, sizeof(op_code), MSG_WAITALL);
        if (cod_op == OP_INTERRUPT) {
            return 1;
        }
    }
    return 0;
}

//Tabla de punteros a funciones execute
 
t_resultado_execute execute(t_instruccion inst, t_registros* regs)
{
    if ((size_t)inst.tipo >= sizeof(tabla_execute) / sizeof(tabla_execute[0])) {
        return ERROR; // instrucción no reconocida (línea vacía / decode falló) -> SEG_FAULT
    }
    return tabla_execute[inst.tipo](inst, regs);
}
 
// Función de ciclo de instrucción
 
t_resultado_ciclo ciclo_instruccion(uint32_t pid, t_registros* regs, int fd_memory, int fd_scheduler)
{
    while (1) {
        // Fetch
        char* linea = fetch(pid, regs, fd_memory);

        // Decode
        t_instruccion inst = decode(linea);
        free(linea);

        // Log obligatorio: "## PID: <PID> - Ejecutando: <INSTRUCCION> - <PARAMETROS>"
        {
            char params_str[256] = "";
            for (int i = 0; i < inst.num_params; i++) {
                strncat(params_str, inst.params[i], sizeof(params_str) - strlen(params_str) - 1);
                if (i + 1 < inst.num_params) {
                    strncat(params_str, " ", sizeof(params_str) - strlen(params_str) - 1);
                }
            }
            log_info(logger, "## PID: %u - Ejecutando: %s - %s",
                     pid, nombre_instruccion(inst.tipo), params_str);
        }

        // Execute
        t_resultado_execute resultado = execute(inst, regs);

        // Actualizar PC si la instrucción no lo modificó
        if (resultado != CONTINUAR_SIN_PC) {
            regs->PC++;
        }

        // Check Interrupt
        if (check_interrupt(fd_scheduler)) {
            log_info(logger, "## Interrupción recibida");
            t_resultado_ciclo resultado_ciclo;
            resultado_ciclo.motivo = MOTIVO_INTERRUPCION;
            resultado_ciclo.inst = inst;
            // Caller es responsable de liberar inst.params
            return resultado_ciclo;
        }

        // Manejar SEG_FAULTS
        if (resultado == ERROR) {
            t_resultado_ciclo resultado_ciclo;
            resultado_ciclo.motivo = MOTIVO_SEG_FAULT;
            resultado_ciclo.inst = inst;
            return resultado_ciclo;
        }


        // Manejar syscalls y exit: retornar inst con params intactos para que el caller los use
        if (resultado == SYSCALL) {
            t_resultado_ciclo resultado_ciclo;
            resultado_ciclo.inst = inst;
            if (inst.tipo == (t_tipo_instruccion)EXIT) {
                resultado_ciclo.motivo = MOTIVO_EXIT;
            } else {
                resultado_ciclo.motivo = MOTIVO_SYSCALL;
            }
            // Caller es responsable de liberar inst.params
            return resultado_ciclo;
        }

        // Solo liberar params cuando continuamos el ciclo (no retornamos al caller)
        for (int i = 0; i < inst.num_params; i++) {
            free(inst.params[i]);
        }
    }
}
