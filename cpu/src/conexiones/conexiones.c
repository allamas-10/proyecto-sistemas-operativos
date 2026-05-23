#include "conexiones.h"
#include <utils/hello.h>


int conectar_a_modulo(char* nombre_modulo)
{
    // 1. Construir las keys dinámicamente
    char key_ip[32];
    char key_puerto[32];
    snprintf(key_ip, sizeof(key_ip), "IP_%s", nombre_modulo);
    snprintf(key_puerto, sizeof(key_puerto), "PUERTO_%s", nombre_modulo);

    // 2. Leer ip y puerto del config
    char* ip     = config_get_string_value(config, key_ip);
    char* puerto = config_get_string_value(config, key_puerto);

    // 3. Conectarse usando el utils de la cátedra
    int fd = crear_conexion(ip, puerto);
    // 4. Loggear la conexión exitosa
    log_info(logger, "## Conectado a %s",nombre_modulo);
    printf("AAAAAAA");

    return fd;
}

void enviar_handshake_cpu(int fd, char *cpu_id) {
    int ack = enviar_handshake(fd, OP_CPU);
    if (ack < 0) {
        log_error(logger, "Handshake CPU falló con el módulo (socket %d)", fd);
        return;
    }
    log_info(logger, "## Handshake CPU (%s) completado, ack=%d", cpu_id != NULL ? cpu_id : "?", ack);
}
