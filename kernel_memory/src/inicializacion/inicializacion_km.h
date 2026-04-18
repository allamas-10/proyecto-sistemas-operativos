#ifndef INICIALIZACION_KM_H_
#define INICIALIZACION_KM_H_

#include <commons/config.h>
#include <commons/log.h>
#include <stdbool.h>

/**
 * Carga configuración y logger según archivo `.config`.
 * `cfg` y `logger` son salida; el caller debe llamar `km_finalizar`.
 */
bool km_inicializar(const char *ruta_config, t_config **cfg, t_log **logger);

void km_finalizar(t_config *cfg, t_log *logger);

#endif
