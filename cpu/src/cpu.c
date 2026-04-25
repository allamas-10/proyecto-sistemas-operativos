#include <stdio.h>
#include <stdlib.h>
#include <commons/log.h>
#include <commons/config.h>
#include <unistd.h>
#include "conexiones/conexiones.h" 


t_log*    logger;
t_config* config;

int main(int argc, char* argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }
    
    char* config_path = argv[1];
    char* cpu_id      = argv[2];

    // abrir config con common
    config = config_create(config_path);
    //dirección para que C ubique config
        if (config == NULL) {
            fprintf(stderr,"error al leer archivo de config\n");
            return EXIT_FAILURE;
        }
    //  Construir el nombre del archivo
    char log_path[64];
    snprintf(log_path, sizeof(log_path), "cpu_%s.log", cpu_id);

    // crear logger 
    logger = log_create(log_path, "CPU", true, log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));
    
    
    
    //conexion con modulos
    int fd_scheduler = conectar_a_modulo("SCHEDULER");
    enviar_handshake(fd_scheduler,cpu_id);

    int fd_memory    = conectar_a_modulo("MEMORY");
    enviar_handshake(fd_memory,cpu_id);

    close(fd_scheduler);
}
