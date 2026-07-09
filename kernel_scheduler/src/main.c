#include <control_sc/control_sc.h>
#include <servidor/servidor.h>
#include <utils/hello.h>


int main(int argc, char* argv[]) {
    saludar("kernel_scheduler");

    t_config* config_sc = NULL;
    t_log* log_sc = NULL;

    if(argc < 3){
        fprintf(stderr, "Usar: %s [archivo config] [Path Proceso Inicial]\n", argv[0]);
        return EXIT_FAILURE;
    }
    if(!iniciar_sc(argv[1], &config_sc, &log_sc)){
        return EXIT_FAILURE;
    }

    //Capturar la interrupcion Ctrl+C para saltar a la funcion capturar_sigint
    struct sigaction sa;
    sa.sa_handler = capturar_sigint;
    sigemptyset(&sa.sa_mask);
    //rompe la funcion recv (que es bloqueante) y lo pone en -1
    sa.sa_flags = 0; 
    //se monitorea la interrupcion con los parametros de sa
    sigaction(SIGINT, &sa, NULL);
    //Evita que el programa se rompa si el modulo se apaga
    signal(SIGPIPE, SIG_IGN);

    char* ip_kernelmemory = config_get_string_value(config_sc, "IP_KERNELMEMORY");
    char* port_kernelmemory = config_get_string_value(config_sc, "PORT_KERNELMEMORY");
    tiempo_para_suspender = config_get_int_value(config_sc, "SUSPENSION_TIMEOUT");

    if(strcmp(ip_kernelmemory, "") == 0 || strcmp(port_kernelmemory, "") == 0){
        fprintf(stderr, "No se ha encontrado el valor de IP_KERNELMEMORY o PORT_KERNELMEMORY\n");
        finalizar_sc(&config_sc, &log_sc, -1, -1);
        return EXIT_FAILURE;
    }
    
    int fd_kernelmemory = -1;
    //Se queda esperando hasta conectarse con el modulo de memory
    while(fd_kernelmemory == -1 && seguir_corriendo){

        fd_kernelmemory = crear_conexion(ip_kernelmemory, port_kernelmemory);

        if(fd_kernelmemory == -1){
            log_warning(log_sc, "No se pudo conectar a kernel memory, reintentando en 5 segundos...\n");
            sleep(5);
        }
    }
    
    if (!seguir_corriendo) {
        log_info(log_sc, "Abortando conexión por solicitud del usuario.\n");
        finalizar_sc(&config_sc, &log_sc, -1, fd_kernelmemory);
        return EXIT_SUCCESS; 
    }

    if (enviar_handshake(fd_kernelmemory, OP_SCH) < 0) {
        log_error(log_sc, "Handshake OP_SCH con Kernel Memory falló");
        finalizar_sc(&config_sc, &log_sc, -1, fd_kernelmemory);
        return EXIT_FAILURE;
    }

    log_info(log_sc, "## Conectado a Kernel Memory");
    socket_memoria_global = fd_kernelmemory;

    
    char* port_escucha = config_get_string_value(config_sc, "PORT");
    if(strcmp(port_escucha, "") == 0){
        fprintf(stderr, "No se ha encontrado el valor de PORT\n");
        finalizar_sc(&config_sc, &log_sc, -1, fd_kernelmemory);
        return EXIT_FAILURE;
    }
    
    int fd_escucha = iniciar_servidor(port_escucha);

    if(fd_escucha == -1){
        fprintf(stderr, "No se ha podido iniciar el servidor, revisar el puerto\n");
        finalizar_sc(&config_sc, &log_sc, -1, fd_kernelmemory);
        return EXIT_FAILURE;
    }

    log_info(log_sc, "Kernel Scheduler escuchando en el puerto %s", port_escucha);

    iniciar_planificador();
    log_info(log_sc, "PLanificador inicializado correctamente");
    
    char* path_proceso_inicial = argv[2];
    crear_proceso_inicial(path_proceso_inicial, fd_kernelmemory, log_sc);

    //obtengo el algoritmo de planificacion
    algoritmo_global = config_get_string_value(config_sc, "PLANIFICATION_ALGORITHM");
    iniciar_estructuras(config_sc);

    kernel_memory_args kernelmemory_args;
    kernelmemory_args.log_sc = log_sc;
    kernelmemory_args.socket = fd_kernelmemory;
    pthread_t thread_mem;
    pthread_create(&thread_mem, NULL, hilo_escucha_memoria, &kernelmemory_args);
    pthread_detach(thread_mem);

    pthread_t thread_largo_plazo;
    pthread_create(&thread_largo_plazo, NULL, hilo_largo_plazo, log_sc);
    pthread_detach(thread_largo_plazo);

    /* No liberar: el hilo detach usa estos campos durante todo el ciclo de vida del proceso. */
    static corto_plazo_args args_corto_plazo;
    args_corto_plazo.config_sc = config_sc;
    args_corto_plazo.log_sc = log_sc;
    pthread_t thread_corto_plazo;
    pthread_create(&thread_corto_plazo, NULL, hilo_corto_plazo, &args_corto_plazo);
    pthread_detach(thread_corto_plazo);

    static t_finalizador_args args_finalizador;
    args_finalizador.socket_memory = fd_kernelmemory;
    args_finalizador.logger = log_sc;
    pthread_t thread_finalizador;
    pthread_create(&thread_finalizador, NULL, hilo_finalizador, &args_finalizador);
    pthread_detach(thread_finalizador);

    //Funcion para atender los modulos
    sc_servidor_espera(fd_escucha, fd_kernelmemory, log_sc, config_sc);

    //Cierrra conexiones y archivos
    finalizar_sc(&config_sc, &log_sc, fd_escucha, fd_kernelmemory);
    printf("Se realizo con exito\n");

    return EXIT_SUCCESS;
}
