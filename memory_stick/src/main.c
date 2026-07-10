#include <utils/hello.h>
#include "memory_stick.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [archivo config] [tamaño en bytes]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_config(argv[1]);
    iniciar_logger();

    uint32_t memoria = (uint32_t)strtoul(argv[2], NULL, 10);

    // Enunciado: "reservará con malloc() dicha cantidad de memoria"
    tam_total     = memoria;
    buffer_fisico = malloc(memoria);
    if (buffer_fisico == NULL) {
        log_error(logger, "No se pudo reservar %u bytes de memoria", memoria);
        terminar_programa();
        return EXIT_FAILURE;
    }
    memset(buffer_fisico, 0, memoria);

    log_info(logger, "## Memory Stick de %u bytes inicializado (buffer físico reservado)", memoria);
    {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd)) != NULL) {
            log_info(logger, "Logs en: %s/memory_stick.log", cwd);
        }
    }

    uint32_t listen_port = 0;
    int socket_servidor = abrir_servidor_puerto_dinamico(&listen_port);
    if (socket_servidor < 0) {
        log_error(logger, "No se pudo abrir un puerto de escucha dinámico");
        terminar_programa();
        return EXIT_FAILURE;
    }

    log_info(logger, "Memory Stick escuchando en puerto %u", listen_port);

    conectar_a_kernel_memory(memoria, listen_port);

    atender_conexiones_cpu(socket_servidor);

    terminar_programa();
    return EXIT_SUCCESS;
}
