#include "memory_stick.h"

t_log* logger;
t_config* config;

/*---------------- INICIALIZACION ----------------*/

void iniciar_config(char* config_path) {
    config = config_create(config_path);

    if (config == NULL) {
        printf("Error al cargar config\n");
        exit(EXIT_FAILURE);
    }
}

void iniciar_logger() {
    char* log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level level = log_level_from_string(log_level_str);

    logger = log_create("memory_stick.log", "MEMORY_STICK", true, level);

    if (logger == NULL) {
        printf("Error al crear logger\n");
        exit(EXIT_FAILURE);
    }
}

/*---------------- SERVIDOR MEMORY STICK ----------------*/

void iniciar_servidor_memory_stick() {

    char* puerto = config_get_string_value(config, "LISTEN_PORT");

    int servidor = crear_servidor(puerto);

    log_info(logger, "Memory Stick escuchando en puerto:%s", puerto);

    while (true) {
        int cliente = esperar_conexion_de_cliente(servidor);

        log_info(logger, "Se conecto un cliente a Memory Stick");

    }
}


/*---------------- CONEXION A KERNEL MEMORY ----------------*/

void conectar_a_kernel_memory() {

    char* ip = config_get_string_value(config, "KERNEL_MEMORY_IP");
    char* puerto = config_get_string_value(config, "KERNEL_MEMORY_PORT");

    int conexion_kernel_memory = crear_conexion_con_servidor(ip, puerto);

    if (conexion_kernel_memory == -1) {
        log_error(logger, "No se pudo conectar a Kernel Memory en %s:%s", ip, puerto);
        terminar_programa();
        exit(EXIT_FAILURE);
    }
    printf("socket kernel memory: %d\n",conexion_kernel_memory);

    log_info(logger, "Conectado a Kernel Memory en %s:%s", ip, puerto);

}

/*---------------- AUX SERVIDOR ----------------*/

int crear_servidor(char* puerto) {
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    getaddrinfo(NULL, puerto, &hints, &server_info);

    int socket_servidor = socket(server_info->ai_family,
                                 server_info->ai_socktype,
                                 server_info->ai_protocol);

    int opt = 1;
    setsockopt(socket_servidor, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    setsockopt(socket_servidor, SOL_SOCKET, SO_REUSEPORT, &opt, sizeof(opt));

    bind(socket_servidor, server_info->ai_addr, server_info->ai_addrlen);
    listen(socket_servidor, SOMAXCONN);

    freeaddrinfo(server_info);

    return socket_servidor;
}

int esperar_conexion_de_cliente(int socket_servidor) {
    int socket_cliente = accept(socket_servidor, NULL, NULL);
    log_info(logger, "Se conecto un cliente");
    
    return socket_cliente;
}

/*---------------- AUX CLIENTE ----------------*/

int crear_conexion_con_servidor(char* ip, char* puerto) {
    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    getaddrinfo(ip, puerto, &hints, &server_info);

    int socket_cliente = socket(server_info->ai_family,
                                server_info->ai_socktype,
                                server_info->ai_protocol);

    connect(socket_cliente, server_info->ai_addr, server_info->ai_addrlen);

    freeaddrinfo(server_info);

    return socket_cliente;
}


/*---------------- FINALIZACION ----------------*/

void terminar_programa() {
    log_destroy(logger);
    config_destroy(config);
}