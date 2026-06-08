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

        
        t_registros regs;
        
        pedir_contexto(fd_memory,pid,&regs);
        // Arrancar el ciclo de instrucción
        t_resultado_ciclo resultado = ciclo_instruccion(pid, &regs, fd_memory, fd_scheduler);
        actualizar_contexto(fd_memory,pid,&regs);

        // Aviso scheduler
        switch (resultado.motivo) {
             case MOTIVO_INTERRUPCION: {
                t_buffer* buf = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buf, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_INTERRUPTED, buf);
                buffer_destroy(buf);
            break;
            }
            case MOTIVO_SYSCALL: {
                t_buffer* buf = NULL;
                switch (resultado.inst.tipo)
                    {
                    case SLEEP: {
                        buf = buffer_create(sizeof(uint32_t) * 2);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[0]));
                        enviar_paquete(fd_scheduler, OP_SLEEP, buf);
                        break;
                                }
                    case STDOUT: {
                        t_registro_ref ref_dir = obtener_registro(&regs, resultado.inst.params[0]);
                        t_registro_ref ref_tam = obtener_registro(&regs, resultado.inst.params[1]);
                        uint32_t direccion = 0, tamanio = 0;
                        memcpy(&direccion, ref_dir.ptr, ref_dir.tamanio);
                        memcpy(&tamanio, ref_tam.ptr, ref_tam.tamanio);
                        buf = buffer_create(sizeof(uint32_t) * 3);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, direccion);
                        buffer_add_uint32(buf, tamanio);
                        enviar_paquete(fd_scheduler, OP_STDOUT, buf);
                        break;
                                 }
                    case STDIN: {
                        t_registro_ref ref_dir = obtener_registro(&regs, resultado.inst.params[0]);
                        t_registro_ref ref_tam = obtener_registro(&regs, resultado.inst.params[1]);
                        uint32_t direccion = 0, tamanio = 0;
                        memcpy(&direccion, ref_dir.ptr, ref_dir.tamanio);
                        memcpy(&tamanio, ref_tam.ptr, ref_tam.tamanio);
                        buf = buffer_create(sizeof(uint32_t) * 3);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, direccion);
                        buffer_add_uint32(buf, tamanio);
                        enviar_paquete(fd_scheduler, OP_STDIN, buf);
                        break;
                                 }
                    case MUTEX_CREATE: {
                        uint32_t slen = strlen(resultado.inst.params[0]);
                        buf = buffer_create(sizeof(uint32_t) * 2 + slen);
                        buffer_add_uint32(buf, pid);
                        buffer_add_string(buf, slen, resultado.inst.params[0]);
                        enviar_paquete(fd_scheduler, OP_MUTEX_CREATE, buf);
                        break;
                                        }
                    case MUTEX_LOCK: {
                        uint32_t slen = strlen(resultado.inst.params[0]);
                        buf = buffer_create(sizeof(uint32_t) * 2 + slen);
                        buffer_add_uint32(buf, pid);
                        buffer_add_string(buf, slen, resultado.inst.params[0]);
                        enviar_paquete(fd_scheduler, OP_MUTEX_LOCK, buf);
                        break;
                                        }
                    case MUTEX_UNLOCK: {
                        uint32_t slen = strlen(resultado.inst.params[0]);
                        buf = buffer_create(sizeof(uint32_t) * 2 + slen);
                        buffer_add_uint32(buf, pid);
                        buffer_add_string(buf, slen, resultado.inst.params[0]);
                        enviar_paquete(fd_scheduler, OP_MUTEX_UNLOCK, buf);
                        break;
                                        }
                    case MEM_ALLOC: {
                        buf = buffer_create(sizeof(uint32_t) * 3);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[0]));
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[1]));
                        enviar_paquete(fd_scheduler, OP_MEM_ALLOC, buf);
                        break;
                                    }
                    case MEM_FREE: {
                        buf = buffer_create(sizeof(uint32_t) * 2);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[0]));
                        enviar_paquete(fd_scheduler, OP_MEM_FREE, buf);
                        break;
                                    }
                    case INIT_PROC: {
                        uint32_t slen = strlen(resultado.inst.params[0]);
                        buf = buffer_create(sizeof(uint32_t) * 3 + slen);
                        buffer_add_uint32(buf, pid);
                        buffer_add_string(buf, slen, resultado.inst.params[0]);
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[1]));
                        enviar_paquete(fd_scheduler, OP_INIT_PROC, buf);
                        break;
                                    }
                    default:
                        buf = buffer_create(sizeof(uint32_t));
                        buffer_add_uint32(buf, pid);
                    }

                if (buf != NULL) buffer_destroy(buf);
            break;
            }
            case MOTIVO_EXIT: {
                t_buffer* buf = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buf, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_EXIT, buf);
                buffer_destroy(buf);
            break;
            }
        }
        // ciclo_instruccion deja los params sin liberar para que el caller los use
        for (int i = 0; i < resultado.inst.num_params; i++) free(resultado.inst.params[i]);
    }


    close(fd_scheduler);
    close(fd_memory);
    log_destroy(logger);
    config_destroy(config);

    return EXIT_SUCCESS;
}
