#include "inicializacion/inicializacion_km.h"
#include "servidor/servidor.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Uso: %s [archivo config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    t_config *cfg = NULL;
    t_log *logger = NULL;

    if (!km_inicializar(argv[1], &cfg, &logger)) {
        return EXIT_FAILURE;
    }

    km_servidor_multihilo_t *servidor = NULL;
    if (!km_servidor_multihilo_inicializar(logger, cfg, &servidor)) {
        km_finalizar(cfg, logger);
        return EXIT_FAILURE;
    }

    km_servidor_multihilo_esperar(servidor);
    km_servidor_multihilo_finalizar(servidor);

    km_finalizar(cfg, logger);
    return EXIT_SUCCESS;
}
