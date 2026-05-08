#include "config.h"

#include <stdlib.h>
#include <string.h>

configKernelMemory cargarYMostrarArchivoConfiguracion(t_config *config) {
    configKernelMemory km_config;

    km_config.logLevel = strdup(config_get_string_value(config, "LOG_LEVEL"));
    km_config.segmentMaxSize = (uint32_t)config_get_int_value(config, "SEGMENT_MAX_SIZE");
    km_config.allocationStrategy = strdup(config_get_string_value(config, "ALLOCATION_STRATEGY"));
    km_config.instructionDelay = (uint32_t)config_get_int_value(config, "INSTRUCTION_DELAY");
    km_config.compactionDelay = (uint32_t)config_get_int_value(config, "COMPACTION_DELAY");
    km_config.scriptsBasepath = strdup(config_get_string_value(config, "SCRIPTS_BASEPATH"));
    km_config.puerto = strdup(config_get_string_value(config, "PORT"));

    return km_config;
}

void liberar_config_kernel_memory(configKernelMemory *cfg) {
    if (cfg == NULL) {
        return;
    }

    free(cfg->logLevel);
    cfg->logLevel = NULL;
    free(cfg->allocationStrategy);
    cfg->allocationStrategy = NULL;
    free(cfg->scriptsBasepath);
    cfg->scriptsBasepath = NULL;
    free(cfg->puerto);
    cfg->puerto = NULL;
}
