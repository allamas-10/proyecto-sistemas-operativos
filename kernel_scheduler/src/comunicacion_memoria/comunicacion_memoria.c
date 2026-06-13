#include "comunicacion_memoria.h"
#include <control_sc/control_sc.h>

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

        case OP_RESPUESTA_LECTURA:

            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_lectura = buffer_create(size);
            recv(fd_memory, buffer_lectura->stream, size, MSG_WAITALL);

            uint32_t pid = buffer_read_uint32(buffer_lectura);
            char* texto_leido = buffer_read_string(buffer_lectura);
            buffer_destroy(buffer_lectura);
            t_interfaz_io* interfaz_destino = NULL;

            pthread_mutex_lock(&mutex_lista_interfaces);
            for(int i = 0;i < list_size(lista_interfaces_conectadas); i++){
                t_interfaz_io* actual = list_get(lista_interfaces_conectadas, i);

                if(actual->tipo == IO_STDOUT){
                    pthread_mutex_lock(&actual->mutex_cola);

                    if(list_size(actual->procesos_bloqueados) > 0){
                        t_peticion_io* peticion_actual = list_get(actual->procesos_bloqueados, 0);

                        if(peticion_actual->pcb->pid == pid){
                            interfaz_destino = actual;
                            pthread_mutex_unlock(&actual->mutex_cola);
                            break;
                        }
                    }
                    pthread_mutex_unlock(&actual->mutex_cola);
                }
            }
            pthread_mutex_unlock(&mutex_lista_interfaces);

            if(interfaz_destino != NULL){
                interfaz_destino->dato_compartido = texto_leido;
                sem_post(&interfaz_destino->sem_espera_memoria);
            }
            else{
                log_error(logger, "Interfaz no encontrada para STDOUT");
                free(texto_leido);
            }

            break;

        case OP_RESPUESTA_MEM:
        {
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_mem = buffer_create(size);
            recv(fd_memory, buffer_mem->stream, size, MSG_WAITALL);
            uint32_t pid_mem = buffer_read_uint32(buffer_mem);
            int32_t resultado_mem = 0;
            buffer_read(buffer_mem, &resultado_mem, sizeof(int32_t));
            buffer_destroy(buffer_mem);

            t_pcb* pcb_mem = desbloquear_esperando_memoria(pid_mem);
            if(pcb_mem == NULL){
                log_warning(logger, "OP_RESPUESTA_MEM para pid %d pero no estaba esperando", pid_mem);
                break;
            }
            if(resultado_mem != 0){
                log_error(logger, "## (%d) MEM_ALLOC/MEM_FREE falló en Kernel Memory (resultado=%d)",
                          pid_mem, resultado_mem);
            }
            meter_en_ready(pcb_mem, logger);
            break;
        }

        case OP_OK_ESCRITURA:
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_ok = buffer_create(size);

            recv(fd_memory, buffer_ok->stream, size, MSG_WAITALL);
            uint32_t pid_escrito = buffer_read_uint32(buffer_ok);
            buffer_destroy(buffer_ok);
            t_interfaz_io* interfaz_escrito = NULL;

            pthread_mutex_lock(&mutex_lista_interfaces);
            for(int i = 0; i < list_size(lista_interfaces_conectadas); i++){
                t_interfaz_io* actual = list_get(lista_interfaces_conectadas, i);
                if(actual->tipo == IO_STDIN){
                    pthread_mutex_lock(&actual->mutex_cola);

                    if(list_size(actual->procesos_bloqueados) > 0){
                        t_peticion_io* peticion = list_get(actual->procesos_bloqueados, 0);
                        if(peticion->pcb->pid == pid_escrito){
                            interfaz_escrito = actual;
                            pthread_mutex_unlock(&actual->mutex_cola);
                            break;
                        }
                    }
                    pthread_mutex_unlock(&actual->mutex_cola);
                }
            }
            pthread_mutex_unlock(&mutex_lista_interfaces);
            
            if(interfaz_escrito != NULL){
                sem_post(&interfaz_escrito->sem_espera_memoria);
            }
            else{
                log_warning(logger, "Llegó ok de escritura para pid %d pero no se encontró su interfaz STDIN", pid_escrito);
            }
            break;

        default:
            log_warning(logger, "Mensaje desconocido de memoria\n");
            break;
        }
    }

    return NULL;
}

void pedir_lectura_a_memoria(int socket_memory, uint32_t pid, uint32_t dir, uint32_t tam){
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 3);
    buffer_add_uint32(buffer, pid);
    buffer_add_uint32(buffer, dir);
    buffer_add_uint32(buffer, tam);
    
    enviar_paquete(socket_memory, OP_LEER_MEMORIA, buffer);
    buffer_destroy(buffer);
}

void solicitar_escritura_a_memoria(int socket_memory, uint32_t pid, uint32_t dir_logica, uint32_t tam, char* texto_a_escribir){
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 3 + tam);

    buffer_add_uint32(buffer, pid);
    buffer_add_uint32(buffer, dir_logica);
    buffer_add_uint32(buffer, tam);

    buffer_add(buffer, texto_a_escribir, tam);

    enviar_paquete(socket_memory, OP_ESCRIBIR_MEMORIA, buffer);
    buffer_destroy(buffer);
}

void reenviar_paquete_a_memoria(int socket_memory, op_code op, t_buffer *buffer){
    if(buffer == NULL){
        return;
    }
    buffer->offset = 0;
    enviar_paquete(socket_memory, op, buffer);
}