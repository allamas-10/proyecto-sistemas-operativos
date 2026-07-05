#ifndef KM_SUSPENSION_H_
#define KM_SUSPENSION_H_

#include "config/config.h"

#include <commons/log.h>
#include <stdbool.h>
#include <stdint.h>

int km_proceso_suspender(uint32_t pid, configKernelMemory *cfg, t_log *logger);
int km_proceso_desuspender(uint32_t pid, configKernelMemory *cfg, t_log *logger);
bool km_proceso_puede_desuspender_sin_compactar(uint32_t pid, configKernelMemory *cfg,
                                                t_log *logger);

#endif
