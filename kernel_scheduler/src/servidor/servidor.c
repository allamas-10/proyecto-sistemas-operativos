#include "servidor.h"
volatile sig_atomic_t seguir_corriendo = 1;

void sc_servidor_espera(int fd_escucha, int fd_kernelmemory, t_log* log_sc, t_config* config_sc){

    while(seguir_corriendo){

        //Compilamos los argumentos para luego pasarlos al hilo
        atender_cliente_args* args = malloc(sizeof(atender_cliente_args));
        args->fd_cliente = accept(fd_escucha, NULL, NULL);
        args->fd_kernelmemory = fd_kernelmemory;
        args->log_sc = log_sc;
        args->config_sc = config_sc;

        if(args->fd_cliente != -1){
            pthread_t hilo_cliente;

            pthread_create(&hilo_cliente, NULL, (void*) atender_cliente, args);

            pthread_detach(hilo_cliente);
        }
        else{
            free(args);
        }
    }

    return;
}

void capturar_sigint(int señal){
    seguir_corriendo = 0;
}

void atender_cliente(void* args){

    atender_cliente_args* temp_args = (atender_cliente_args*)args;
    int socket_cliente = temp_args->fd_cliente;
    int socket_memory = temp_args->fd_kernelmemory;
    t_log* logger = temp_args->log_sc;
    t_config* config = temp_args->config_sc;
    free(temp_args);

    op_code cod_op;
    uint32_t cpu_id;

    //Recibimos el handshake para luego evaluarlo
    if(recv(socket_cliente, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0){

        log_error(logger, "Error al recibir el handshake");
        close(socket_cliente);
        return;
    }
    int32_t resultOk = 0;
    int32_t resultError = -1;

    switch (cod_op)
    {
    case OP_CPU:

        recv(socket_cliente, &cpu_id, sizeof(uint32_t), MSG_WAITALL);
        send(socket_cliente, &resultOk, sizeof(int32_t), 0);
        t_cpu* nueva_cpu = malloc(sizeof(t_cpu));
        nueva_cpu->id = cpu_id;
        nueva_cpu->socket = socket_cliente;
        sem_post(&sem_cpus_libres);

        pthread_mutex_lock(&mutex_lista_cpus);
        list_add(lista_cpus, nueva_cpu);
        pthread_mutex_unlock(&mutex_lista_cpus);

        gestionar_cpu(socket_cliente, cpu_id, socket_memory, logger, config, cod_op);
        break;
    case OP_IO:

        send(socket_cliente, &resultOk, sizeof(int32_t), 0);
        gestionar_io(socket_cliente, socket_memory, logger, cod_op);
        break;
    default:

        log_error(logger, "error: codigo de operacion desconocida");
        send(socket_cliente, &resultError, sizeof(resultError), 0);
        close(socket_cliente);
        break;
    }
    return;
}

void gestionar_cpu(int socket, int cpu_id, int socket_memory, t_log* logger, t_config* config, op_code cod_op){
    log_info(logger, "## CPU %d Conectada", cpu_id);

    while(1){
        
        if(recv(socket, &cod_op, sizeof(cod_op), MSG_WAITALL) <= 0){
            log_warning(logger, "CPU %d desconectada\n", cpu_id);

            pthread_mutex_lock(&mutex_lista_cpus);

            bool _es_la_misma_cpu(void* p){ return ((t_cpu*)p)->id == cpu_id;}
            void* cpu_encontrada = list_remove_by_condition(lista_cpus, _es_la_misma_cpu);

            if(cpu_encontrada != NULL){
                //Si se encontraba en la lista entonces le restamos un valor al semaforo
                free(cpu_encontrada);
                sem_wait(&sem_cpus_libres);
            }

        pthread_mutex_unlock(&mutex_lista_cpus);

        close(socket);
        return;
        }

        switch (cod_op)
        {
        case OP_PROCESO_INTERRUPTED:
        case OP_PROCESO_EXIT:
        case OP_SLEEP:
        case OP_STDIN:
        case OP_STDOUT:
        {
            t_pcb* pcb_actualizado;
            t_buffer* buffer = NULL;
            if(cod_op == OP_PROCESO_EXIT || cod_op == OP_PROCESO_INTERRUPTED){
                pcb_actualizado = recibir_pcb(socket);
            }
            else{
                uint32_t size;
                recv(socket, &size, sizeof(uint32_t), MSG_WAITALL);
                buffer = buffer_create(size);
                recv(socket, buffer->stream, size, MSG_WAITALL);

                pcb_actualizado = pcb_deserializar(buffer);
            }
            
            t_pcb* pcb_viejo = obtener_pcb_ejecucion(socket);

            //Aca borramos la ejecucion de la lista pero existe el pcb
            borrar_ejecucion(socket, pcb_actualizado->pid);
            //Aca borramos el pcb que quedo viejo y dejamos el nuevo
            free(pcb_viejo);

            manejar_retorno_proceso(pcb_actualizado, cod_op, logger, buffer);
            
            pthread_mutex_lock(&mutex_lista_cpus);
            list_add(lista_cpus, (void*)(intptr_t)socket);
            pthread_mutex_unlock(&mutex_lista_cpus);

            sem_post(&sem_cpus_libres);

            break;
        }
        case OP_MUTEX_CREATE:
        case OP_MUTEX_LOCK:
        case OP_MUTEX_UNLOCK:
        {
            uint32_t size;
            recv(socket, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer = buffer_create(size);
            recv(socket, buffer->stream, size, MSG_WAITALL);

            t_pcb* pcb_actualizado = pcb_deserializar(buffer);

            char* nombre_recurso = buffer_read_string(buffer);

            t_pcb* pcb_viejo = obtener_pcb_ejecucion(socket);
            borrar_ejecucion(socket, pcb_viejo->pid);
            free(pcb_viejo);

            manejar_protocolo_mutex(pcb_actualizado, cod_op, nombre_recurso, logger);
            free(nombre_recurso);
            buffer_destroy(buffer);

            pthread_mutex_lock(&mutex_lista_cpus);
            list_add(lista_cpus, (void*)(intptr_t) socket);
            pthread_mutex_unlock(&mutex_lista_cpus);
            sem_post(&sem_cpus_libres);

            break;
        }
        default:
            log_warning(logger, "Proceso desconocido");
            break;
        }

    }
    return;


}

void gestionar_io(int socket, int socket_memory, t_log* logger, op_code cod_op){
    io_tipo tipo;

    if(recv(socket, &tipo, sizeof(io_tipo), MSG_WAITALL) <= 0){
        log_warning(logger, "Error al recibir el tipo de IO en el socket %d", socket);
        close(socket);
        return;
    }

    t_interfaz_io* interfaz = malloc(sizeof(t_interfaz_io));
    interfaz->socket = socket;
    interfaz->tipo = tipo;
    interfaz->procesos_bloqueados = list_create();
    pthread_mutex_init(&interfaz->mutex_cola, NULL);

    pthread_mutex_lock(&mutex_lista_interfaces);
    list_add(lista_interfaces_conectadas, interfaz);
    pthread_mutex_unlock(&mutex_lista_interfaces);

    log_info(logger, "## Interfaz de IO conectada - Tipo: %d", tipo);

    while(seguir_corriendo){

        if(recv(socket, &cod_op, sizeof(cod_op), MSG_WAITALL) <= 0){
        log_warning(logger, "Interfaz de IO (socket %d) desconectada", socket);
        break;
        }

        if(cod_op == OP_FIN){
            pthread_mutex_lock(&interfaz->mutex_cola);
            t_pcb* pcb_desbloqueado = list_remove(interfaz->procesos_bloqueados, 0);
            pthread_mutex_unlock(&interfaz->mutex_cola);

            if(pcb_desbloqueado != NULL){
                log_info(logger, "# (%d) finalizo IO y pasa a READY", pcb_desbloqueado->pid);

                pcb_desbloqueado->estado = READY;

                pthread_mutex_lock(&mutex_READY);
                list_add(cola_READY, pcb_desbloqueado);
                pthread_mutex_unlock(&mutex_READY);
                sem_post(&sem_procesos_ready);
            }
        }
    }

    close(socket);
}