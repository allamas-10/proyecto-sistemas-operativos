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