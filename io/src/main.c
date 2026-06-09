#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "conexion/conexion.h"
#include "inicializacion/inicializacion_IO.h"
#include <utils/hello.h>
#include <utils/protocolos.h>
#include "operaciones_IO/operaciones.h"

int main(int argc, char *argv[])
{
    if (argc < 3)
    {
        printf("Uso: %s [Archivo config] y [Tipo]\n", argv[0]);
        return 1;
    }

    t_config *config = NULL;
    t_log *logger = NULL;

    io_inicializar(argv[1], &config, &logger);

    log_info(logger, "## Obtengo IP e PUERTO del archivo .config");
    int puerto = config_get_int_value(config, "PUERTO_KERNEL_SCHEDULER"); // Leo del archivo el puerto y la ip
    char *ip = config_get_string_value(config, "IP_KERNEL_SCHEDULER");

    io_tipo tipo = io_obtener_tipo(argv[2], logger);
    if (tipo == -1) return 1;

    int socket_ks = conectar_kernel_scheduler(ip, puerto, logger, tipo);
    // Creo el socket y lo conecto

    while (1)
    {
        /* El KS envía usando enviar_paquete: [op_code][uint32 payload_size][payload].
         * Consumimos el header antes de delegar al handler. */
        op_code op;
        uint32_t pkt_size;
        if (recv(socket_ks, &op,       sizeof(op_code),  MSG_WAITALL) <= 0) break;
        if (recv(socket_ks, &pkt_size, sizeof(uint32_t), MSG_WAITALL) <= 0) break;

        switch (tipo)
        {
        case IO_SLEEP:
            ejecutar_sleep(socket_ks, logger);
            break;
        case IO_STDIN:
            ejecutar_stdin(socket_ks, logger);
            break;
        case IO_STDOUT:
            ejecutar_stdout(socket_ks, logger);
            break;
        }
    }

    log_info(logger, "Finalizando módulo IO");
    close(socket_ks);
    io_finalizar(config, logger);
    return 0;
}
