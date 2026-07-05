#include <utils/hello.h>
#include <utils/protocolos.h>

#include <commons/config.h>
#include <commons/log.h>

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/*
 * Módulo SWAP: archivo dividido en bloques de BLOCK_SIZE.
 * Kernel Memory administra qué bloques pertenecen a cada segmento;
 * SWAP solo lee y escribe bloques completos bajo pedido de KM.
 */

static t_log *g_logger = NULL;
static int g_fd_archivo = -1;
static uint32_t g_tam_swap = 0;
static uint32_t g_tam_bloque = 0;

static t_buffer *recibir_payload(int fd, op_code *out_op) {
    if (recv(fd, out_op, sizeof(op_code), MSG_WAITALL) <= 0) {
        return NULL;
    }
    uint32_t size = 0;
    if (recv(fd, &size, sizeof(uint32_t), MSG_WAITALL) <= 0) {
        return NULL;
    }
    t_buffer *buffer = buffer_create(size);
    if (buffer == NULL) {
        return NULL;
    }
    if (size > 0 && recv(fd, buffer->stream, size, MSG_WAITALL) <= 0) {
        buffer_destroy(buffer);
        return NULL;
    }
    return buffer;
}

static bool bloque_valido(uint32_t nro_bloque) {
    return (uint64_t)(nro_bloque + 1) * g_tam_bloque <= g_tam_swap;
}

static void atender_lectura(int fd, t_buffer *payload) {
    uint32_t nro_bloque = buffer_read_uint32(payload);
    if (!bloque_valido(nro_bloque)) {
        log_error(g_logger, "Lectura de bloque %u fuera de rango", nro_bloque);
        t_buffer *vacio = buffer_create(0);
        enviar_paquete(fd, OP_ERROR, vacio);
        buffer_destroy(vacio);
        return;
    }

    char *datos = malloc(g_tam_bloque);
    if (datos == NULL) {
        t_buffer *vacio = buffer_create(0);
        enviar_paquete(fd, OP_ERROR, vacio);
        buffer_destroy(vacio);
        return;
    }

    ssize_t leidos = pread(g_fd_archivo, datos, g_tam_bloque,
                           (off_t)nro_bloque * g_tam_bloque);
    if (leidos < 0) {
        leidos = 0;
    }
    memset(datos + leidos, 0, g_tam_bloque - (size_t)leidos);

    log_info(g_logger, "## Lectura del bloque: %u", nro_bloque);

    t_buffer *respuesta = buffer_create(g_tam_bloque);
    buffer_add(respuesta, datos, g_tam_bloque);
    enviar_paquete(fd, OP_SWAP_LEER_BLOQUE, respuesta);
    buffer_destroy(respuesta);
    free(datos);
}

static void atender_escritura(int fd, t_buffer *payload) {
    uint32_t nro_bloque = buffer_read_uint32(payload);
    uint32_t tam = buffer_read_uint32(payload);

    if (!bloque_valido(nro_bloque) || tam > g_tam_bloque ||
        (size_t)(payload->size - payload->offset) < tam) {
        log_error(g_logger, "Escritura de bloque %u inválida (tam=%u)", nro_bloque, tam);
        t_buffer *vacio = buffer_create(0);
        enviar_paquete(fd, OP_ERROR, vacio);
        buffer_destroy(vacio);
        return;
    }

    char *datos = malloc(tam);
    if (datos == NULL) {
        t_buffer *vacio = buffer_create(0);
        enviar_paquete(fd, OP_ERROR, vacio);
        buffer_destroy(vacio);
        return;
    }
    buffer_read(payload, datos, tam);

    if (pwrite(g_fd_archivo, datos, tam, (off_t)nro_bloque * g_tam_bloque) < 0) {
        log_error(g_logger, "pwrite falló en el bloque %u", nro_bloque);
        free(datos);
        t_buffer *vacio = buffer_create(0);
        enviar_paquete(fd, OP_ERROR, vacio);
        buffer_destroy(vacio);
        return;
    }
    free(datos);

    log_info(g_logger, "## Escritura del bloque: %u", nro_bloque);
    t_buffer *vacio = buffer_create(0);
    enviar_paquete(fd, OP_SWAP_OK, vacio);
    buffer_destroy(vacio);
}

