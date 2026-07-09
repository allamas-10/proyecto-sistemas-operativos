#include "control_sc.h"
t_list* cola_NEW;
t_list* cola_READY;
t_list* cola_EXIT;
t_list* lista_cpus;
t_list* lista_ejecuciones;
t_list* lista_interfaces_conectadas;
t_list* lista_global_mutex;
t_list* lista_colas_multinivel;
t_list* lista_susp_ready;
t_list* lista_espera_memoria;

pthread_mutex_t mutex_NEW;
pthread_mutex_t mutex_READY;
pthread_mutex_t mutex_EXIT;
pthread_mutex_t mutex_lista_cpus;
pthread_mutex_t mutex_ejecuciones;
pthread_mutex_t mutex_lista_interfaces;
pthread_mutex_t mutex_lista_global_mutex;
pthread_mutex_t mutex_socket_memoria;
pthread_mutex_t mutex_pid;
pthread_mutex_t mutex_lista_susp_ready;
pthread_mutex_t mutex_lista_espera_memoria;

sem_t sem_procesos_new;
sem_t sem_procesos_ready;
sem_t sem_cpus_libres;
sem_t sem_procesos_exit;
sem_t sem_cpus_desalojadas;

t_pcb* pcb_en_exe = NULL;
pthread_mutex_t mutex_EXEC;

uint32_t pid_global = 1;
int socket_memoria_global = -1;
char* algoritmo_global;
char* desalojo_habilitado;
bool compactacion_en_curso = false;
int tiempo_para_suspender;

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

void iniciar_estructuras(t_config* config_sc){

    if(strcmp(algoritmo_global, "CMN") == 0){
        lista_colas_multinivel = list_create();
        char** algoritmos_por_cola = config_get_array_value(config_sc, "QUEUES_ALGORITHMS");
        desalojo_habilitado = config_get_string_value(config_sc, "QUEUE_PREEMPTION");
        int i = 0;

        while(algoritmos_por_cola[i] != NULL){
            t_cola_ready* nueva_cola = malloc(sizeof(t_cola_ready));
            nueva_cola->nivel_prioridad = i;
            nueva_cola->algoritmo = strdup(algoritmos_por_cola[i]);
            nueva_cola->procesos = list_create();
            pthread_mutex_init(&nueva_cola->mutex_cola, NULL);

            list_add(lista_colas_multinivel, nueva_cola);
            i++;
        }
        string_array_destroy(algoritmos_por_cola);
    }
    else{
        cola_READY = list_create();
        pthread_mutex_init(&mutex_READY, NULL);
    }
    return;
}

t_pcb* crear_pcb(uint32_t pid, uint32_t prioridad, t_log* logger){

  t_pcb* pcb = malloc(sizeof(t_pcb));
  pcb->pid = pid;
  pcb->en_syscall_memoria = false;
  pcb->interrupcion_pendiente = false;
  pcb->interrupcion_enviada = false;
  pcb->prioridad_original = prioridad;
  pcb->prioridad_actual = prioridad;
  pcb->id_bloqueo_actual = 0;
  pcb->tiempo_en_susp_ready = 0;
  pcb->entra_en_memoria = false;
  pcb->estado = NEW;
  pcb->id_rafaga = 0;
  pcb->alloc_en_espera = false;
  sem_init(&pcb->sem_espera_memoria, 0, 0);
  pthread_mutex_init(&pcb->mutex_interrupcion, NULL);

  log_info(logger, "## (%d) Se crea el proceso - Estado: NEW", pcb->pid);
  return pcb;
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
    cola_EXIT = list_create();
    lista_cpus = list_create();
    lista_ejecuciones = list_create();
    lista_interfaces_conectadas = list_create();
    lista_global_mutex = list_create();
    lista_susp_ready = list_create();
    lista_espera_memoria = list_create();

    //Se inician los mutex
    pthread_mutex_init(&mutex_NEW, NULL);
    pthread_mutex_init(&mutex_EXIT, NULL);
    pthread_mutex_init(&mutex_EXEC, NULL);
    pthread_mutex_init(&mutex_lista_cpus, NULL);
    pthread_mutex_init(&mutex_ejecuciones, NULL);
    pthread_mutex_init(&mutex_lista_interfaces, NULL);
    pthread_mutex_init(&mutex_lista_global_mutex, NULL);
    pthread_mutex_init(&mutex_pid, NULL);
    pthread_mutex_init(&mutex_socket_memoria, NULL);
    pthread_mutex_init(&mutex_lista_susp_ready, NULL);
    pthread_mutex_init(&mutex_lista_espera_memoria, NULL);

    //Se inician los semaforos
    sem_init(&sem_procesos_new, 0, 0);
    sem_init(&sem_procesos_ready, 0, 0);
    sem_init(&sem_cpus_libres, 0, 0);
    sem_init(&sem_procesos_exit, 0, 0);
    sem_init(&sem_cpus_desalojadas, 0, 0);


    return;
}

void crear_proceso_inicial(char* path_inicial, int fd_kernelmemory, t_log* logger){

    t_pcb* pcb_inicial = crear_pcb(0, 0, logger);

    notificar_creacion_a_memoria(fd_kernelmemory, 0, path_inicial);

    pthread_mutex_lock(&mutex_NEW);
    list_add(cola_NEW, pcb_inicial);
    pthread_mutex_unlock(&mutex_NEW);

    // El sem_post de sem_procesos_new lo hace hilo_escucha_memoria al recibir
    // OP_NOTIF_CONTEXTO_CREADO: el proceso no puede pasar a READY (y ser
    // despachado a una CPU) antes de que su contexto exista en Kernel Memory.
    return;
}

