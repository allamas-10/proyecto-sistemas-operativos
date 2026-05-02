#include "control_sc.h"
t_list* cola_NEW;
t_list* cola_READY;
t_list* cola_EXIT;
t_list* lista_cpus;
t_list* lista_ejecuciones;
t_list* lista_interfaces_conectadas;
t_list* lista_global_mutex;

pthread_mutex_t mutex_NEW;
pthread_mutex_t mutex_READY;
pthread_mutex_t mutex_EXIT;
pthread_mutex_t mutex_lista_cpus;
pthread_mutex_t mutex_ejecuciones;
pthread_mutex_t mutex_lista_interfaces;
pthread_mutex_t mutex_lista_global_mutex;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_cpus_libres;
sem_t sem_procesos_exit;

t_pcb* pcb_en_exe = NULL;
pthread_mutex_t mutex_EXEC;


bool iniciar_sc(char* ruta_config, t_config** config_sc, t_log** log_sc){

    *config_sc = config_create(ruta_config);
    if(*config_sc == NULL){
        fprintf(stderr, "No se ha podido abrir la ruta de configuracion %s\n", ruta_config);
        return false;
    }

    char* level_log = config_get_string_value(*config_sc, "LOG_LEVEL");

    if(level_log == NULL){
        fprintf(stderr, "No se ha encontrado el valor del LOG_LEVEL");
        config_destroy(*config_sc);
        return false;
    }

    t_log_level nivel = log_level_from_string(level_log);

    if(nivel == (t_log_level)-1){
        fprintf(stderr, "El valor añadido al LOG_LEVEL es invalido %s\n", level_log);
        config_destroy(*config_sc);
        return false;
    }

    *log_sc = log_create("kernel_scheduler.log", "kernel_scheduler", true, nivel);
    if(*log_sc == NULL){
        fprintf(stderr, "no se pudo crear el logger\n");
        config_destroy(*config_sc);
        return false;
    }
    return true;
}

void finalizar_sc(t_config** config_sc, t_log** log_sc, int fd_escucha, int fd_kernelmemory){

    close(fd_kernelmemory);
    close(fd_escucha);
    log_destroy(*log_sc);
    config_destroy(*config_sc);

    return;
}

void iniciar_planificador(){
    
    //Se inician las listas
    cola_NEW = list_create();
    cola_READY = list_create();
    cola_EXIT = list_create();
    lista_cpus = list_create();
    lista_ejecuciones = list_create();
    lista_interfaces_conectadas = list_create();
    lista_global_mutex = list_create();

    //Se inician los mutex
    pthread_mutex_init(&mutex_NEW, NULL);
    pthread_mutex_init(&mutex_READY, NULL);
    pthread_mutex_init(&mutex_EXIT, NULL);
    pthread_mutex_init(&mutex_EXEC, NULL);
    pthread_mutex_init(&mutex_lista_cpus, NULL);
    pthread_mutex_init(&mutex_ejecuciones, NULL);
    pthread_mutex_init(&mutex_lista_interfaces, NULL);
    pthread_mutex_init(&mutex_lista_global_mutex, NULL);

    //Se inician los semaforos
    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    sem_init(&sem_cpus_libres, 0, 0);
    sem_init(&sem_procesos_exit, 0, 0);

    return;
}

void* hilo_finalizador(void* args){
    int socket_memory = (int)(intptr_t) args;
    while(1){

        sem_wait(&sem_procesos_exit);

        pthread_mutex_lock(&mutex_EXIT);
        t_pcb* pcb = list_remove(cola_EXIT, 0);
        pthread_mutex_unlock(&mutex_EXIT);

        op_code op = OP_FINALIZACION_PROCESO;

        t_buffer* buffer = buffer_create(sizeof(uint32_t));
        buffer_add_uint32(buffer, pcb->pid);

        void* a_enviar = malloc(buffer->size + sizeof(op_code) + sizeof(uint32_t));
        int offset = 0;
        memcpy(a_enviar + offset, &op, sizeof(op_code));
        offset += sizeof(op_code);
        memcpy(a_enviar + offset, &buffer->size, sizeof(uint32_t));
        offset += sizeof(uint32_t);
        memcpy(a_enviar + offset, buffer->stream, buffer->size);

        send(socket_memory, a_enviar, buffer->size + sizeof(uint32_t) + sizeof(op_code), 0);

        buffer_destroy(buffer);
        free(a_enviar);
        free(pcb);
    }
    return NULL;
}

