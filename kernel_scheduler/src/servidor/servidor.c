#include "servidor.h"
#include "comunicacion_memoria/comunicacion_memoria.h"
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

        send(socket_cliente, &resultOk, sizeof(int32_t), 0);
        recv(socket_cliente, &cpu_id, sizeof(uint32_t), MSG_WAITALL);
        t_cpu* nueva_cpu = malloc(sizeof(t_cpu));
        nueva_cpu->id = cpu_id;
        nueva_cpu->socket = socket_cliente;
        log_info(logger, "## CPU %d Conectada", cpu_id);

        pthread_mutex_lock(&mutex_lista_cpus);
        list_add(lista_cpus, nueva_cpu);
        pthread_mutex_unlock(&mutex_lista_cpus);
        sem_post(&sem_cpus_libres);

        gestionar_cpu(nueva_cpu, socket_memory, logger, config, cod_op);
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

void gestionar_cpu(t_cpu* cpu, int socket_memory, t_log* logger, t_config* config, op_code cod_op){

    while(1){
        
        if(recv(cpu->socket, &cod_op, sizeof(cod_op), MSG_WAITALL) <= 0){
            log_warning(logger, "CPU %d desconectada\n", cpu->id);
            bool decrementar_sem = false;

            pthread_mutex_lock(&mutex_lista_cpus);

            bool _es_la_misma_cpu(void* p){ return ((t_cpu*)p)->id == cpu->id;}
            void* cpu_encontrada = list_remove_by_condition(lista_cpus, _es_la_misma_cpu);

            if(cpu_encontrada != NULL){
                //Si se encontraba en la lista entonces le restamos un valor al semaforo
                close(((t_cpu*)cpu_encontrada)->socket);
                free(cpu_encontrada);
                decrementar_sem = true;
            }
            else{
                close(cpu->socket);
            }

        pthread_mutex_unlock(&mutex_lista_cpus);

        if(decrementar_sem){
            sem_wait(&sem_cpus_libres);
        }

        return;
        }

        uint32_t size;

        recv(cpu->socket, &size, sizeof(uint32_t), MSG_WAITALL);
        t_buffer* buffer = buffer_create(size);
        recv(cpu->socket, buffer->stream, size, MSG_WAITALL);

        uint32_t pid = buffer_read_uint32(buffer);

        t_pcb* pcb_actual = obtener_pcb_ejecucion(cpu->socket);

        if(pcb_actual == NULL){
            log_error(logger, "Error: La CPU devolvió un pid pero no lo teníamos registrado en EXEC");
            buffer_destroy(buffer);
            continue;
        }
        else if(pcb_actual->pid != pid){
            log_error(logger, "Desincronización: Esperábamos PID %d pero la CPU devolvió %d", pcb_actual->pid, pid);
            buffer_destroy(buffer);
            continue;
        }

        if(cod_op != OP_MEM_ALLOC && cod_op != OP_MEM_FREE){

            borrar_ejecucion(cpu->socket, pcb_actual->pid);
        } 

        switch (cod_op)
        {
        case OP_PROCESO_INTERRUPTED:
        case OP_PROCESO_EXIT:
        case OP_SLEEP:
        case OP_STDIN:
        case OP_STDOUT:
        {

            manejar_retorno_proceso(pcb_actual, cod_op, logger, buffer, socket_memory);

            break;
        }
        case OP_MUTEX_CREATE:
        case OP_MUTEX_LOCK:
        case OP_MUTEX_UNLOCK:
        {

            char* nombre_recurso = buffer_read_string(buffer);

            manejar_protocolo_mutex(pcb_actual, cod_op, nombre_recurso, socket_memory, logger);
            free(nombre_recurso);
            buffer_destroy(buffer);
            break;
        }
        case OP_INIT_PROC:
        {
            log_info(logger, "## (%d) - Solicitó syscall: INIT_PROC", pcb_actual->pid);
            char* path = buffer_read_string(buffer);
            uint32_t prioridad_nueva = buffer_read_uint32(buffer);

            manejar_creacion_proceso_syscall(path, prioridad_nueva, socket_memory, logger);
            free(path);
            buffer_destroy(buffer);

            meter_en_ready(pcb_actual, logger);

            break;
        }
        case OP_MEM_ALLOC:
        {
            log_info(logger, "## (%d) - Solicitó syscall: MEM_ALLOC", pcb_actual->pid);
            uint32_t id_segmento = buffer_read_uint32(buffer);
            uint32_t tam_segmento = buffer_read_uint32(buffer);
            buffer_destroy(buffer);

            pcb_actual->en_syscall_memoria = true;

            t_buffer* buffer_memoria = buffer_create(sizeof(uint32_t) * 3);
            buffer_add_uint32(buffer_memoria, pcb_actual->pid);
            buffer_add_uint32(buffer_memoria, id_segmento);
            buffer_add_uint32(buffer_memoria, tam_segmento);
            pthread_mutex_lock(&mutex_socket_memoria);
            enviar_paquete(socket_memory, OP_MEM_ALLOC, buffer_memoria);
            pthread_mutex_unlock(&mutex_socket_memoria);
            buffer_destroy(buffer_memoria);

            sem_wait(&pcb_actual->sem_espera_memoria);

            pcb_actual->en_syscall_memoria = false;

            if(pcb_actual->espera_asincrona_memoria){
                log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCK", pcb_actual->pid);
                pcb_actual->estado = BLOCK;
                pcb_actual->id_bloqueo_actual++;
            
                t_args_suspension* args_susp = malloc(sizeof(t_args_suspension));
                args_susp->pcb = pcb_actual;
                args_susp->id_bloqueo = pcb_actual->id_bloqueo_actual;
                args_susp->logger = logger;
                args_susp->socket_memory = socket_memory;

                pthread_t thread_susp;
                pthread_create(&thread_susp, NULL, hilo_cronometro_suspension, args_susp);
                pthread_detach(thread_susp);

                pthread_mutex_lock(&mutex_espera_memoria);
                list_add(lista_espera_memoria, pcb_actual);
                pthread_mutex_unlock(&mutex_espera_memoria);

                borrar_ejecucion(cpu->socket, pcb_actual->pid);

                pthread_mutex_lock(&mutex_lista_cpus);
                list_add(lista_cpus, cpu);
                pthread_mutex_unlock(&mutex_lista_cpus);
                sem_post(&sem_cpus_libres);
            }
            else{
                if(pcb_actual->estado == EXIT){
                    borrar_ejecucion(cpu->socket, pcb_actual->pid);

                    pthread_mutex_lock(&mutex_lista_cpus);
                    list_add(lista_cpus, cpu);
                    pthread_mutex_unlock(&mutex_lista_cpus);
                    sem_post(&sem_cpus_libres);
                }
                else{

                    pthread_mutex_lock(&pcb_actual->mutex_interrupcion);
                    pcb_actual->interrupcion_enviada = false;
                    pthread_mutex_unlock(&pcb_actual->mutex_interrupcion);
                    
                    t_buffer* buffer_proceso = buffer_create(sizeof(uint32_t));
                    buffer_add_uint32(buffer_proceso, pcb_actual->pid);
                    enviar_paquete(cpu->socket, OP_PROCESO, buffer_proceso);
                    buffer_destroy(buffer_proceso);

                    if(pcb_actual->interrupcion_pendiente){
                        disparar_interrupcion(cpu->socket, pcb_actual, logger);
                        pcb_actual->interrupcion_pendiente = false;
                    }
                }
            }
 
            break;
        }
        case OP_MEM_FREE:
        {
            log_info(logger, "## (%d) - Solicitó syscall: MEM_FREE", pcb_actual->pid);
            uint32_t id_segmento = buffer_read_uint32(buffer);
            buffer_destroy(buffer);
            pcb_actual->en_syscall_memoria = true;
            reenviar_paquete_a_memoria(socket_memory, cod_op, pcb_actual->pid, id_segmento);

            sem_wait(&pcb_actual->sem_espera_memoria);
            pcb_actual->en_syscall_memoria = false;
            pthread_mutex_lock(&pcb_actual->mutex_interrupcion);
            pcb_actual->interrupcion_enviada = false;
            pthread_mutex_unlock(&pcb_actual->mutex_interrupcion);

            t_buffer* buffer_proceso = buffer_create(sizeof(uint32_t));
            buffer_add_uint32(buffer_proceso, pcb_actual->pid);
            enviar_paquete(cpu->socket, OP_PROCESO, buffer_proceso);
            buffer_destroy(buffer_proceso);

            if(pcb_actual->interrupcion_pendiente){
                disparar_interrupcion(cpu->socket, pcb_actual, logger);
                pcb_actual->interrupcion_pendiente = false;
            }

            break;
        }
        case OP_PROCESO_SEG_FAULT:
        {
            finalizar_proceso(pcb_actual, "SEG_FAULT", logger);
            buffer_destroy(buffer);
            break;
        }
        default:
            log_warning(logger, "Proceso desconocido");
            buffer_destroy(buffer);
            break;
        }
        
        if(cod_op != OP_MEM_ALLOC && cod_op != OP_MEM_FREE){

            pthread_mutex_lock(&mutex_lista_cpus);
            list_add(lista_cpus, cpu);
            pthread_mutex_unlock(&mutex_lista_cpus);

            sem_post(&sem_cpus_libres);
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
    interfaz->dato_compartido = NULL;
    interfaz->procesos_bloqueados = list_create();
    sem_init(&interfaz->sem_espera_memoria, 0, 0);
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
            t_peticion_io* peticion_terminada = list_remove(interfaz->procesos_bloqueados, 0);
            pthread_mutex_unlock(&interfaz->mutex_cola);

            if(peticion_terminada != NULL){
                log_info(logger, "## (%d) finalizó IO y pasa a READY", peticion_terminada->pcb->pid);
                despertar_proceso(peticion_terminada->pcb, logger);
            }
            free(peticion_terminada);
            
            if(!list_is_empty(interfaz->procesos_bloqueados)){
                t_peticion_io* siguiente_peticion = list_get(interfaz->procesos_bloqueados, 0);
                enviar_peticion_a_io_externo(interfaz, siguiente_peticion, socket_memory);
            }
        }
        else if(cod_op == OP_FIN_CON_DATOS){
            pthread_mutex_lock(&interfaz->mutex_cola);
            t_peticion_io* peticion_terminada = list_get(interfaz->procesos_bloqueados, 0);
            pthread_mutex_unlock(&interfaz->mutex_cola);

            char* texto_ingresado = malloc(peticion_terminada->tam);
            uint32_t size;
            recv(socket, &size, sizeof(uint32_t), MSG_WAITALL);
            t_buffer* buffer = buffer_create(size);
            recv(socket, buffer->stream, size, MSG_WAITALL);

            buffer_read(buffer, texto_ingresado, peticion_terminada->tam);

            solicitar_escritura_a_memoria(socket_memory, peticion_terminada->pcb->pid, peticion_terminada->dir, peticion_terminada->tam, texto_ingresado);
            sem_wait(&interfaz->sem_espera_memoria);

            pthread_mutex_lock(&interfaz->mutex_cola);
            list_remove(interfaz->procesos_bloqueados, 0);
            pthread_mutex_unlock(&interfaz->mutex_cola);

            const char* destino = peticion_terminada->pcb->estado == SUSP_BLOCK ? "SUSP_READY" : "READY";
            log_info(logger, "## (%d) finalizó IO y pasa a %s", peticion_terminada->pcb->pid, destino);
            
            despertar_proceso(peticion_terminada->pcb, logger);
            free(texto_ingresado);
            free(peticion_terminada);
            buffer_destroy(buffer);

            pthread_mutex_lock(&interfaz->mutex_cola);
            if(!list_is_empty(interfaz->procesos_bloqueados)){
                t_peticion_io* siguiente_peticion = list_get(interfaz->procesos_bloqueados, 0);
                enviar_peticion_a_io_externo(interfaz, siguiente_peticion, socket_memory);
            }
            pthread_mutex_unlock(&interfaz->mutex_cola);
        }
    }
    pthread_mutex_lock(&mutex_lista_interfaces);
    bool _es_la_interfaz(void* i){ return ((t_interfaz_io*)i)->socket == socket;}
    list_remove_by_condition(lista_interfaces_conectadas, _es_la_interfaz);
    pthread_mutex_unlock(&mutex_lista_interfaces);

    list_destroy_and_destroy_elements(interfaz->procesos_bloqueados, free);
    pthread_mutex_destroy(&interfaz->mutex_cola);
    free(interfaz);

    close(socket);
}