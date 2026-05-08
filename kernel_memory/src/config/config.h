#ifndef CONFIG_KERNEL_MEMORY_H_
#define CONFIG_KERNEL_MEMORY_H_

#include <commons/config.h>
#include <stdint.h>

typedef struct {
    char *logLevel;
    uint32_t segmentMaxSize;
    char *allocationStrategy;
    uint32_t instructionDelay;
    uint32_t compactionDelay;
    char *scriptsBasepath;
    char *puerto;
} configKernelMemory;

configKernelMemory cargarYMostrarArchivoConfiguracion(t_config *config);
void liberar_config_kernel_memory(configKernelMemory *cfg);

#endif
