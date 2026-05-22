#include "ciclo.h"
#include <utils/hello.h>

char* fetch(t_pcb* pcb, int fd_memory)
{
    log_info(logger, "## PID: %d - FETCH - Program Counter: %d", 
         pcb->pid, pcb->registros.PC);
    enviar_cod_op(fd_memory, OP_FETCH_INSTRUCCION);
    enviar_uint32(fd_memory, pcb -> pid);
    enviar_uint32(fd_memory, pcb -> registros.PC);
    
    // 1. Recibir el tamaño total del buffer
    uint32_t size;
    recibir_uint32(fd_memory, &size);

    // 2. Crear el buffer con ese tamaño y recibir todo
    t_buffer* buffer = buffer_create(size);
    recv(fd_memory, buffer->stream, size, MSG_WAITALL);

    // 3. Ahora buffer_read_string funciona porque adentro tiene:
    // [longitud del string (uint32_t)][bytes del string] v
    char* instruccion = buffer_read_string(buffer);

    // 4. Liberar
    buffer_destroy(buffer);

    return instruccion;
}

t_instruccion decode(char* linea)
{
    t_instruccion inst;
    inst.num_params = 0;

    // 1. Obtener el primer token (nombre de la instrucción)
    char* token = strtok(linea, " ");

    // 2. Comparar con cada instrucción posible y asignar el tipo

    if (strcmp(token, "NOOP") == 0) {
        inst.tipo = NOOP;
    } else if (strcmp(token, "SET") == 0) { 
        inst.tipo = SET;
    } else if (strcmp(token, "SUM") == 0) { 
        inst.tipo = SUM;
    } else if (strcmp(token, "SUB") == 0) { 
        inst.tipo = SUB;
    } else if (strcmp(token, "JNZ") == 0) { 
        inst.tipo = JNZ;
    } else if (strcmp(token, "COPY_MEM") == 0) { 
        inst.tipo = COPY_MEM;
    } else if (strcmp(token, "MOV_IN") == 0) { 
        inst.tipo = MOV_IN;
    } else if (strcmp(token, "MOV_OUT") == 0) { 
        inst.tipo = MOV_OUT;
    } else if (strcmp(token, "MUTEX_CREATE") == 0) { 
        inst.tipo = MUTEX_CREATE;
    } else if (strcmp(token, "MUTEX_LOCK") == 0) { 
        inst.tipo = MUTEX_LOCK;
    } else if (strcmp(token, "MUTEX_UNLOCK") == 0) { 
        inst.tipo = MUTEX_UNLOCK;
    } else if (strcmp(token, "MEM_ALLOC") == 0) { 
        inst.tipo = MEM_ALLOC;
    } else if (strcmp(token, "MEM_FREE") == 0) { 
        inst.tipo = MEM_FREE;
    } else if (strcmp(token, "SLEEP") == 0) { 
        inst.tipo = SLEEP;
    } else if (strcmp(token, "STDOUT") == 0) { 
        inst.tipo = STDOUT;
    } else if (strcmp(token, "STDIN") == 0) { 
        inst.tipo = STDIN;
    } else if (strcmp(token, "INIT_PROC") == 0) { 
        inst.tipo = INIT_PROC;
    } else if (strcmp(token, "INST_EXIT") == 0) { 
        inst.tipo = INST_EXIT;
    }  
    // 3. Leer los parámetros restantes con strtok(NULL, " ")
     while (token != NULL) {
    inst.params[inst.num_params] = token;
    inst.num_params++;
    token = strtok(NULL, " ");
     }
    return inst;
}

typedef struct {
    void* ptr;
    uint32_t tamanio;
} t_registro_ref; // lo utilizo ya que no se el tamaño del registro

