#include <utils/hello.h>
#include "memory_stick.h"

#include <stdio.h>
#include <stdlib.h>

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

    conectar_a_kernel_memory(memoria);

    iniciar_servidor_memory_stick();

    terminar_programa();
    return EXIT_SUCCESS;
}