void manejar_creacion_proceso_syscall(char* path, uint32_t prioridad, int socket_memory, t_log* logger){

    pthread_mutex_lock(&mutex_pid);
    uint32_t nuevo_pid = pid_global++;
    pthread_mutex_unlock(&mutex_pid);

    t_pcb* nuevo_pcb = crear_pcb(nuevo_pid, prioridad, logger);
    notificar_creacion_a_memoria(socket_memory, nuevo_pid, path);

    pthread_mutex_lock(&mutex_NEW);
    list_add(cola_NEW, nuevo_pcb);
    pthread_mutex_unlock(&mutex_NEW);

    // Ver crear_proceso_inicial: el post lo hace la confirmación de Kernel Memory.

    return;
}

void* hilo_finalizador(void* args){
    t_finalizador_args *fin_args = (t_finalizador_args *)args;
    if (fin_args == NULL) {
        return NULL;
    }
    int socket_memory = fin_args->socket_memory;
    t_log *logger = fin_args->logger;

    while(1){

        sem_wait(&sem_procesos_exit);

        pthread_mutex_lock(&mutex_EXIT);
        t_pcb* pcb = list_remove(cola_EXIT, 0);
        pthread_mutex_unlock(&mutex_EXIT);

        if (pcb == NULL) {
            if (logger != NULL) {
                log_error(logger, "hilo_finalizador: cola EXIT vacía tras sem_post");
            }
            continue;
        }

        op_code op = OP_FINALIZACION_PROCESO;

        t_buffer* buffer = buffer_create(sizeof(uint32_t));
        buffer_add_uint32(buffer, pcb->pid);

        if (logger != NULL) {
            log_info(logger, "## Enviando OP_FINALIZACION_PROCESO a Kernel Memory: pid=%u", pcb->pid);
        }

        pthread_mutex_lock(&mutex_socket_memoria);
        enviar_paquete(socket_memory, op, buffer);
        pthread_mutex_unlock(&mutex_socket_memoria);
        buffer_destroy(buffer);

        purgar_proceso_de_mutex(pcb, logger);
        purgar_proceso_de_io(pcb, logger);
        purgar_proceso_de_colas_estaticas(pcb, logger);

        sem_destroy(&pcb->sem_espera_memoria);
        pthread_mutex_destroy(&pcb->mutex_interrupcion);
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
        meter_en_ready(pcb, logger);
    }

    return NULL;
}

void* hilo_corto_plazo(void* args){

    corto_plazo_args* temp_args = (corto_plazo_args*) args;
    
    int valor_quantum = 0;

    if(strcmp(algoritmo_global, "RR") == 0 || strcmp(algoritmo_global, "CMN") == 0){
        valor_quantum = config_get_int_value(temp_args->config_sc, "RR_QUANTUM");
    }

    while(1){
    
        sem_wait(&sem_procesos_ready);

        sem_wait(&sem_cpus_libres);

        while(compactacion_en_curso){
            usleep(1000);
        }

        t_pcb* pcb_a_ejecutar = planificar_segun_algoritmo(algoritmo_global);

        pcb_a_ejecutar->estado = EXEC;
        pcb_a_ejecutar->id_rafaga++;
        pthread_mutex_lock(&pcb_a_ejecutar->mutex_interrupcion);
        pcb_a_ejecutar->interrupcion_enviada = false;
        pthread_mutex_unlock(&pcb_a_ejecutar->mutex_interrupcion);

        t_cpu* cpu_libre = obtener_cpu_libre();
        registrar_ejecucion(cpu_libre, pcb_a_ejecutar);
        log_info(temp_args->log_sc, "## (%d) Pasa del estado READY al estado EXEC", pcb_a_ejecutar->pid);
        
        
        t_buffer* buffer = buffer_create(sizeof(uint32_t));
        buffer_add_uint32(buffer, pcb_a_ejecutar->pid);
        enviar_paquete(cpu_libre->socket, OP_PROCESO, buffer);
        buffer_destroy(buffer);


        bool necesita_quantum = false;

        if(strcmp(algoritmo_global, "RR") == 0){
            necesita_quantum = true;
        }
        else if(strcmp(algoritmo_global, "CMN") == 0){
            t_cola_ready* cola_del_proceso = list_get(lista_colas_multinivel, pcb_a_ejecutar->prioridad_actual);

            if(strcmp(cola_del_proceso->algoritmo, "RR") == 0){
                necesita_quantum = true;
            }
        }

        if(necesita_quantum){
            iniciar_hilo_quantum(pcb_a_ejecutar, cpu_libre->socket, valor_quantum, temp_args->log_sc, pcb_a_ejecutar->id_rafaga);
        }
    }

    return NULL;
}

t_pcb* planificar_segun_algoritmo(char* algoritmo){

    if(strcmp(algoritmo_global, "CMN") == 0){
        for(int i=0; i < list_size(lista_colas_multinivel); i++){

            t_cola_ready* cola_actual = list_get(lista_colas_multinivel, i);
            pthread_mutex_lock(&cola_actual->mutex_cola);
            if(!list_is_empty(cola_actual->procesos)){
                t_pcb* pcb_elegido = list_remove(cola_actual->procesos, 0);
                pthread_mutex_unlock(&cola_actual->mutex_cola);
                return pcb_elegido;
            }
            pthread_mutex_unlock(&cola_actual->mutex_cola);
        }
        return NULL;
    }
    else{

        pthread_mutex_lock(&mutex_READY);
        //Como ahora desarrollamos fifo y RR se saca al ultimo de la cola
        t_pcb* pcb = list_remove(cola_READY, 0);
        pthread_mutex_unlock(&mutex_READY);
        return pcb;
    }

}

