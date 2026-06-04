#include "actualizar_registros.h"
#include <utils/hello.h>
#include <utils/protocolos.h>


// Pedir a Memory
int pedir_contexto (int fd_memory, uint32_t pid,t_registros* regs) 
{
    enviar_cod_op(fd_memory, OP_CPU_PIDE_CONTEXTO);
    enviar_uint32(fd_memory, pid);
    // Mandamos el PID (lo uncio que necesita)

    uint32_t size;
    recibir_uint32(fd_memory, &size);

    // Recibimos buffer de registros
    t_buffer* buffer = buffer_create(size);
    recv(fd_memory,buffer -> stream,size, MSG_WAITALL);

    buffer_read(buffer, regs, sizeof(t_registros));
    buffer_destroy(buffer);
    

     log_info(logger, "## PID: %u - Contexto recibido - PC: %u", pid, regs->PC);
    
    return 0;
    

}
