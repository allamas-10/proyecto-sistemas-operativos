#include "inicializacion_km.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool km_inicializar(const char *ruta_config, t_config **cfg, t_log **logger) {
    *cfg = NULL;
    *logger = NULL;

    t_config *c = config_create((char *)ruta_config);
    if (c == NULL) {
        fprintf(stderr, "No se pudo abrir el archivo de configuración: %s\n", ruta_config);
        return false;
    }

    char *nivel_str = config_get_string_value(c, "LOG_LEVEL");
    if (nivel_str == NULL) {
        fprintf(stderr, "Falta LOG_LEVEL en la configuración\n");
        config_destroy(c);
        return false;
    }

    t_log_level nivel = log_level_from_string(nivel_str);
    if (nivel == (t_log_level)-1) {
        fprintf(stderr, "LOG_LEVEL inválido: %s\n", nivel_str);
        config_destroy(c);
        return false;
    }

    t_log *l = log_create("kernel_memory.log", "kernel_memory", true, nivel);
    if (l == NULL) {
        fprintf(stderr, "No se pudo crear el logger\n");
        config_destroy(c);
        return false;
    }

    *cfg = c;
    *logger = l;
    return true;
}

void km_finalizar(t_config *cfg, t_log *logger) {
    if (logger != NULL) {
        log_destroy(logger);
    }
    if (cfg != NULL) {
        config_destroy(cfg);
    }
}
