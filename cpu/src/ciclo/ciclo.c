#include "ciclo.h"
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
 
    char* token = strtok(linea, " ");
 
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
 
// Función auxiliar: resuelve el puntero y tamaño de un registro por nombre
typedef struct {
    void*    ptr;
    uint32_t tamanio;
} t_registro_ref;
 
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
 
// Instrucciones de memoria — pendientes de implementación real
t_resultado_execute ejecutar_copy_mem(t_instruccion inst, t_registros* regs) { return CONTINUAR; }
t_resultado_execute ejecutar_mov_in  (t_instruccion inst, t_registros* regs) { return CONTINUAR; }
t_resultado_execute ejecutar_mov_out (t_instruccion inst, t_registros* regs) { return CONTINUAR; }
 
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
    return tabla_execute[inst.tipo](inst, regs);
}
 
// Función de ciclo de instrucción
 
void ciclo_instruccion(uint32_t pid, t_registros* regs, int fd_memory, int fd_scheduler)
{
    while (1) {
        // Fetch
        char* linea = fetch(pid, regs, fd_memory);
 
        // Decode
        t_instruccion inst = decode(linea);
        free(linea);
 
        // Execute
        t_resultado_execute resultado = execute(inst, regs);

        printf("EL RESULTADO ES %d\n", regs->AX);
        // Liberar params (strdup en decode)
        for (int i = 0; i < inst.num_params; i++) {
            free(inst.params[i]);
        }
 
        // Actualizar PC si la instrucción no lo modificó
        if (resultado != CONTINUAR_SIN_PC) {
            regs->PC++;
        }
 
        // Check Interrupt
        if (check_interrupt(fd_scheduler)) {
            log_info(logger, "## Interrupción recibida");
            // Devolver al scheduler con motivo INTERRUPTED
            t_buffer* buf = buffer_create(sizeof(uint32_t));
            buffer_add_uint32(buf, pid);
            enviar_paquete(fd_scheduler, OP_PROCESO_INTERRUPTED, buf);
            buffer_destroy(buf);
            break;
        }

        // Manejar syscalls y exit
        if (resultado == SYSCALL || resultado == ERROR) {
            if(inst.tipo == EXIT){
                t_buffer* buffer = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buffer, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_EXIT, buffer);
                buffer_destroy(buffer);
            }
            break;
        }
    }
}