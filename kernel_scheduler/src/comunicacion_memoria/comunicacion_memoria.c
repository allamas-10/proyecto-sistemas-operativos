#include "comunicacion_memoria.h"

void notificar_creacion_a_memoria(int socket, uint32_t pid, char* path){
    op_code cod_op = OP_CREAR_CONTEXTO_PROCESO;
    uint32_t path_len = strlen(path) + 1;

    t_buffer* buffer = buffer_create((sizeof(uint32_t) * 2) + path_len);
    buffer_add_uint32(buffer, pid);
    buffer_add_string(buffer, path_len, path);

    enviar_paquete(socket, cod_op, buffer);
    buffer_destroy(buffer);
    return;
}

void* hilo_escucha_memoria(void* args){
    kernel_memory_args* temp_args = (kernel_memory_args*) args;
    int fd_memory = temp_args->socket;
    t_log* logger = temp_args->log_sc;

    op_code cod_op;

    while(1){

        if(recv(fd_memory, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0){
            log_error(logger, "Conexión perdida con Kernel Memory");
            return NULL;
        }
        uint32_t size;

        switch (cod_op)
        {
        case OP_NOTIF_BSOD:

            log_error(logger, "## Blue Screen Death (BSOD) detectado\n");
            break;
        case OP_NOTIF_MEMORIA:

            int32_t tam_memoria;
            log_info(logger, "## Nueva memoria disponible\n");
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer = buffer_create(size);
            recv(fd_memory, buffer->stream, size, MSG_WAITALL);
            buffer_read(buffer, &tam_memoria, sizeof(int32_t));
            buffer_destroy(buffer);

            log_info(logger, "Memoria disponible: %d", (int32_t) tam_memoria);
            break;
        case OP_NOTIF_CONTEXTO_CREADO:
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);

            t_buffer* buffer_contexto = buffer_create(size);
            recv(fd_memory, buffer_contexto->stream, size, MSG_WAITALL);
            uint32_t pid_confirmado = buffer_read_uint32(buffer_contexto);

            buffer_destroy(buffer_contexto);

            log_info(logger, "Memoria confirmó la creación del contexto para el PID: %d", pid_confirmado);

            break;
        default:
            log_warning(logger, "Mensaje desconocido de memoria\n");
            break;
        }
    }

    return NULL;
}