t_registro_ref obtener_registro(t_pcb* pcb, char* nombre) /* función auxiliar para saber si el registro va a ocupar 1
                                                             0 4 bytes, para 1 utilizo uint8_t y para 4 utilizo uint32_t */
{
    t_registro_ref ref;

    if (strcmp(nombre, "AX") == 0) {
        ref.ptr = &pcb->registros.AX;
        ref.tamanio = sizeof(uint8_t);
        return ref;
    }
    if (strcmp(nombre, "BX") == 0) {
        ref.ptr = &pcb->registros.BX;
        ref.tamanio = sizeof(uint8_t);
        return ref;
    }
    if (strcmp(nombre, "CX") == 0) {
        ref.ptr = &pcb->registros.CX;
        ref.tamanio = sizeof(uint8_t);
        return ref;
    }
    if (strcmp(nombre, "DX") == 0) {
        ref.ptr = &pcb->registros.DX;
        ref.tamanio = sizeof(uint8_t);
        return ref;
    }
    // Hasta aca los de 1 byte

    if (strcmp(nombre, "PC") == 0) {
        ref.ptr = &pcb->registros.PC;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    if (strcmp(nombre, "EAX") == 0) {
        ref.ptr = &pcb->registros.EAX;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    if (strcmp(nombre, "EBX") == 0) {
        ref.ptr = &pcb->registros.EBX;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    if (strcmp(nombre, "ECX") == 0) {
        ref.ptr = &pcb->registros.ECX;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    if (strcmp(nombre, "EDX") == 0) {
        ref.ptr = &pcb->registros.EDX;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    
    //Los proximos se estructuran igual pero se utilizan para memoria 
    
    if (strcmp(nombre, "SI") == 0) {
        ref.ptr = &pcb->registros.SI;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    if (strcmp(nombre, "DI") == 0) {
        ref.ptr = &pcb->registros.DI;
        ref.tamanio = sizeof(uint32_t);
        return ref;
    }
    // Para casos donde no se encuentre el registro 
    ref.ptr = NULL;
    ref.tamanio = 0;
    return ref;

}

/* Lista de executes*/

t_resultado_execute ejecutar_noop(t_instruccion inst, t_pcb* pcb) 
    {
        return CONTINUAR;
    }

t_resultado_execute ejecutar_set(t_instruccion inst, t_pcb* pcb) 
    {
        // inst.params[0] es un char*, lo pasás directo a obtener_registro
        t_registro_ref ref =  obtener_registro(pcb, inst.params[0]);
        if (ref.ptr == NULL) {
            return ERROR;
        }
        // inst.params [1] es un char*, atoi lo va a pasar a int 
        uint32_t valor = atoi(inst.params[1]);
        memcpy(ref.ptr, &valor,ref.tamanio); // copia ref.tamanio bytes desde la dirección de valor hacia la dirección del registro en el PCB
        return CONTINUAR;
    }

t_resultado_execute ejecutar_sum(t_instruccion inst,t_pcb* pcb)
{
    t_registro_ref ref_destino= obtener_registro(pcb, inst.params[0]);
    t_registro_ref ref_inicio= obtener_registro(pcb, inst.params[1]);
    // Creo variables para cada uno de los registros
    uint32_t valor_destino = 0;
    uint32_t valor_inicio = 0;
    // Paso valor de registros a variables 
    memcpy(&valor_destino, ref_destino.ptr, ref_destino.tamanio);
    memcpy(&valor_inicio, ref_inicio.ptr, ref_inicio.tamanio);
    uint32_t resultado = valor_destino + valor_inicio;
    memcpy(ref_destino.ptr, &resultado, ref_destino.tamanio); //retorna el valor de la suma de los registros
    return CONTINUAR;
    
}
t_resultado_execute ejecutar_sub(t_instruccion inst,t_pcb* pcb)
{
    t_registro_ref ref_destino= obtener_registro(pcb, inst.params[0]);
    t_registro_ref ref_inicio= obtener_registro(pcb, inst.params[1]);
    // Creo variables para cada uno de los registros
    uint32_t valor_destino = 0;
    uint32_t valor_inicio = 0;
    // Paso valor de registros a variables 
    memcpy(&valor_destino, ref_destino.ptr, ref_destino.tamanio);
    memcpy(&valor_inicio, ref_inicio.ptr, ref_inicio.tamanio);
    uint32_t resultado = valor_destino - valor_inicio;
    memcpy(ref_destino.ptr, &resultado, ref_destino.tamanio); //retorna el valor de la resta de los registros
    return CONTINUAR;
}
t_resultado_execute ejecutar_jnz(t_instruccion inst, t_pcb* pcb)
{
    t_registro_ref ref = obtener_registro(pcb, inst.params[0]);
    uint32_t valor = 0;
    memcpy(&valor, ref.ptr, ref.tamanio);
    if (valor != 0)
    {
        pcb->registros.PC = atoi(inst.params[1]);
        return CONTINUAR_SIN_PC;
    }
    return CONTINUAR;
}

// De memoria
t_resultado_execute ejecutar_copy_mem(t_instruccion inst, t_pcb* pcb)
{
    return CONTINUAR;
}
t_resultado_execute ejecutar_mov_in(t_instruccion inst, t_pcb* pcb)
{
    return CONTINUAR;
}
t_resultado_execute ejecutar_mov_out(t_instruccion inst, t_pcb* pcb)
{
    return CONTINUAR;
}

// SYSCALLS
t_resultado_execute ejecutar_mutex_create(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_mutex_lock(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}

t_resultado_execute ejecutar_mutex_unlock(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_mem_alloc(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_mem_free(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_sleep(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_stdout(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_stdin(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_init_proc(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute ejecutar_exit(t_instruccion inst, t_pcb* pcb)
{
    return SYSCALL;
}
t_resultado_execute (*tabla_execute[])(t_instruccion, t_pcb*) = {
    ejecutar_noop,  // NOOP = 0
    ejecutar_set,        // 1 - SET
    ejecutar_sum,        // 2 - SUM
    ejecutar_sub,        // 3 - SUB
    ejecutar_jnz,        // 4 - JNZ
    ejecutar_copy_mem,   // 5 - COPY_MEM
    ejecutar_mov_in,     // 6 - MOV_IN
    ejecutar_mov_out,    // 7 - MOV_OUT
    ejecutar_mutex_create, // 8 - MUTEX_CREATE
    ejecutar_mutex_lock,
    ejecutar_mutex_unlock,
    ejecutar_mem_alloc,
    ejecutar_mem_free,
    ejecutar_sleep,
    ejecutar_stdout,
    ejecutar_stdin,
    ejecutar_init_proc,
    ejecutar_exit
};


t_resultado_execute execute(t_instruccion inst, t_pcb* pcb)
{
    t_resultado_execute resultado = tabla_execute[inst.tipo](inst, pcb); // Tabla de execute 
    return resultado;
}