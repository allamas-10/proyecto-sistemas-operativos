#include "cpu.h"
#include "conexiones/conexiones.h"
#include <commons/config.h>
#include <commons/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

t_log*    logger;
t_config* config;

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    char* cpu_id      = argv[2];

    // Cargar configuración
    config = config_create(config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de config\n");
        return EXIT_FAILURE;
    }

    // Crear logger con identificador de CPU
    char log_path[64];
    snprintf(log_path, sizeof(log_path), "cpu_%s.log", cpu_id);
    logger = log_create(log_path, "CPU", true,
                        log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    // Conexión con módulos
    int fd_scheduler = conectar_a_modulo("SCHEDULER");
    enviar_handshake_cpu(fd_scheduler, cpu_id);

    uint32_t id_numerico = (uint32_t) atoi(cpu_id);
    send(fd_scheduler, &id_numerico, sizeof(uint32_t), 0);

    int fd_memory = conectar_a_modulo("MEMORY");
    enviar_handshake_cpu(fd_memory, cpu_id);

    log_info(logger, "CPU %s conectada al Scheduler y Memory", cpu_id);

    // Loop principal: esperar OP_PROCESO del Scheduler
    while (1) {
        op_code cod_op;
        if (recv(fd_scheduler, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0) {
            log_error(logger, "Conexión perdida con Scheduler");
            break;
        }

        if (cod_op != OP_PROCESO) {
            log_warning(logger, "Op code inesperado: %d", cod_op);
            continue;
        }

        // Recibir PID
        uint32_t size;
        recv(fd_scheduler, &size, sizeof(uint32_t), MSG_WAITALL);
        t_buffer* buffer = buffer_create(size);
        recv(fd_scheduler, buffer->stream, size, MSG_WAITALL);
        uint32_t pid = buffer_read_uint32(buffer);
        buffer_destroy(buffer);

        log_info(logger, "## CPU %s recibió PID %u para ejecutar", cpu_id, pid);

        // Inicializar registros en cero para este proceso
        t_registros regs;
        registros_inicializar_cero(&regs);

        // Arrancar el ciclo de instrucción
        ciclo_instruccion(pid, &regs, fd_memory, fd_scheduler);
    }

    close(fd_scheduler);
    close(fd_memory);
    log_destroy(logger);
    config_destroy(config);

    return EXIT_SUCCESS;
}
