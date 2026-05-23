#include "interrupciones.h"
#include <utils/hello.h>
#include <utils/hilos.h>
#include <utils/protocolos.h>

int hay_interrupcion = 0;
pthread_mutex_t mutex_interrupcion = PTHREAD_MUTEX_INITIALIZER;
// el PTHREAD_MUTEX_INITIALIZER, inicializa el semaforo directamente


void* escuchar_scheduler(void* args) 
{
    t_args_hilo_scheduler* temp_args = (t_args_hilo_scheduler*) args;
    while(1) 
    {
    op_code cod_op;
    if(recv(temp_args->fd_scheduler, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0)
        {
        break;
        }
   
    switch(cod_op)
        {
        
        case OP_PROCESO:
        {
        uint32_t size;
        recv(temp_args->fd_scheduler, &size, sizeof(uint32_t), MSG_WAITALL);
        t_buffer* buffer = buffer_create(size);
        recv(temp_args->fd_scheduler, buffer->stream, size, MSG_WAITALL);
        temp_args->pid_a_ejecutar = buffer_read_uint32(buffer);
        buffer_destroy(buffer);
        sem_post(&temp_args->sem_proceso_listo);
        break;
        }
        
        case OP_INTERRUPT:
        {
        pthread_mutex_lock(&mutex_interrupcion);
        hay_interrupcion = 1;
        pthread_mutex_unlock(&mutex_interrupcion);
        break;
        }
        default:
            break;
        }
    
    }

return NULL;
}
