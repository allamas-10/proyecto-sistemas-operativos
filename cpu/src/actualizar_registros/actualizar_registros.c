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

//enviar registros actualizados

int actualizar_contexto(int fd_memory, uint32_t pid, t_registros* regs)
{
     t_buffer* buffer = buffer_create(sizeof(t_registros));
    buffer_add(buffer, regs, sizeof(t_registros));
    // Cargo todo

    log_info(logger, "## PID: %u - Enviar Contexto - PC: %u", pid, regs->PC);
    enviar_cod_op(fd_memory,OP_CPU_ACTUALIZA_CONTEXTO);
    enviar_uint32(fd_memory,pid);

    send(fd_memory, buffer->stream, sizeof(t_registros), MSG_WAITALL); // lo mando 
    buffer_destroy(buffer);

    // Después de mandar, recibir el ACK
    int32_t ack;
    recv(fd_memory, &ack, sizeof(int32_t), MSG_WAITALL);
 
    return 0;
}
