#include "comunicacion_memoria.h"
#include "control_sc/control_sc.h"

void notificar_creacion_a_memoria(int socket, uint32_t pid, char* path){
    op_code cod_op = OP_CREAR_CONTEXTO_PROCESO;
    uint32_t path_len = strlen(path) + 1;

    t_buffer* buffer = buffer_create((sizeof(uint32_t) * 2) + path_len);
    buffer_add_uint32(buffer, pid);
    buffer_add_string(buffer, path_len, path);

    pthread_mutex_lock(&mutex_socket_memoria);
    enviar_paquete(socket, cod_op, buffer);
    pthread_mutex_unlock(&mutex_socket_memoria);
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

            pthread_mutex_lock(&mutex_lista_global_mutex);
            for(int i = 0; i < list_size(lista_procesos_global) ; i++){
                t_pcb* pcb_a_matar = list_get(lista_procesos_global, i);

                if(pcb_a_matar->estado != EXIT){
                    finalizar_proceso(pcb_a_matar, "BSOD", logger);
                }
            }
            pthread_mutex_unlock(&mutex_lista_procesos_global);

            sleep(2);

            log_error(logger, "## Apagando Kernel Scheduler por corrupción de memoria (BSOD)");
            exit(EXIT_FAILURE);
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
            lanzar_des_suspension_async(fd_memory, logger);
            break;
        case OP_RESPUESTA_DES_SUSPENSION:
        {
            uint32_t size;
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_resp = buffer_create(size);
            recv(fd_memory, buffer_resp->stream, size, MSG_WAITALL);

            uint32_t pid_resp = buffer_read_uint32(buffer_resp);
            uint32_t exito = buffer_read_uint32(buffer_resp);
            buffer_destroy(buffer_resp);

            bool _buscar_pid(void* p){
                return ((t_pcb*)p)->pid == pid_resp;
            }
            
            pthread_mutex_lock(&mutex_lista_procesos_global);
            t_pcb* pcb_resp = list_find(lista_procesos_global, _buscar_pid);
            pthread_mutex_unlock(&mutex_lista_procesos_global);

            if(pcb_resp != NULL){
                pcb_resp->des_suspension_exitosa = (exito == 1);
                sem_post(&pcb_resp->sem_espera_memoria);
            }
            break;
        }
        case OP_NOTIF_CONTEXTO_CREADO:

            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);

            t_buffer* buffer_contexto = buffer_create(size);
            recv(fd_memory, buffer_contexto->stream, size, MSG_WAITALL);
            uint32_t pid_confirmado = buffer_read_uint32(buffer_contexto);

            buffer_destroy(buffer_contexto);

            bool _buscar_por_pid(void* p){
                return ((t_pcb*)p)->pid == pid_confirmado;
            }
            pthread_mutex_lock(&mutex_espera_creacion);
            t_pcb* pcb_nuevo = list_remove_by_condition(lista_espera_creacion, _buscar_por_pid);
            pthread_mutex_unlock(&mutex_espera_creacion);

            log_info(logger, "Memoria confirmó la creación del contexto para el PID: %d", pid_confirmado);

            if(pcb_nuevo != NULL){
                pthread_mutex_lock(&mutex_NEW);
                list_add(cola_NEW, pcb_nuevo);
                pthread_mutex_unlock(&mutex_NEW);

                sem_post(&sem_procesos_new);
            }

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
        case OP_COMPACTACION_NECESARIA:
            log_info(logger, "## Inicio de compactación");

            compactacion_en_curso = true;
            pthread_mutex_lock(&mutex_ejecuciones);
            int cpus_a_desalojar = list_size(lista_ejecuciones);
            int cpus_reales_a_desalojar = 0;

            for(int i = 0; i < cpus_a_desalojar; i++){

                t_ejecucion* exec = list_get(lista_ejecuciones, i);
                if(exec->pcb->en_syscall_memoria){
                    exec->pcb->interrupcion_pendiente = true;
                }
                else{
                    disparar_interrupcion(exec->socket_cpu, exec->pcb, logger);
                    cpus_reales_a_desalojar++;
                }
            }
            pthread_mutex_unlock(&mutex_ejecuciones);

            for(int i = 0; i < cpus_reales_a_desalojar; i++){
                sem_wait(&sem_cpus_desalojadas);
            }
    
            op_code orden_compactar = OP_INICIAR_COMPACTACION;
            pthread_mutex_lock(&mutex_socket_memoria);
            send(fd_memory, &orden_compactar, sizeof(op_code), 0);
            pthread_mutex_unlock(&mutex_socket_memoria);
            break;
        
        case OP_COMPACTACION_FINALIZADA:
            log_info(logger, "## Fin de compactación");
            compactacion_en_curso = false;
            sem_post(&sem_fin_compactacion);
            intentar_des_suspender_procesos(fd_memory, logger);
            break;
        
        case OP_OK_MEM_ALLOC:
        case OP_OK_MEM_FREE:
        {
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_ok_mem = buffer_create(size);
            recv(fd_memory, buffer_ok_mem->stream, size, MSG_WAITALL);

            uint32_t pid_despierto = buffer_read_uint32(buffer_ok_mem);
            buffer_destroy(buffer_ok_mem);

            t_pcb* pcb_esperando = NULL;
            bool estaba_en_exec = false;

            pthread_mutex_lock(&mutex_ejecuciones);
            for(int i = 0; i < list_size(lista_ejecuciones); i++){
                t_ejecucion* exec = list_get(lista_ejecuciones, i);
                if(exec->pcb->pid == pid_despierto){
                    pcb_esperando = exec->pcb;
                    estaba_en_exec = true;
                    break;
                }
            }
            pthread_mutex_unlock(&mutex_ejecuciones);

            if(estaba_en_exec){
                pcb_esperando->espera_asincrona_memoria = false;
                sem_post(&pcb_esperando->sem_espera_memoria);
            }
            else{
                bool _buscar_pid(void* p){ return ((t_pcb*)p)->pid == pid_despierto; }

                pthread_mutex_lock(&mutex_espera_memoria);
                pcb_esperando = list_remove_by_condition(lista_espera_memoria, _buscar_pid);
                pthread_mutex_unlock(&mutex_espera_memoria);

                if(pcb_esperando != NULL){
                    log_info(logger, "## (%d) finalizó la espera de memoria", pcb_esperando->pid);
                    despertar_proceso(pcb_esperando, logger);
                }
                else{
                    log_error(logger, "Llegó respuesta de memoria para pid %d pero no está en ejecución", pid_despierto);
                }
            break;
            }

        }
        case OP_MEM_ALLOC_ESPERA:
        {
            uint32_t size;
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_espera = buffer_create(size);
            recv(fd_memory, buffer_espera->stream, size, MSG_WAITALL);
            uint32_t pid_a_bloquear = buffer_read_uint32(buffer_espera);
            buffer_destroy(buffer_espera);

            pthread_mutex_lock(&mutex_ejecuciones);
            for(int i = 0; i < list_size(lista_ejecuciones); i++){
                t_ejecucion* exec = list_get(lista_ejecuciones, i);
                if(exec->pcb->pid == pid_a_bloquear){
                    exec->pcb->espera_asincrona_memoria = true;
                    sem_post(&exec->pcb->sem_espera_memoria);
                    break;
                }
            }
            pthread_mutex_unlock(&mutex_ejecuciones);
            break;
        }
        case OP_RESPUESTA_CHECK_ESPACIO:
        {
            recv(fd_memory, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer_resp = buffer_create(size);
            recv(fd_memory, buffer_resp->stream, size, MSG_WAITALL);

            uint32_t pid_respuesta = buffer_read_uint32(buffer_resp);
            uint32_t entra_sin_compactar = buffer_read_uint32(buffer_resp);
            buffer_destroy(buffer_resp);

            t_pcb* pcb_esperando_susp = NULL;
            pthread_mutex_lock(&mutex_lista_susp_ready);
            for(int i = 0; i < list_size(lista_susp_ready); i++){

                t_pcb* p = list_get(lista_susp_ready, i);
                if(p->pid == pid_respuesta){
                    pcb_esperando_susp = p;
                    break;
                }
            }
            pthread_mutex_unlock(&mutex_lista_susp_ready);

            if(pcb_esperando_susp != NULL){
                pcb_esperando_susp->entra_en_memoria = (entra_sin_compactar == 1);
                sem_post(&pcb_esperando_susp->sem_espera_memoria);
            }
            break;
        }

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
    
    pthread_mutex_lock(&mutex_socket_memoria);
    enviar_paquete(socket_memory, OP_LEER_MEMORIA, buffer);
    pthread_mutex_unlock(&mutex_socket_memoria);
    buffer_destroy(buffer);
}