void* hilo_timer_quantum(void* args){

    t_args_quantum* temp_args = (t_args_quantum*) args;
    int socket_cpu = temp_args->fd_cpu;
    uint32_t pid_objetivo = temp_args->pid_a_monitorear;
    int valor_quantum = temp_args->valor_quantum;

    usleep(valor_quantum * 1000);

    t_pcb* pcb_actual = obtener_pcb_ejecucion(socket_cpu);

    if(existe_en_lista(socket_cpu, pid_objetivo) && pcb_actual != NULL && pcb_actual->id_rafaga == temp_args->id_rafaga){

        log_info((t_log*)temp_args->log_sc, "## (%d) - Desalojado por fin de quantum", pid_objetivo);
        disparar_interrupcion(socket_cpu, pcb_actual, (t_log*)temp_args->log_sc);
    }

    free(temp_args);
    return NULL;
}

t_cpu* obtener_cpu_libre(){

    pthread_mutex_lock(&mutex_lista_cpus);
    t_cpu* p = list_remove(lista_cpus, 0);
    pthread_mutex_unlock(&mutex_lista_cpus);

    return (t_cpu*)p;
}

void iniciar_hilo_quantum(t_pcb* pcb, int socket_actual, int valor_quantum, t_log* log_sc, uint32_t id_rafaga){
    pthread_t thread_quantum;

    t_args_quantum* args = malloc(sizeof(t_args_quantum));
    args->fd_cpu = socket_actual;
    args->pid_a_monitorear = pcb->pid;
    args->valor_quantum = valor_quantum;
    args->log_sc = log_sc;
    args->id_rafaga = id_rafaga;

    pthread_create(&thread_quantum, NULL, hilo_timer_quantum, args);
    pthread_detach(thread_quantum);
    return;
}

void registrar_ejecucion(t_cpu* cpu, t_pcb* pcb){

    t_ejecucion* ejec = malloc(sizeof(t_ejecucion));
    ejec->socket_cpu = cpu->socket;
    ejec->cpu_id = cpu->id;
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

void manejar_retorno_proceso(t_pcb* pcb, op_code motivo, t_log* logger, t_buffer* buffer, int socket_memory){
    switch (motivo)
    {
    case OP_PROCESO_EXIT:
        log_info(logger, "## (%d) - Solicitó syscall: EXIT", pcb->pid);
        buffer_destroy(buffer);
        pcb->estado = EXIT;

        /* Loguear ANTES de publicar el pcb en cola_EXIT: apenas se hace el
         * sem_post, hilo_finalizador puede destruir el pcb y leer pcb->pid
         * acá sería use-after-free (se vio pid basura en la prueba PHP). */
        log_info(logger, "## (%d) finalizó su ejecución con motivo de SUCCESS", pcb->pid);

        pthread_mutex_lock(&mutex_EXIT);
        list_add(cola_EXIT, pcb);
        pthread_mutex_unlock(&mutex_EXIT);
        sem_post(&sem_procesos_exit);
        break;
    
    case OP_PROCESO_INTERRUPTED:
        buffer_destroy(buffer);
        if(compactacion_en_curso){
            sem_post(&sem_cpus_desalojadas);
            pcb->estado = READY;
            log_info(logger, "## (%d) Pasa del estado EXEC al estado READY", pcb->pid);

            if(strcmp(algoritmo_global, "CMN") == 0){
                t_cola_ready* cola_destino = list_get(lista_colas_multinivel, pcb->prioridad_actual);
                pthread_mutex_lock(&cola_destino->mutex_cola);
                list_add_in_index(cola_destino->procesos, 0, pcb);
                pthread_mutex_unlock(&cola_destino->mutex_cola);
                log_info(logger, "## (%d) Pasa a READY en la cola %d", pcb->pid, cola_destino->nivel_prioridad);
            }
            else{
                pthread_mutex_lock(&mutex_READY);
                list_add_in_index(cola_READY, 0, pcb);
                pthread_mutex_unlock(&mutex_READY);
            }
            sem_post(&sem_procesos_ready);
        }
        else{
            meter_en_ready(pcb, logger);
        }
        break;
    case OP_SLEEP:
    case OP_STDIN:
    case OP_STDOUT:
    {
        pcb->estado = BLOCK;
        pcb->id_bloqueo_actual++;

        //Desarrollar la funcion
        log_info(logger, "## (%d) Pasa del estado EXEC al estado BLOCK", pcb->pid);
        if(motivo == OP_SLEEP){
            log_info(logger, "## (%d) - Solicitó syscall: SLEEP", pcb->pid);
            uint32_t tiempo = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, tiempo, 0, 0, IO_SLEEP, logger, socket_memory);

        }
        else if(motivo == OP_STDIN){
            log_info(logger, "## (%d) - Solicitó syscall: STDIN", pcb->pid);
            // La CPU serializa (direccion, tamaño) — mismo orden que STDOUT.
            uint32_t dir = buffer_read_uint32(buffer);
            uint32_t tam = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, 0, tam, dir, IO_STDIN, logger, socket_memory);
        }
        else{
            log_info(logger, "## (%d) - Solicitó syscall: STDOUT", pcb->pid);
            uint32_t dir = buffer_read_uint32(buffer);
            uint32_t tam = buffer_read_uint32(buffer);
            bloquear_proceso_en_interfaz(pcb, 0, tam, dir, IO_STDOUT, logger, socket_memory);
        }
        
        buffer_destroy(buffer);

        break;
    }
    default:
        
        log_error(logger, "Motivo de retorno desconocido para el pid %d", pcb->pid);
        break;
    }

}