void* hilo_largo_plazo(void* args){

    t_log* logger = (t_log*) args;
    while(1){
        //Esperamos a que hayan procesos en ready
        sem_wait(&sem_procesos_new);

        pthread_mutex_lock(&mutex_NEW);
        t_pcb* pcb = list_remove(cola_NEW, 0);
        pthread_mutex_unlock(&mutex_NEW);

        //Pasamos el pcb de NEW->READY
        pcb->estado = READY;

        pthread_mutex_lock(&mutex_READY);
        list_add(cola_READY, pcb);
        pthread_mutex_unlock(&mutex_READY);

        log_info(logger, "## (%d) Pasa del estado NEW al estado READY", pcb->pid);

        //Avisamos que hay procesos en ready
        sem_post(&sem_procesos_ready);
    }

    return NULL;
}

void* hilo_corto_plazo(void* args){

    corto_plazo_args* temp_args = (corto_plazo_args*) args;
    char* algoritmo = config_get_string_value(temp_args->config_sc, "PLANIFICATION_ALGORITHM");
    while(1){
    
        sem_wait(&sem_procesos_ready);

        sem_wait(&sem_cpus_libres);

        t_pcb* pcb_a_ejecutar = planificar_segun_algoritmo(algoritmo);

        pcb_a_ejecutar->estado = EXEC;

        log_info(temp_args->log_sc, "## (%d) Pasa del estado READY a EXEC", pcb_a_ejecutar->pid);
        
        int fd_cpu = obtener_cpu_libre();
        registrar_ejecucion(fd_cpu, pcb_a_ejecutar);

        enviar_pcb(fd_cpu, pcb_a_ejecutar, OP_PCB);

        if(strcmp(algoritmo, "RR") == 0){
            int valor_quantum = config_get_int_value(temp_args->config_sc, "RR_QUANTUM");
            iniciar_hilo_quantum(pcb_a_ejecutar, fd_cpu, valor_quantum, temp_args->log_sc);
        }
    }

    return NULL;
}

t_pcb* planificar_segun_algoritmo(char* algoritmo){

    pthread_mutex_lock(&mutex_READY);
    //Como ahora desarrollamos fifo y RR se saca al ultimo de la cola
    t_pcb* pcb = list_remove(cola_READY, 0);
    pthread_mutex_unlock(&mutex_READY);
    return pcb;
}

void* hilo_timer_quantum(void* args){

    t_args_quantum* temp_args = (t_args_quantum*) args;
    int socket_cpu = temp_args->fd_cpu;
    uint32_t pid_objetivo = temp_args->pid_a_monitorear;
    int valor_quantum = temp_args->valor_quantum;

    usleep(valor_quantum * 1000);

    if(existe_en_lista(socket_cpu, pid_objetivo)){

        log_info((t_log*)temp_args->log_sc, "## (%d) Desalojado por fin de quantum", pid_objetivo);
        op_code interrupcion = OP_INTERRUPT;
        send(socket_cpu, &interrupcion, sizeof(op_code), 0);
    }

    free(temp_args);
    return NULL;
}

int obtener_cpu_libre(){

    pthread_mutex_lock(&mutex_lista_cpus);
    void* p = list_remove(lista_cpus, 0);
    pthread_mutex_unlock(&mutex_lista_cpus);

    return (int)(intptr_t)p;
}

