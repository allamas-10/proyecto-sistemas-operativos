#include "cpu.h"
#include "conexiones/conexiones.h"
#include <commons/config.h>
#include <commons/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

/* Definición de las variables globales declaradas en cpu.h */
t_log*    logger;
t_config* config;
int      g_fd_km      = -1;  // se asigna luego de conectar a Kernel Memory
uint32_t g_pid_actual = 0;   // se actualiza cada vez que el Scheduler manda un proceso
uint32_t g_cpu_id     = 0;   // se asigna una vez al arrancar, del argv[2]

int main(int argc, char *argv[]) {
    if (argc < 3) {
        fprintf(stderr, "Uso: %s [Archivo Config] [Identificador]\n", argv[0]);
        return EXIT_FAILURE;
    }

    char* config_path = argv[1];
    char* cpu_id      = argv[2];  // identificador de esta CPU (ej: "0", "1")

    // -------------------------------------------------------------------------
    // Inicialización: config y logger
    // -------------------------------------------------------------------------

    config = config_create(config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al leer archivo de config\n");
        return EXIT_FAILURE;
    }

    // El log incluye el identificador de la CPU en el nombre del archivo
    // para que cada CPU tenga su propio log (requerimiento del enunciado).
    char log_path[64];
    snprintf(log_path, sizeof(log_path), "cpu_%s.log", cpu_id);
    logger = log_create(log_path, "CPU", true,
                        log_level_from_string(config_get_string_value(config, "LOG_LEVEL")));

    // -------------------------------------------------------------------------
    // Conexiones a módulos
    // -------------------------------------------------------------------------

    // Conexión al Kernel Scheduler: recibe procesos y envía resultados de syscalls.
    int fd_scheduler = conectar_a_modulo("SCHEDULER");
    enviar_handshake_cpu(fd_scheduler, cpu_id);

    // Le avisamos al Scheduler nuestro ID numérico para que nos identifique.
    uint32_t id_numerico = (uint32_t) atoi(cpu_id);
    g_cpu_id = id_numerico;
    send(fd_scheduler, &id_numerico, sizeof(uint32_t), 0);

    // Conexión a Kernel Memory: fetch de instrucciones, contexto y traducción
    // de direcciones lógicas para las instrucciones MOV_IN / MOV_OUT.
    int fd_memory = conectar_a_modulo("MEMORY");
    enviar_handshake_cpu(fd_memory, cpu_id);
    g_fd_km = fd_memory;  // guardamos en global para que ciclo.c pueda usarlo

    log_info(logger, "CPU %s conectada al Scheduler y Memory", cpu_id);

    // -------------------------------------------------------------------------
    // Loop principal: esperar un proceso del Scheduler, ejecutarlo, reportar
    // -------------------------------------------------------------------------

    while (1) {
        // Bloqueamos hasta que el Scheduler nos mande algo.
        op_code cod_op;
        if (recv(fd_scheduler, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0) {
            log_error(logger, "Conexión perdida con Scheduler");
            break;
        }

        if (cod_op == OP_INTERRUPT) {
            // Interrupción que llegó tarde (el proceso ya había salido de EXEC):
            // consumimos su payload (pid) para no desincronizar el stream.
            uint32_t pid_viejo = 0;
            recv(fd_scheduler, &pid_viejo, sizeof(uint32_t), MSG_WAITALL);
            log_warning(logger, "Interrupción tardía descartada (pid=%u)", pid_viejo);
            continue;
        }

        if (cod_op != OP_PROCESO) {
            log_warning(logger, "Op code inesperado: %d", cod_op);
            continue;
        }

        // Recibir el PID del proceso que tenemos que ejecutar.
        uint32_t size;
        recv(fd_scheduler, &size, sizeof(uint32_t), MSG_WAITALL);
        t_buffer* buffer = buffer_create(size);
        recv(fd_scheduler, buffer->stream, size, MSG_WAITALL);
        uint32_t pid = buffer_read_uint32(buffer);
        buffer_destroy(buffer);

        log_info(logger, "## CPU %s recibió PID %u para ejecutar", cpu_id, pid);

        // Actualizamos el global antes de entrar al ciclo para que MOV_IN/MOV_OUT
        // sepan a qué proceso pertenecen las direcciones lógicas que van a traducir.
        g_pid_actual = pid;

        // Pedir el contexto de ejecución (registros) a Kernel Memory.
        t_registros regs;
        pedir_contexto(fd_memory, pid, &regs);

        // Ejecutar el ciclo de instrucción hasta que ocurra una syscall,
        // una interrupción o un EXIT.
        t_resultado_ciclo resultado = ciclo_instruccion(pid, &regs, fd_memory, fd_scheduler);

        // Devolver el contexto actualizado a Kernel Memory antes de reportar al Scheduler.
        actualizar_contexto(fd_memory, pid, &regs);

        // Notificar al Scheduler qué pasó con el proceso.
        switch (resultado.motivo) {

            case MOTIVO_INTERRUPCION: {
                // El proceso fue interrumpido (llegó OP_INTERRUPT mientras ejecutaba).
                t_buffer* buf = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buf, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_INTERRUPTED, buf);
                buffer_destroy(buf);
                break;
            }

            case MOTIVO_SYSCALL: {
                // El proceso ejecutó una instrucción que requiere intervención del SO.
                // Dependiendo de cuál, armamos el mensaje con los datos necesarios.
                t_buffer* buf = NULL;
                switch (resultado.inst.tipo) {

                    case SLEEP: {
                        buf = buffer_create(sizeof(uint32_t) * 2);
                        buffer_add_uint32(buf, pid);
                        buffer_add_uint32(buf, (uint32_t)atoi(resultado.inst.params[0]));
                        enviar_paquete(fd_scheduler, OP_SLEEP, buf);
                        break;
                    }

                    case STDOUT: {
                        // Leemos la dirección y el tamaño desde los registros.
                        t_registro_ref ref_dir = obtener_registro(&regs, resultado.inst.params[0]);
                        t_registro_ref ref_tam = obtener_registro(&regs, resultado.inst.params[1]);
                        uint32_t direccion = 0, tamanio = 0;
                        memcpy(&direccion, ref_dir.ptr, ref_dir.tamanio);
                        memcpy(&tamanio,   ref_tam.ptr, ref_tam.tamanio);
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
                        memcpy(&tamanio,   ref_tam.ptr, ref_tam.tamanio);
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
                // El proceso terminó normalmente (instrucción EXIT).
                t_buffer* buf = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buf, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_EXIT, buf);
                buffer_destroy(buf);
                break;
            }
            case MOTIVO_SEG_FAULT: {
                t_buffer* buf = buffer_create(sizeof(uint32_t));
                buffer_add_uint32(buf, pid);
                enviar_paquete(fd_scheduler, OP_PROCESO_SEG_FAULT, buf);
                buffer_destroy(buf);
                break;
            }
        }

        // ciclo_instruccion conserva los params de la última instrucción para que
        // el caller los use (ver switch de MOTIVO_SYSCALL arriba). Los liberamos acá.
        for (int i = 0; i < resultado.inst.num_params; i++) free(resultado.inst.params[i]);
    }

    // -------------------------------------------------------------------------
    // Limpieza al salir
    // -------------------------------------------------------------------------

    close(fd_scheduler);
    close(fd_memory);
    log_destroy(logger);
    config_destroy(config);

    return EXIT_SUCCESS;
}