static const char *nombre_tipo_io(io_tipo tipo) {
    switch (tipo) {
    case IO_SLEEP:  return "SLEEP";
    case IO_STDIN:  return "STDIN";
    case IO_STDOUT: return "STDOUT";
    default:        return "DESCONOCIDO";
    }
}

void bloquear_proceso_en_interfaz(t_pcb* pcb, uint32_t tiempo, uint32_t tam, uint32_t dir, io_tipo tipo_buscado, t_log* logger, int socket_memory){
    t_interfaz_io* interfaz = buscar_interfaz_por_tipo(tipo_buscado);

    if(interfaz == NULL){
        log_error(logger,
                  "## Error: No hay interfaz IO de tipo %s (%d) conectada (pid=%u). "
                  "Iniciá el módulo: ./bin/io io.config %s",
                  nombre_tipo_io(tipo_buscado), (int)tipo_buscado, pcb->pid,
                  nombre_tipo_io(tipo_buscado));
        return;
    }

    t_peticion_io* nueva_peticion = malloc(sizeof(t_peticion_io));
    nueva_peticion->pcb = pcb;
    nueva_peticion->tam = tam;
    nueva_peticion->tiempo = tiempo;
    nueva_peticion->dir = dir;

    t_args_suspension* args_susp = malloc(sizeof(t_args_suspension));
    args_susp->pcb = pcb;
    args_susp->id_bloqueo = pcb->id_bloqueo_actual;
    args_susp->socket_memory = socket_memory;
    args_susp->logger = logger;

    pthread_t thread_susp;
    pthread_create(&thread_susp, NULL, hilo_cronometro_suspension, args_susp);
    pthread_detach(thread_susp);

    pthread_mutex_lock(&interfaz->mutex_cola);
    list_add(interfaz->procesos_bloqueados, nueva_peticion);
    int cantidad_esperando = list_size(interfaz->procesos_bloqueados);
    pthread_mutex_unlock(&interfaz->mutex_cola);

    if(cantidad_esperando == 1){
        enviar_peticion_a_io_externo(interfaz, nueva_peticion, socket_memory);
    }
    
    return;
}

t_interfaz_io* buscar_interfaz_por_tipo(io_tipo tipo_buscado){

    pthread_mutex_lock(&mutex_lista_interfaces);
    t_interfaz_io* mejor_interfaz = NULL;
    int menor_cantidad_bloqueados = -1;

    for(int i = 0; i < list_size(lista_interfaces_conectadas); i++){
        t_interfaz_io* interfaz_actual = list_get(lista_interfaces_conectadas, i);

        if(interfaz_actual->tipo == tipo_buscado){
            pthread_mutex_lock(&interfaz_actual->mutex_cola);
            int en_espera = list_size(interfaz_actual->procesos_bloqueados);
            pthread_mutex_unlock(&interfaz_actual->mutex_cola);

            if(mejor_interfaz == NULL || en_espera < menor_cantidad_bloqueados){
                mejor_interfaz = interfaz_actual;
                menor_cantidad_bloqueados = en_espera;
            }
        }
    }

    
    pthread_mutex_unlock(&mutex_lista_interfaces);

    return mejor_interfaz;

}

void enviar_peticion_a_io_externo(t_interfaz_io* interfaz, t_peticion_io* peticion, int socket_memory){

    int socket_io = interfaz->socket;
    t_buffer* buffer;
    
    if(interfaz->tipo == IO_STDIN){
        
        buffer = buffer_create(sizeof(uint32_t) * 2);
        buffer_add_uint32(buffer, peticion->pcb->pid);
        buffer_add_uint32(buffer, peticion->tam);

        enviar_paquete(socket_io, 0, buffer);
        buffer_destroy(buffer);
        
    }
    else if(interfaz->tipo == IO_STDOUT){

        pedir_lectura_a_memoria(socket_memory, peticion->pcb->pid, peticion->dir, peticion->tam);
        sem_wait(&interfaz->sem_espera_memoria);

        char* texto_leido = interfaz->dato_compartido;
        buffer = buffer_create(sizeof(uint32_t) * 2 + peticion->tam);
        buffer_add_uint32(buffer, peticion->pcb->pid);
        buffer_add_uint32(buffer, peticion->tam);

        buffer_add(buffer, texto_leido, peticion->tam);

        enviar_paquete(interfaz->socket, 0, buffer);
        free(texto_leido);
        buffer_destroy(buffer);

    }
    else if(interfaz->tipo == IO_SLEEP){
        buffer = buffer_create(sizeof(uint32_t) * 2);
        buffer_add_uint32(buffer, peticion->pcb->pid);
        buffer_add_uint32(buffer, peticion->tiempo);

        enviar_paquete(socket_io, 0, buffer);
        buffer_destroy(buffer);   
    }
    return;
}

