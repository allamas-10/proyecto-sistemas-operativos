#include "config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *duplicar_clave(t_config *config, const char *clave) {
    char *valor = config_get_string_value(config, (char*) clave);
    if (valor == NULL) {
        fprintf(stderr, "Falta la clave «%s» en kernel_memory.config\n", clave);
        return NULL;
    }
    return strdup(valor);
}

bool cargarYMostrarArchivoConfiguracion(t_config *config, configKernelMemory *out) {
    if (config == NULL || out == NULL) {
        return false;
    }

    memset(out, 0, sizeof(*out));

    out->logLevel = duplicar_clave(config, "LOG_LEVEL");
    out->allocationStrategy = duplicar_clave(config, "ALLOCATION_STRATEGY");
    out->scriptsBasepath = duplicar_clave(config, "SCRIPTS_BASEPATH");
    out->puerto = duplicar_clave(config, "PORT");

    if (out->logLevel == NULL || out->allocationStrategy == NULL || out->scriptsBasepath == NULL ||
        out->puerto == NULL) {
        liberar_config_kernel_memory(out);
        return false;
    }

    out->segmentMaxSize = (uint32_t)config_get_int_value(config, "SEGMENT_MAX_SIZE");
    out->instructionDelay = (uint32_t)config_get_int_value(config, "INSTRUCTION_DELAY");
    out->compactionDelay = (uint32_t)config_get_int_value(config, "COMPACTION_DELAY");

    return true;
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