void solicitar_escritura_a_memoria(int socket_memory, uint32_t pid, uint32_t dir_logica, uint32_t tam, char* texto_a_escribir){
    t_buffer* buffer = buffer_create(sizeof(uint32_t) * 3 + tam);

    buffer_add_uint32(buffer, pid);
    buffer_add_uint32(buffer, dir_logica);
    buffer_add_uint32(buffer, tam);

    buffer_add(buffer, texto_a_escribir, tam);

    pthread_mutex_lock(&mutex_socket_memoria);
    enviar_paquete(socket_memory, OP_ESCRIBIR_MEMORIA, buffer);
    pthread_mutex_unlock(&mutex_socket_memoria);
    buffer_destroy(buffer);
}

void reenviar_paquete_a_memoria(int socket_memory, op_code op, uint32_t pid, uint32_t id_segmento){

    t_buffer* buffer_memoria = buffer_create(sizeof(uint32_t) * 3);
    buffer_add_uint32(buffer_memoria, pid);
    buffer_add_uint32(buffer_memoria, id_segmento);

    pthread_mutex_lock(&mutex_socket_memoria);
    enviar_paquete(socket_memory, op, buffer_memoria);
    pthread_mutex_unlock(&mutex_socket_memoria);
    buffer_destroy(buffer_memoria);

    return;
}

bool consultar_espacio_a_memoria(int socket_memory, t_pcb* pcb){
    t_buffer* buffer = buffer_create(sizeof(uint32_t));
    buffer_add_uint32(buffer, pcb->pid);

    pthread_mutex_lock(&mutex_socket_memoria);
    enviar_paquete(socket_memory, OP_CHECK_ESPACIO_DES_SUSPENSION, buffer);
    pthread_mutex_unlock(&mutex_socket_memoria);
    buffer_destroy(buffer);

    sem_wait(&pcb->sem_espera_memoria);

    return pcb->entra_en_memoria;
}