void manejar_protocolo_mutex(t_pcb* pcb, op_code operacion, char* nombre, int socket_memory, t_log* logger){

    t_kernel_mutex* mutex = buscar_mutex_por_nombre(nombre);

    if(operacion == OP_MUTEX_CREATE){
        log_info(logger, "## (%d) - Solicitó syscall: MUTEX_CREATE", pcb->pid);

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
        log_info(logger, "## (%d) - Solicitó syscall: MUTEX_LOCK", pcb->pid);
        if(mutex->tomado == 0){
            mutex->tomado = 1;
            mutex->duenio = pcb;
            log_info(logger, "## (%d) Toma el Mutex %s", pcb->pid, mutex->nombre);
            meter_en_ready(pcb, logger);
        }
        else{
            pcb->estado = BLOCK;
            pcb->id_bloqueo_actual++;
            
            t_args_suspension* args_susp = malloc(sizeof(t_args_suspension));
            args_susp->pcb = pcb;
            args_susp->id_bloqueo = pcb->id_bloqueo_actual;
            args_susp->logger = logger;
            args_susp->socket_memory = socket_memory;

            pthread_t thread_susp;
            pthread_create(&thread_susp, NULL, hilo_cronometro_suspension, args_susp);
            pthread_detach(thread_susp);

            list_add(mutex->bloqueados, pcb);
            log_info(logger, "## (%d) - Bloqueado por mutex %s", pcb->pid, mutex->nombre);

            if(pcb->prioridad_actual < mutex->duenio->prioridad_actual){
                int prioridad_anterior = mutex->duenio->prioridad_actual;
                mutex->duenio->prioridad_actual = pcb->prioridad_actual;

                log_info(logger, "## %d Cambio de prioridad: %d - %d", mutex->duenio->pid, prioridad_anterior, mutex->duenio->prioridad_actual);
                if(strcmp(algoritmo_global, "CMN") == 0){
                    actualizar_en_colas_ready(mutex->duenio);
                }
            }
        }
    }
    else if(operacion == OP_MUTEX_UNLOCK){
        log_info(logger, "## (%d) - Solicitó syscall: MUTEX_UNLOCK", pcb->pid);
        log_info(logger, "## (%d) Libera el Mutex %s", pcb->pid, mutex->nombre);

        if(pcb->prioridad_actual != pcb->prioridad_original){
            int prioridad_anterior = pcb->prioridad_actual;
            pcb->prioridad_actual = pcb->prioridad_original;

            log_info(logger, "## %d Cambio de prioridad: %d - %d", pcb->pid, prioridad_anterior, pcb->prioridad_actual);

            if(strcmp(algoritmo_global, "CMN") == 0){
                actualizar_en_colas_ready(mutex->duenio);
            }
        }

        if(!list_is_empty(mutex->bloqueados)){
            t_pcb* pcb_desbloqueado = list_remove(mutex->bloqueados, 0);
            mutex->duenio = pcb_desbloqueado;

            despertar_proceso(pcb_desbloqueado, logger);
            log_info(logger, "## (%d) Toma el Mutex %s", pcb_desbloqueado->pid, mutex->nombre);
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

    if(strcmp(algoritmo_global, "CMN") == 0){
        t_cola_ready* cola_destino = list_get(lista_colas_multinivel, pcb->prioridad_actual);

        pthread_mutex_lock(&cola_destino->mutex_cola);
        list_add(cola_destino->procesos, pcb);
        pthread_mutex_unlock(&cola_destino->mutex_cola);
        log_info(logger, "## %d Pasa a READY en la cola %d", pcb->pid, cola_destino->nivel_prioridad);
    }
    else{

        pthread_mutex_lock(&mutex_READY);
        list_add(cola_READY, pcb);
        pthread_mutex_unlock(&mutex_READY);
        
    }
    sem_post(&sem_procesos_ready);

    if(strcmp(algoritmo_global, "CMN") == 0 && strcmp(desalojo_habilitado, "TRUE") == 0){
        
        pthread_mutex_lock(&mutex_lista_cpus);
        int total_cpus = list_size(lista_cpus);
        pthread_mutex_unlock(&mutex_lista_cpus);

        pthread_mutex_lock(&mutex_ejecuciones);
        int cpus_ocupadas = list_size(lista_ejecuciones);
        pthread_mutex_unlock(&mutex_ejecuciones);

        if(cpus_ocupadas >= total_cpus){
            int socket_elegido_para_desalojar = -1;
            t_pcb* pcb_peor_prioridad = NULL;

            pthread_mutex_lock(&mutex_ejecuciones);

            for(int i = 0; i < cpus_ocupadas; i++){
                t_ejecucion* exec_actual = list_get(lista_ejecuciones, i);
                t_pcb* pcb_en_exec = exec_actual->pcb;

                if(pcb_en_exec != NULL){
                    if(pcb->prioridad_actual < pcb_en_exec->prioridad_actual){
                        if(pcb_peor_prioridad == NULL || pcb_en_exec->prioridad_actual > pcb_peor_prioridad->prioridad_actual){
                            pcb_peor_prioridad = pcb_en_exec;
                            socket_elegido_para_desalojar = exec_actual->socket_cpu;
                        }
                    }
                }
            }
            pthread_mutex_unlock(&mutex_ejecuciones);

            if(pcb_peor_prioridad != NULL && socket_elegido_para_desalojar != -1){
                log_info(logger, "## (%d) Prioridad: %d - Desalojado por cola más prioritaria por el proceso %d con prioridad %d", pcb_peor_prioridad->pid, pcb_peor_prioridad->prioridad_actual, pcb->pid, pcb->prioridad_actual);
                disparar_interrupcion(socket_elegido_para_desalojar, pcb_peor_prioridad, logger);
            }
        }
    }
    
    return;
}

void actualizar_en_colas_ready(t_pcb* pcb){
    bool lo_encontramos = false;

    for(int i = 0; i < list_size(lista_colas_multinivel); i++){
        t_cola_ready* cola_actual = list_get(lista_colas_multinivel, i);
        pthread_mutex_lock(&cola_actual->mutex_cola);

        for(int j = 0; j < list_size(cola_actual->procesos); j++){
            t_pcb* pcb_en_cola = list_get(cola_actual->procesos, j);

            if(pcb->pid == pcb_en_cola->pid){
                list_remove(cola_actual->procesos, j);
                lo_encontramos = true;
                pthread_mutex_unlock(&cola_actual->mutex_cola);
                break;
            }
        }

        if(lo_encontramos){
            break;
        }
        else{
            pthread_mutex_unlock(&cola_actual->mutex_cola);
        }
    }
    if(lo_encontramos){
        t_cola_ready* cola_nueva = list_get(lista_colas_multinivel, pcb->prioridad_actual);
        pthread_mutex_lock(&cola_nueva->mutex_cola);
        list_add(cola_nueva->procesos, pcb);
        pthread_mutex_unlock(&cola_nueva->mutex_cola);
    }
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

// Junta en 'out' una copia de los punteros a pcb contenidos en 'lista' (protegida por 'mutex').
static void bsod_recolectar_pcbs(t_list* lista, pthread_mutex_t* mutex, t_list* out){
    if(lista == NULL) return;
    pthread_mutex_lock(mutex);
    t_list* copia = list_duplicate(lista);
    pthread_mutex_unlock(mutex);

    for(int i = 0; i < list_size(copia); i++){
        list_add(out, list_get(copia, i));
    }
    list_destroy(copia);
}

// Ante la corrupción de memoria (desconexión de un Memory Stick), el enunciado exige
// finalizar TODOS los Procesos del sistema (estén en el estado que estén) antes de
// terminar el Kernel Scheduler con motivo de Blue Screen of Death (BSOD).
void manejar_bsod(t_log* logger){
    t_list* candidatos = list_create();

    bsod_recolectar_pcbs(cola_NEW, &mutex_NEW, candidatos);
    bsod_recolectar_pcbs(cola_READY, &mutex_READY, candidatos);

    if(lista_colas_multinivel != NULL){
        for(int i = 0; i < list_size(lista_colas_multinivel); i++){
            t_cola_ready* cola = list_get(lista_colas_multinivel, i);
            bsod_recolectar_pcbs(cola->procesos, &cola->mutex_cola, candidatos);
        }
    }

    pthread_mutex_lock(&mutex_ejecuciones);
    t_list* copia_exec = list_duplicate(lista_ejecuciones);
    pthread_mutex_unlock(&mutex_ejecuciones);
    for(int i = 0; i < list_size(copia_exec); i++){
        t_ejecucion* exec = list_get(copia_exec, i);
        if(exec->pcb != NULL) list_add(candidatos, exec->pcb);
    }
    list_destroy(copia_exec);

    pthread_mutex_lock(&mutex_lista_global_mutex);
    t_list* copia_mutex = list_duplicate(lista_global_mutex);
    pthread_mutex_unlock(&mutex_lista_global_mutex);
    for(int i = 0; i < list_size(copia_mutex); i++){
        t_kernel_mutex* m = list_get(copia_mutex, i);
        bsod_recolectar_pcbs(m->bloqueados, &m->mutex_instancia, candidatos);
    }
    list_destroy(copia_mutex);

    // Incluye tanto BLOCK como SUSP_BLOCK: al suspenderse, el proceso sigue en esta cola.
    pthread_mutex_lock(&mutex_lista_interfaces);
    t_list* copia_if = list_duplicate(lista_interfaces_conectadas);
    pthread_mutex_unlock(&mutex_lista_interfaces);
    for(int i = 0; i < list_size(copia_if); i++){
        t_interfaz_io* interfaz = list_get(copia_if, i);
        t_list* peticiones = list_create();
        bsod_recolectar_pcbs(interfaz->procesos_bloqueados, &interfaz->mutex_cola, peticiones);
        for(int j = 0; j < list_size(peticiones); j++){
            t_peticion_io* p = list_get(peticiones, j);
            if(p->pcb != NULL) list_add(candidatos, p->pcb);
        }
        list_destroy(peticiones);
    }
    list_destroy(copia_if);

    bsod_recolectar_pcbs(lista_susp_ready, &mutex_lista_susp_ready, candidatos);

    // Deduplicar por PID (un mismo pcb puede haber sido visto en más de un lugar
    // por una carrera benigna entre la recolección y una transición de estado) y finalizar.
    t_list* ya_finalizados = list_create();
    for(int i = 0; i < list_size(candidatos); i++){
        t_pcb* pcb = list_get(candidatos, i);
        if(pcb == NULL || pcb->estado == EXIT) continue;

        uint32_t pid_buscado = pcb->pid;
        bool _mismo_pid(void* p){ return ((t_pcb*)p)->pid == pid_buscado; }
        if(list_any_satisfy(ya_finalizados, _mismo_pid)) continue;

        list_add(ya_finalizados, pcb);
        finalizar_proceso(pcb, "BSOD", logger);
    }
    list_destroy(ya_finalizados);
    list_destroy(candidatos);
}

void disparar_interrupcion(int socket_cpu, t_pcb* pcb_victima, t_log* logger){

    pthread_mutex_lock(&pcb_victima->mutex_interrupcion);

    if(pcb_victima->interrupcion_enviada){
        log_warning(logger, "DEBUG - Se intentó mandar doble interrupcion al pid %d", pcb_victima->pid);
        pthread_mutex_unlock(&pcb_victima->mutex_interrupcion);
        return;
    }
    if(pcb_victima->en_syscall_memoria){
        pcb_victima->interrupcion_pendiente = true;
        log_info(logger, "## (%d) no se puede interrumpir por tener syscall de memoria - interrupcion pendiente", pcb_victima->pid);
    }
    else{
        op_code interrupcion = OP_INTERRUPT;
        send(socket_cpu, &interrupcion, sizeof(op_code), 0);
        pcb_victima->interrupcion_enviada = true;
    }
    pthread_mutex_unlock(&pcb_victima->mutex_interrupcion);
    return;
}

void* hilo_cronometro_suspension(void* args){
    t_args_suspension* t_args = (t_args_suspension*) args;
    t_pcb* pcb = t_args->pcb;

    usleep(tiempo_para_suspender * 1000);

    if(pcb->estado == BLOCK && pcb->id_bloqueo_actual == t_args->id_bloqueo){
        char* estado_anterior = estado_a_string(pcb->estado);
        pcb->estado = SUSP_BLOCK;
        log_info(t_args->logger, "## (%d) Pasa del estado %s al estado SUSP_BLOCK", pcb->pid, estado_anterior);

        t_buffer* buffer_suspension = buffer_create(sizeof(uint32_t));
        buffer_add_uint32(buffer_suspension, pcb->pid);
        pthread_mutex_lock(&mutex_socket_memoria);
        enviar_paquete(t_args->socket_memory, OP_SUSPENDER_PROCESO, buffer_suspension);
        pthread_mutex_unlock(&mutex_socket_memoria);
        buffer_destroy(buffer_suspension);
    }

    free(t_args);
    return NULL;
}

void despertar_proceso(t_pcb* pcb, t_log* logger){

    if(pcb->estado == SUSP_BLOCK){
        log_info(logger, "## (%d) Pasa del estado SUSP_BLOCK al estado SUSP_READY", pcb->pid);

        pcb->estado = SUSP_READY;
        pcb->tiempo_en_susp_ready = time(NULL);

        pthread_mutex_lock(&mutex_lista_susp_ready);
        list_add(lista_susp_ready, pcb);
        pthread_mutex_unlock(&mutex_lista_susp_ready);

        // Puede haber memoria libre disponible desde antes de que este proceso
        // llegara a SUSP_READY: sin este intento quedaría suspendido hasta que
        // OTRO evento libere memoria (que podría no ocurrir nunca).
        if(socket_memoria_global >= 0){
            lanzar_des_suspension_async(socket_memoria_global, logger);
        }
    }
    else if(pcb->estado == BLOCK){
        meter_en_ready(pcb, logger);
    }
}

bool ordenar_suspendidos_por_prioridad_y_tiempo(void* a, void* b){
    t_pcb* p1 = (t_pcb*) a;
    t_pcb* p2 = (t_pcb*) b;

    if(p1->prioridad_actual != p2->prioridad_actual){
        return p1->prioridad_actual < p2->prioridad_actual;
    }

    return p1->tiempo_en_susp_ready < p2->tiempo_en_susp_ready;
}

/*
 * La des-suspensión consulta espacio a Kernel Memory y espera su respuesta,
 * que llega por hilo_escucha_memoria. Por eso NO puede ejecutarse inline en
 * ese mismo hilo (se bloquearía esperándose a sí mismo): se corre en un hilo
 * aparte, serializado con un mutex para evitar des-suspensiones concurrentes.
 */
typedef struct {
    int socket_memory;
    t_log* logger;
} t_args_dessuspension;

static pthread_mutex_t mutex_dessuspension = PTHREAD_MUTEX_INITIALIZER;

static void* hilo_des_suspension(void* args){
    t_args_dessuspension* a = (t_args_dessuspension*) args;
    pthread_mutex_lock(&mutex_dessuspension);
    intentar_des_suspender_procesos(a->socket_memory, a->logger);
    pthread_mutex_unlock(&mutex_dessuspension);
    free(a);
    return NULL;
}

void lanzar_des_suspension_async(int socket_memory, t_log* logger){
    t_args_dessuspension* a = malloc(sizeof(t_args_dessuspension));
    a->socket_memory = socket_memory;
    a->logger = logger;
    pthread_t th;
    pthread_create(&th, NULL, hilo_des_suspension, a);
    pthread_detach(th);
}

void intentar_des_suspender_procesos(int socket_memory, t_log* logger){
    pthread_mutex_lock(&mutex_lista_susp_ready);

    if(list_is_empty(lista_susp_ready)){
        pthread_mutex_unlock(&mutex_lista_susp_ready);
        return;
    }

    list_sort(lista_susp_ready, ordenar_suspendidos_por_prioridad_y_tiempo);
    t_list* copia_candidatos = list_duplicate(lista_susp_ready);
    pthread_mutex_unlock(&mutex_lista_susp_ready);

    for(int i = 0; i < list_size(copia_candidatos); i++){
        t_pcb* pcb_candidato = list_get(copia_candidatos, i);

        bool hay_espacio_sin_compactar = consultar_espacio_a_memoria(socket_memory, pcb_candidato);

        if(hay_espacio_sin_compactar){

            t_buffer* buffer_des_susp = buffer_create(sizeof(uint32_t));
            buffer_add_uint32(buffer_des_susp, pcb_candidato->pid);

            pthread_mutex_lock(&mutex_socket_memoria);
            enviar_paquete(socket_memory, OP_DES_SUSPENDER_PROCESO, buffer_des_susp);
            pthread_mutex_unlock(&mutex_socket_memoria);

            buffer_destroy(buffer_des_susp);

            // Esperar la confirmación de Kernel Memory: entre el check de espacio
            // y la des-suspensión, otro pedido (p.ej. un MEM_ALLOC en espera) pudo
            // ocupar el hueco. El pcb sigue en lista_susp_ready hasta confirmar,
            // que es donde el handler de la respuesta lo busca para despertarnos.
            sem_wait(&pcb_candidato->sem_espera_memoria);

            if(!pcb_candidato->entra_en_memoria){
                log_warning(logger, "Des-suspensión de %d falló (hueco ocupado); sigue suspendido",
                            pcb_candidato->pid);
                continue;
            }

            pthread_mutex_lock(&mutex_lista_susp_ready);
            list_remove_element(lista_susp_ready, pcb_candidato);
            pthread_mutex_unlock(&mutex_lista_susp_ready);

            meter_en_ready(pcb_candidato, logger);
        }
    }
    list_destroy(copia_candidatos);
    return;
}

void purgar_proceso_de_mutex(t_pcb* pcb_a_morir, t_log* logger){
    pthread_mutex_lock(&mutex_lista_global_mutex);

    for(int i = 0; i < list_size(lista_global_mutex); i++){
        t_kernel_mutex* mutex = list_get(lista_global_mutex, i);

        pthread_mutex_lock(&mutex->mutex_instancia);
        if(mutex->tomado == 1 && mutex->duenio != NULL && mutex->duenio->pid == pcb_a_morir->pid){
            log_warning(logger, "## Liberando mutex %s que está en uso por el proceso %d (finalizado)", mutex->nombre, pcb_a_morir->pid);

            if(!list_is_empty(mutex->bloqueados)){
                t_pcb* pcb_desbloqueado = list_remove(mutex->bloqueados, 0);
                mutex->duenio = pcb_desbloqueado;

                log_info(logger, "## (%d) Toma el Mutex %s", pcb_desbloqueado->pid, mutex->nombre);
                pcb_desbloqueado->estado = READY;
                meter_en_ready(pcb_desbloqueado, logger);
            }
            else{
                mutex->tomado = 0;
                mutex->duenio = NULL;
            }
        }
        else{
            for(int j = 0; j < list_size(mutex->bloqueados); j++){
                t_pcb* pcb_desbloqueado = list_get(mutex->bloqueados, j);

                if(pcb_desbloqueado->pid == pcb_a_morir->pid){
                    list_remove(mutex->bloqueados, j);
                    log_info(logger, "## Proceso %d removido de la cola de espera del Mutex %s por la finalización", pcb_a_morir->pid, mutex->nombre);
                    break;
                }
            }
        }
        pthread_mutex_unlock(&mutex->mutex_instancia);
    }
    pthread_mutex_unlock(&mutex_lista_global_mutex);

    return;
}

void purgar_proceso_de_io(t_pcb* pcb_a_morir, t_log* logger){
    pthread_mutex_lock(&mutex_lista_interfaces);

    for(int i = 0; i < list_size(lista_interfaces_conectadas); i++){
        t_interfaz_io* interfaz = list_get(lista_interfaces_conectadas, i);

        pthread_mutex_lock(&interfaz->mutex_cola);

        for(int j = 0; j < list_size(interfaz->procesos_bloqueados); j++){
            t_peticion_io* peticion = list_get(interfaz->procesos_bloqueados, j);
            if(peticion->pcb->pid == pcb_a_morir->pid){
                list_remove(interfaz->procesos_bloqueados, j);
                log_info(logger, "## Proceso %d removido de la cola de espera de IO (Tipo %d) por finalizacion", pcb_a_morir->pid, interfaz->tipo);
                free(peticion);
                break;
            }
        }
        pthread_mutex_unlock(&interfaz->mutex_cola);
    }
    pthread_mutex_unlock(&mutex_lista_interfaces);
    return;
}

void purgar_proceso_de_colas_estaticas(t_pcb* pcb_a_morir, t_log* logger){
    pthread_mutex_lock(&mutex_lista_espera_memoria);
    for(int i = 0; i < list_size(lista_espera_memoria); i++){
        t_pcb* pcb = list_get(lista_espera_memoria, i);
        if(pcb->pid == pcb_a_morir->pid){
            list_remove(lista_espera_memoria, i);
            log_info(logger, "## Proceso %d removido de la espera de memoria por finalización", pcb_a_morir->pid);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_lista_espera_memoria);

    pthread_mutex_lock(&mutex_lista_susp_ready);
    for(int i = 0; i < list_size(lista_susp_ready); i++){
        t_pcb* pcb = list_get(lista_susp_ready, i);
        if(pcb->pid == pcb_a_morir->pid){
            list_remove(lista_susp_ready, i);
            log_info(logger, "## Proceso %d removido de SUSP_READY por finalización", pcb_a_morir->pid);
            break;
        }
    }
    pthread_mutex_unlock(&mutex_lista_susp_ready);

    if(strcmp(algoritmo_global, "CMN") == 0){
        int nivel = pcb_a_morir->prioridad_actual;

        if(nivel >= 0 && nivel < list_size(lista_colas_multinivel)){
            t_cola_ready* cola_actual = list_get(lista_colas_multinivel, nivel);

            pthread_mutex_lock(&cola_actual->mutex_cola);

            for(int j = 0; j < list_size(cola_actual->procesos); j++){
                t_pcb* pcb = list_get(cola_actual->procesos, j);

                if(pcb->pid == pcb_a_morir->pid){
                    list_remove(cola_actual->procesos, j);
                    log_info(logger, "## Proceso %d removido de la cola ready (Nivel %d) por finalización", pcb_a_morir->pid, nivel);
                    break;
                }
            }
            pthread_mutex_unlock(&cola_actual->mutex_cola);
        }
    }
    else{
        pthread_mutex_lock(&mutex_READY);

        for(int i = 0; i < list_size(cola_READY); i++){
            t_pcb* pcb = list_get(cola_READY, i);

            if(pcb->pid == pcb_a_morir->pid){
                list_remove(cola_READY, i);
                log_info(logger, "## Proceso %d removido de la cola READY simple por finalización", pcb_a_morir->pid);
                break;
            }
        }
        pthread_mutex_unlock(&mutex_READY);
    }
    return;
}