void iniciar_hilo_quantum(t_pcb* pcb, int socket_actual, int valor_quantum, t_log* log_sc){
    pthread_t thread_quantum;

    t_args_quantum* args = malloc(sizeof(t_args_quantum));
    args->fd_cpu = socket_actual;
    args->pid_a_monitorear = pcb->pid;
    args->valor_quantum = valor_quantum;
    args->log_sc = log_sc;

    pthread_create(&thread_quantum, NULL, hilo_timer_quantum, args);
    pthread_detach(thread_quantum);
    return;
}

void registrar_ejecucion(int socket, t_pcb* pcb){

    t_ejecucion* ejec = malloc(sizeof(t_ejecucion));
    ejec->socket_cpu = socket;
    ejec->pcb = pcb;
    pthread_mutex_lock(&mutex_ejecuciones);
    list_add(lista_ejecuciones, ejec);
    pthread_mutex_unlock(&mutex_ejecuciones);

    return;
}
void borrar_ejecucion(int socket, uint32_t pid){

    pthread_mutex_lock(&mutex_ejecuciones);
    bool _buscar_ejecucion(void* p){
        t_ejecucion* e = (t_ejecucion*) p;
        return e->socket_cpu == socket && e->pcb->pid == pid;
    }
    list_remove_and_destroy_by_condition(lista_ejecuciones, _buscar_ejecucion, free);
    pthread_mutex_unlock(&mutex_ejecuciones);

    return;
}

t_pcb* obtener_pcb_ejecucion(int socket){

    pthread_mutex_lock(&mutex_ejecuciones);
    bool _es_el_socket(void* p){
        return ((t_ejecucion*)p)->socket_cpu == socket;
    }

    t_ejecucion* encontrado = list_find(lista_ejecuciones, _es_el_socket);
    t_pcb* pcb;
    if(encontrado != NULL){
        pcb = encontrado->pcb;
    }
    else{
        pcb = NULL;
    }
    pthread_mutex_unlock(&mutex_ejecuciones);

    return pcb;

}

bool existe_en_lista(int socket, uint32_t pid){

    pthread_mutex_lock(&mutex_ejecuciones);

    bool _es_la_ejecucion_buscada(void* p){
        t_ejecucion* e = (t_ejecucion*) p;
        return e->socket_cpu == socket && e->pcb->pid == pid; 
    }
    t_ejecucion* encontrado = list_find(lista_ejecuciones, _es_la_ejecucion_buscada);

    pthread_mutex_unlock(&mutex_ejecuciones);
    return encontrado != NULL;
}

void manejar_retorno_proceso(t_pcb* pcb, op_code motivo, t_log* logger, t_buffer* buffer){
    switch (motivo)
    {
    case OP_PROCESO_EXIT:
        buffer_destroy(buffer);
        pcb->estado = EXIT;
        pthread_mutex_lock(&mutex_EXIT);
        list_add(cola_EXIT, pcb);
        pthread_mutex_unlock(&mutex_EXIT);
        sem_post(&sem_procesos_exit);

        log_info(logger, "## (%d) finalizó su ejecución con motivo de SUCCESS", pcb->pid);
        break;
    
    case OP_PROCESO_INTERRUPTED:
        buffer_destroy(buffer);
        pcb->estado = READY;
        pthread_mutex_lock(&mutex_READY);
        list_add(cola_READY, pcb);
        pthread_mutex_unlock(&mutex_READY);

        log_info(logger, "## (%d) Pasa del estado EXEC al estado READY (Fin de Quantum)", pcb->pid);
        sem_post(&sem_procesos_ready);
        break;
    case OP_SLEEP:
    case OP_STDIN:
    case OP_STDOUT:
    {
        pcb->estado = BLOCK;

        //Desarrollar la funcion
        log_info(logger, "## (%d) Pasa del estado EXEC a BLOCK (Pedido de IO)", pcb->pid);
        if(motivo == OP_SLEEP){
            uint32_t tiempo = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, tiempo, 0, 0, IO_SLEEP, logger);

        }
        else if(motivo == OP_STDIN){
            uint32_t tam = buffer_read_uint32(buffer);
            uint32_t dir = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, 0, tam, dir, IO_STDIN, logger);
        }
        else{
            uint32_t dir = buffer_read_uint32(buffer);
            uint32_t tam = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, 0, tam, dir, IO_STDOUT, logger);
        }

        break;
    }

    default:
        
        log_error(logger, "Motivo de retorno desconocido para el pid %d", pcb->pid);
        break;
    }

}

