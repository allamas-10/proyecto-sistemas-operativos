#include "ms_direct.h"

#include <utils/hello.h>

#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

int cpu_traducir_dir(int fd_km, uint32_t pid, uint32_t dir_logica, uint32_t tam,
                     char *out_ip, char *out_port, uint32_t *out_offset) {
    enviar_cod_op(fd_km, OP_TRADUCIR_DIRECCION);
    enviar_uint32(fd_km, pid);
    enviar_uint32(fd_km, dir_logica);
    enviar_uint32(fd_km, tam);

    uint32_t cant_tramos = 0;
    if (recibir_uint32(fd_km, &cant_tramos) != 0 || cant_tramos == 0) {
        return -1;
    }

    if (recv(fd_km, out_ip, INET_ADDRSTRLEN, MSG_WAITALL) <= 0) return -1;
    if (recv(fd_km, out_port, 8, MSG_WAITALL) <= 0) return -1;
    if (recibir_uint32(fd_km, out_offset) != 0) return -1;

    uint32_t tam_tramo = 0;
    if (recibir_uint32(fd_km, &tam_tramo) != 0) return -1;
    (void)tam_tramo;

    for (uint32_t i = 1; i < cant_tramos; i++) {
        char ip_skip[INET_ADDRSTRLEN];
        char port_skip[8];
        uint32_t off_skip = 0;
        uint32_t tam_skip = 0;
        if (recv(fd_km, ip_skip, INET_ADDRSTRLEN, MSG_WAITALL) <= 0) return -1;
        if (recv(fd_km, port_skip, 8, MSG_WAITALL) <= 0) return -1;
        if (recibir_uint32(fd_km, &off_skip) != 0) return -1;
        if (recibir_uint32(fd_km, &tam_skip) != 0) return -1;
    }

    return 0;
}

/*
 * Abre una conexión al Memory Stick y completa el handshake como CPU.
 *
 * Protocolo:
 *   → OP_CPU
 *   ← OP_OK
 *   → [uint32 payload_size][uint32 cpu_id]
 *
 * Devuelve el fd listo para operar, o -1 en error.
 */
static int ms_conectar(const char *ip, const char *port, uint32_t cpu_id) {
    int fd = crear_conexion((char *)ip, (char *)port);
    if (fd < 0) return -1;

    op_code op = OP_CPU;
    if (send(fd, &op, sizeof(op_code), 0) <= 0) { close(fd); return -1; }

    op_code resp;
    if (recv(fd, &resp, sizeof(op_code), MSG_WAITALL) <= 0) { close(fd); return -1; }

    uint32_t payload_size = sizeof(uint32_t);
    if (enviar_uint32(fd, payload_size) != 0 ||
        enviar_uint32(fd, cpu_id)       != 0) {
        close(fd); return -1;
    }

    return fd;
}

int cpu_ms_leer(const char *ip, const char *port, uint32_t offset,
                uint32_t tam, void *out, uint32_t cpu_id) {
    int fd = ms_conectar(ip, port, cpu_id);
    if (fd < 0) return -1;

    /* Enviar OP_MS_LEER: [op_code][uint32 size][uint32 offset][uint32 tam] */
    t_buffer *req = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_uint32(req, offset);
    buffer_add_uint32(req, tam);
    enviar_paquete(fd, OP_MS_LEER, req);
    buffer_destroy(req);

    /* Recibir respuesta: [op_code][uint32 size][bytes leídos] */
    op_code op;
    if (recv(fd, &op, sizeof(op_code), MSG_WAITALL) <= 0) { close(fd); return -1; }
    uint32_t resp_size;
    if (recv(fd, &resp_size, sizeof(uint32_t), MSG_WAITALL) <= 0) { close(fd); return -1; }
    t_buffer *resp = buffer_create(resp_size);
    if (resp == NULL) { close(fd); return -1; }
    if (recv(fd, resp->stream, resp_size, MSG_WAITALL) <= 0) {
        buffer_destroy(resp); close(fd); return -1;
    }
    buffer_read(resp, out, tam);
    buffer_destroy(resp);
    close(fd);

    return 0;
}

int cpu_ms_escribir(const char *ip, const char *port, uint32_t offset,
                    uint32_t tam, const void *data, uint32_t cpu_id) {
    int fd = ms_conectar(ip, port, cpu_id);
    if (fd < 0) return -1;

    /* Enviar OP_MS_ESCRIBIR: [op_code][uint32 size][uint32 offset][uint32 tam][datos] */
    t_buffer *req = buffer_create(sizeof(uint32_t) * 2 + tam);
    buffer_add_uint32(req, offset);
    buffer_add_uint32(req, tam);
    buffer_add(req, (void *)data, tam);
    enviar_paquete(fd, OP_MS_ESCRIBIR, req);
    buffer_destroy(req);

    /* Recibir confirmación: solo [op_code = OP_MS_OK_ESCRITURA], sin payload */
    op_code op;
    if (recv(fd, &op, sizeof(op_code), MSG_WAITALL) <= 0) { close(fd); return -1; }
    close(fd);

    return 0;
}


t_tramo_ms* cpu_traducir_dir_multi(int fd_km, uint32_t pid, uint32_t dir_logica,
                                    uint32_t tam, uint32_t *out_cant) {
    enviar_cod_op(fd_km, OP_TRADUCIR_DIRECCION);
    enviar_uint32(fd_km, pid);
    enviar_uint32(fd_km, dir_logica);
    enviar_uint32(fd_km, tam);

    uint32_t cant_tramos;
    recibir_uint32(fd_km, &cant_tramos);
    *out_cant = cant_tramos;
    t_tramo_ms* tramos = malloc(sizeof(t_tramo_ms) * cant_tramos);
    if (cant_tramos == 0 || tramos == NULL) { // por si falla 
    *out_cant = 0;
    return NULL;
    }

    for (uint32_t i = 0; i < cant_tramos; i++) {
    recv(fd_km, tramos[i].ip,   INET_ADDRSTRLEN, MSG_WAITALL);
    recv(fd_km, tramos[i].port, 8,               MSG_WAITALL);
    recibir_uint32(fd_km, &tramos[i].offset);
    recibir_uint32(fd_km, &tramos[i].tam);
    }

    return tramos;
}
