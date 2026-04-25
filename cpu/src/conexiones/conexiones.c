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

    return fd;
}

void enviar_handshake(int fd, char* cpu_id)
{
    op_code cod_op = OP_CPU;
    send(fd, &cod_op, sizeof(cod_op), 0);
    int32_t resultado;
    recv(fd, &resultado, sizeof(int32_t), MSG_WAITALL);
    printf("Se recibio %d\n", resultado);
    // Por ahora un handshake mínimo: 
    // enviar un mensaje que identifique a esta CPU
    // completar cuando definan el protocolo con el grupo
}