void bloquear_proceso_en_interfaz(t_pcb* pcb, uint32_t tiempo, uint32_t tam, uint32_t dir, io_tipo tipo_buscado, t_log* logger){
    t_interfaz_io* interfaz = buscar_interfaz_por_tipo(tipo_buscado);

    if(interfaz == NULL){
        log_error(logger, "## Error: No hay ninguna interfaz de tipo %d conectada", tipo_buscado);
        return;
    }
    pthread_mutex_lock(&interfaz->mutex_cola);
    list_add(interfaz->procesos_bloqueados, pcb);
    pthread_mutex_unlock(&interfaz->mutex_cola);

    enviar_peticion_a_io_externo(interfaz, pcb->pid, tiempo, tam);

    return;
}

t_interfaz_io* buscar_interfaz_por_tipo(io_tipo tipo_buscado){

    pthread_mutex_lock(&mutex_lista_interfaces);
    bool _es_la_interfaz(void*p){
        t_interfaz_io* e = (t_interfaz_io*) p;
        return e->tipo == tipo_buscado;
    }

    t_interfaz_io* encontrado = list_find(lista_interfaces_conectadas, _es_la_interfaz);
    pthread_mutex_unlock(&mutex_lista_interfaces);

    return encontrado;

}

void enviar_peticion_a_io_externo(t_interfaz_io* interfaz, uint32_t pid, uint32_t tiempo, uint32_t tam){

    int socket_io = interfaz->socket;
    t_buffer* buffer;
    int offset = 0;
    
    if(interfaz->tipo == IO_STDOUT){
        
        //Se desarrollara despues cuando desarrollemos la comunicacion con la memoria
        buffer = buffer_create(sizeof(uint32_t) + tam);
        buffer_add_uint32(buffer, pid);
        
        
    }
    else{
        buffer = buffer_create(sizeof(uint32_t) * 2);
        buffer_add_uint32(buffer, pid);

        if(interfaz->tipo == IO_SLEEP){
            buffer_add_uint32(buffer, tiempo);
        }
        else{
            buffer_add_uint32(buffer, tam);
        }
        void* a_enviar = malloc((sizeof(uint32_t)*2) + buffer->size);

        memcpy(a_enviar + offset, &buffer->size, sizeof(uint32_t));
        offset += sizeof(uint32_t);
        memcpy(a_enviar + offset, buffer->stream, buffer->size);
        send(socket_io, a_enviar, sizeof(uint32_t)*2 + buffer->size, 0);
        
        free(a_enviar);
        
    }
    buffer_destroy(buffer);
    return;
}

