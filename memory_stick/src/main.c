#include <utils/hello.h>
#include "memory_stick.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [archivo config] [memoria_bytes]\n", argv[0]);
        return EXIT_FAILURE;
    }

    iniciar_config(argv[1]);
    iniciar_logger();

    uint32_t memoria = (uint32_t)strtoul(argv[2], NULL, 10);

    conectar_a_kernel_memory(memoria);

    iniciar_servidor_memory_stick();

    terminar_programa();

    return EXIT_SUCCESS;
}
