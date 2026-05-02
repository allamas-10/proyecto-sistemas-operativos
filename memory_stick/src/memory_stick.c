#include "memory_stick.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

t_log *logger;
t_config *config;

/*---------------- INICIALIZACION ----------------*/

void iniciar_config(char *config_path) {
    config = config_create(config_path);

    if (config == NULL) {
        printf("Error al cargar config\n");
        exit(EXIT_FAILURE);
    }
}

void iniciar_logger(void) {
    char *log_level_str = config_get_string_value(config, "LOG_LEVEL");
    t_log_level level = log_level_from_string(log_level_str);

    logger = log_create("memory_stick.log", "MEMORY_STICK", true, level);

    if (logger == NULL) {
        printf("Error al crear logger\n");
        exit(EXIT_FAILURE);
    }
}

/*---------------- SERVIDOR MEMORY STICK ----------------*/

void iniciar_servidor_memory_stick(void) {

    char *puerto = config_get_string_value(config, "LISTEN_PORT");

    int servidor = iniciar_servidor(puerto);
    if (servidor < 0) {
        log_error(logger, "No se pudo abrir el puerto %s", puerto);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    log_info(logger, "Memory Stick escuchando en puerto:%s", puerto);

    while (true) {
        int cliente = esperar_conexion_de_cliente(servidor);

        log_info(logger, "Se conecto un cliente a Memory Stick");
        (void)cliente;
    }
}

/*---------------- CONEXION A KERNEL MEMORY ----------------*/

void conectar_a_kernel_memory(uint32_t memoria_bytes) {

    char *ip = config_get_string_value(config, "KERNEL_MEMORY_IP");
    char *puerto = config_get_string_value(config, "KERNEL_MEMORY_PORT");

    int conexion_kernel_memory = crear_conexion(ip, puerto);

    if (conexion_kernel_memory < 0) {
        log_error(logger, "No se pudo conectar a Kernel Memory en %s:%s", ip, puerto);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    if (enviar_handshake(conexion_kernel_memory, OP_STICK) < 0) {
        log_error(logger, "Handshake OP_STICK falló con Kernel Memory");
        close(conexion_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    if (enviar_uint32(conexion_kernel_memory, memoria_bytes) != 0) {
        log_error(logger, "No se pudo enviar cantidad de memoria a Kernel Memory");
        close(conexion_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    log_info(logger, "Conectado a Kernel Memory en %s:%s (handshake STICK, memoria=%u bytes)", ip, puerto,
             memoria_bytes);
    (void)conexion_kernel_memory;
}

/*---------------- AUX SERVIDOR ----------------*/

int esperar_conexion_de_cliente(int socket_servidor) {
    int socket_cliente = accept(socket_servidor, NULL, NULL);
    log_info(logger, "Se conecto un cliente");
    return socket_cliente;
}

/*---------------- FINALIZACION ----------------*/

void terminar_programa(void) {
    log_destroy(logger);
    config_destroy(config);
}
