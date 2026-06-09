#include "inicializacion/inicializacion_km.h"
#include "config/config.h"
#include "contexto_proceso/contexto_proceso.h"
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

    configKernelMemory config_km;
    if (!cargarYMostrarArchivoConfiguracion(cfg, &config_km)) {
        km_finalizar(cfg, logger);
        return EXIT_FAILURE;
    }
    km_contexto_inicializar_almacen();
    km_set_instruction_delay_ms(config_km.instructionDelay);
    log_info(logger,
             "Logs: kernel_memory.log (este archivo) y procesos_terminados.log en el directorio de ejecución");
    log_info(logger,
             "Config cargada: LOG_LEVEL=%s SEGMENT_MAX_SIZE=%u ALLOCATION_STRATEGY=%s INSTRUCTION_DELAY=%u "
             "COMPACTION_DELAY=%u SCRIPTS_BASEPATH=%s PORT=%s",
             config_km.logLevel, config_km.segmentMaxSize, config_km.allocationStrategy,
             config_km.instructionDelay, config_km.compactionDelay, config_km.scriptsBasepath,
             config_km.puerto);

    km_servidor_multihilo_t *servidor = NULL;
    if (!km_servidor_multihilo_inicializar(logger, &config_km, &servidor)) {
        liberar_config_kernel_memory(&config_km);
        km_finalizar(cfg, logger);
        return EXIT_FAILURE;
    }

    km_servidor_multihilo_esperar(servidor);
    km_servidor_multihilo_finalizar(servidor);

    liberar_config_kernel_memory(&config_km);
    km_finalizar(cfg, logger);
    return EXIT_SUCCESS;
}