int main(int argc, char *argv[]) {
    if (argc < 2) {
        fprintf(stderr, "Uso: %s [archivo_config]\n", argv[0]);
        return EXIT_FAILURE;
    }

    signal(SIGPIPE, SIG_IGN);

    t_config *config = config_create(argv[1]);
    if (config == NULL) {
        fprintf(stderr, "Error al cargar config: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    char *nivel_log = config_get_string_value(config, "LOG_LEVEL");
    g_logger = log_create("swap.log", "SWAP", true, log_level_from_string(nivel_log));
    if (g_logger == NULL) {
        config_destroy(config);
        return EXIT_FAILURE;
    }

    char *ruta = config_get_string_value(config, "SWAP_FILE_PATH");
    char *ip_km = config_get_string_value(config, "KERNEL_MEMORY_IP");
    char *puerto_km = config_get_string_value(config, "KERNEL_MEMORY_PORT");
    if (ruta == NULL || ip_km == NULL || puerto_km == NULL ||
        !config_has_property(config, "SWAP_FILE_SIZE") ||
        !config_has_property(config, "BLOCK_SIZE")) {
        log_error(g_logger, "Config incompleta (SWAP_FILE_PATH, KERNEL_MEMORY_*, SWAP_FILE_SIZE, BLOCK_SIZE)");
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    g_tam_swap = (uint32_t)config_get_int_value(config, "SWAP_FILE_SIZE");
    g_tam_bloque = (uint32_t)config_get_int_value(config, "BLOCK_SIZE");
    if (g_tam_bloque == 0 || g_tam_swap == 0) {
        log_error(g_logger, "SWAP_FILE_SIZE y BLOCK_SIZE deben ser > 0");
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    g_fd_archivo = open(ruta, O_RDWR | O_CREAT, 0644);
    if (g_fd_archivo < 0 || ftruncate(g_fd_archivo, g_tam_swap) != 0) {
        log_error(g_logger, "No se pudo crear el archivo de SWAP %s", ruta);
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    int fd_km = crear_conexion(ip_km, puerto_km);
    if (fd_km < 0) {
        log_error(g_logger, "No se pudo conectar a Kernel Memory en %s:%s", ip_km, puerto_km);
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd_km, OP_SWAP) < 0) {
        log_error(g_logger, "Handshake OP_SWAP rechazado por Kernel Memory");
        close(fd_km);
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    if (enviar_uint32(fd_km, g_tam_swap) != 0 || enviar_uint32(fd_km, g_tam_bloque) != 0) {
        log_error(g_logger, "No se pudo enviar identidad de SWAP a Kernel Memory");
        close(fd_km);
        config_destroy(config);
        log_destroy(g_logger);
        return EXIT_FAILURE;
    }

    log_info(g_logger, "## Conectado a Kernel Memory (swap=%u bytes, bloque=%u)",
             g_tam_swap, g_tam_bloque);

    while (1) {
        op_code op = 0;
        t_buffer *payload = recibir_payload(fd_km, &op);
        if (payload == NULL) {
            log_error(g_logger, "Conexión perdida con Kernel Memory");
            break;
        }

        switch (op) {
        case OP_SWAP_LEER_BLOQUE:
            atender_lectura(fd_km, payload);
            break;
        case OP_SWAP_ESCRIBIR_BLOQUE:
            atender_escritura(fd_km, payload);
            break;
        default:
            log_warning(g_logger, "Operación inesperada: %d", (int)op);
            break;
        }
        buffer_destroy(payload);
    }

    close(g_fd_archivo);
    close(fd_km);
    config_destroy(config);
    log_destroy(g_logger);
    return EXIT_FAILURE;
}