void manejar_protocolo_mutex(t_pcb* pcb, op_code operacion, char* nombre, t_log* logger){

    t_kernel_mutex* mutex = buscar_mutex_por_nombre(nombre);
    if(operacion == OP_MUTEX_CREATE){

        if(mutex == NULL){
            t_kernel_mutex* nuevo_mutex = malloc(sizeof(t_kernel_mutex));
            nuevo_mutex->nombre = strdup(nombre);
            nuevo_mutex->tomado = 0;
            nuevo_mutex->duenio = NULL;
            nuevo_mutex->bloqueados = list_create();
            pthread_mutex_init(&nuevo_mutex->mutex_instancia, NULL);

            pthread_mutex_lock(&mutex_lista_global_mutex);
            list_add(lista_global_mutex, nuevo_mutex);
            pthread_mutex_unlock(&mutex_lista_global_mutex);

            log_info(logger, "## Mutex creado %s", nombre);

        }
        meter_en_ready(pcb, logger);
        return;
    }

    if(mutex == NULL){
        
        log_error(logger, "## Mutex %s no encontrado. Enviando PID %d a EXIT", nombre, pcb->pid);
        finalizar_proceso(pcb, "INVALID_RESOURCE", logger);
        return;
    }
    
    pthread_mutex_lock(&mutex->mutex_instancia);
    if(operacion == OP_MUTEX_LOCK){
        if(mutex->tomado == 0){
            mutex->tomado = 1;
            mutex->duenio = pcb;
            log_info(logger, "## (%d) Toma el mutex %s", pcb->pid, mutex->nombre);
            pcb->estado = READY;
            meter_en_ready(pcb, logger);
        }
        else{
            pcb->estado = BLOCK;
            list_add(mutex->bloqueados, pcb);
            log_info(logger, "## (%d) - Bloqueado por mutex %s", pcb->pid, mutex->nombre);
        }
    }
    else if(operacion == OP_MUTEX_UNLOCK){
        log_info(logger, "## (%d) Libera el Mutex %s", pcb->pid, mutex->nombre);

        if(!list_is_empty(mutex->bloqueados)){
            t_pcb* pcb_desbloqueado = list_remove(mutex->bloqueados, 0);
            mutex->duenio = pcb_desbloqueado;

            meter_en_ready(pcb_desbloqueado, logger);
            log_info(logger, "## (%d) Toma el mutex %s", pcb_desbloqueado->pid, mutex->nombre);
        }
        else{
            mutex->tomado = 0;
            mutex->duenio = NULL;
        }
        meter_en_ready(pcb, logger);
    }
    pthread_mutex_unlock(&mutex->mutex_instancia);

    return;
}

t_kernel_mutex* buscar_mutex_por_nombre(char* nombre_buscado){
    pthread_mutex_lock(&mutex_lista_global_mutex);

    bool _es_el_mutex(void* p){
        t_kernel_mutex* e = (t_kernel_mutex*)p;
        return strcmp(e->nombre, nombre_buscado) == 0;
    }
    t_kernel_mutex* encontrado = list_find(lista_global_mutex, _es_el_mutex);

    pthread_mutex_unlock(&mutex_lista_global_mutex);
    return encontrado;
}

char* estado_a_string(t_estado estado) {
    switch (estado) {
        case NEW: return "NEW";
        case READY: return "READY";
        case EXEC: return "EXEC";
        case BLOCK: return "BLOCK";
        case EXIT: return "EXIT";
        case SUSP_READY: return "SUSP_READY";
        case SUSP_BLOCK: return "SUSP_BLOCK";
        default: return "UNKNOWN";
    }
}

void meter_en_ready(t_pcb* pcb, t_log* logger){

    char* estado_anterior = estado_a_string(pcb->estado);
    pcb->estado = READY;
    log_info(logger, "## (%d) Pasa del estado %s al estado READY", pcb->pid, estado_anterior);

    pthread_mutex_lock(&mutex_READY);
    list_add(cola_READY, pcb);
    pthread_mutex_unlock(&mutex_READY);
    sem_post(&sem_procesos_ready);
    free(estado_anterior);
    
    return;
}

void finalizar_proceso(t_pcb* pcb, char* motivo, t_log* logger){
    pcb->estado = EXIT;

    log_info(logger, "## (%d) finalizó su ejecución con motivo de %s", pcb->pid, motivo);

    pthread_mutex_lock(&mutex_EXIT);
    list_add(cola_EXIT, pcb);
    pthread_mutex_unlock(&mutex_EXIT);
    sem_post(&sem_procesos_exit);
    return;

}