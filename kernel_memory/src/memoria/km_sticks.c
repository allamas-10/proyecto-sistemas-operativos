#include "km_sticks.h"

#include <utils/hello.h>
#include <utils/protocolos.h>
#include <commons/collections/list.h>

#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

typedef struct {
    uint32_t base;
    uint32_t size;
    char     ip[INET_ADDRSTRLEN];
    char     port[8];
} t_stick_entry;

static t_list          *g_sticks = NULL;
static pthread_mutex_t  g_mtx    = PTHREAD_MUTEX_INITIALIZER;

void km_sticks_init(void) {
    pthread_mutex_lock(&g_mtx);
    if (g_sticks == NULL) {
        g_sticks = list_create();
    }
    pthread_mutex_unlock(&g_mtx);
}

uint32_t km_sticks_registrar(uint32_t mem_bytes, uint32_t listen_port,
                              const char *peer_ip, t_log *logger) {
    km_sticks_init();

    t_stick_entry *entry = malloc(sizeof(t_stick_entry));
    if (entry == NULL) return UINT32_MAX;

    strncpy(entry->ip, peer_ip ? peer_ip : "127.0.0.1", sizeof(entry->ip) - 1);
    entry->ip[sizeof(entry->ip) - 1] = '\0';
    snprintf(entry->port, sizeof(entry->port), "%u", listen_port);
    entry->size = mem_bytes;

    pthread_mutex_lock(&g_mtx);
    uint32_t base = 0;
    for (int i = 0; i < list_size(g_sticks); i++) {
        t_stick_entry *s = list_get(g_sticks, i);
        base = s->base + s->size;
    }
    entry->base = base;
    list_add(g_sticks, entry);
    pthread_mutex_unlock(&g_mtx);

    log_info(logger, "## Memory Stick registrado: %s:%u base=%u size=%u",
             entry->ip, listen_port, base, mem_bytes);
    return base;
}

void km_sticks_desregistrar(uint32_t base, t_log *logger) {
    km_sticks_init();
    pthread_mutex_lock(&g_mtx);
    bool _es_este(void *e) { return ((t_stick_entry *)e)->base == base; }
    t_stick_entry *e = list_remove_by_condition(g_sticks, _es_este);
    pthread_mutex_unlock(&g_mtx);

    if (e != NULL) {
        log_info(logger, "## Memory Stick desregistrado: base=%u size=%u", e->base, e->size);
        free(e);
    }
}

uint32_t km_sticks_total_bytes(void) {
    km_sticks_init();
    pthread_mutex_lock(&g_mtx);
    uint32_t total = 0;
    for (int i = 0; i < list_size(g_sticks); i++) {
        t_stick_entry *s = list_get(g_sticks, i);
        total += s->size;
    }
    pthread_mutex_unlock(&g_mtx);
    return total;
}

/*
 * Conecta a un Memory Stick como si fuéramos una CPU.
 * Protocolo de handshake del stick:
 *   <- recibe OP_CPU
 *   -> envía OP_OK
 *   <- recibe [uint32 payload_size][uint32 km_id]
 * Devuelve el fd listo para enviar OP_MS_LEER / OP_MS_ESCRIBIR, o -1 en error.
 */
static int stick_conectar(const char *ip, const char *port) {
    int fd = crear_conexion((char *)ip, (char *)port);
    if (fd < 0) return -1;

    op_code op = OP_CPU;
    if (send(fd, &op, sizeof(op_code), 0) <= 0) { close(fd); return -1; }

    op_code resp;
    if (recv(fd, &resp, sizeof(op_code), MSG_WAITALL) <= 0) { close(fd); return -1; }

    uint32_t km_id   = 0;
    uint32_t id_size = sizeof(uint32_t);
    if (send(fd, &id_size, sizeof(uint32_t), 0) <= 0 ||
        send(fd, &km_id,   sizeof(uint32_t), 0) <= 0) {
        close(fd); return -1;
    }
    return fd;
}

static t_stick_entry *buscar_stick_para(uint32_t dir_fisica, uint32_t tam) {
    for (int i = 0; i < list_size(g_sticks); i++) {
        t_stick_entry *s = list_get(g_sticks, i);
        if (dir_fisica >= s->base && dir_fisica + tam <= s->base + s->size) {
            return s;
        }
    }
    return NULL;
}

int km_sticks_leer(uint32_t dir_fisica, uint32_t tam, void *out, t_log *logger) {
    km_sticks_init();

    pthread_mutex_lock(&g_mtx);
    t_stick_entry *stick = buscar_stick_para(dir_fisica, tam);
    char     ip[INET_ADDRSTRLEN] = "";
    char     port[8]             = "";
    uint32_t offset              = 0;
    if (stick != NULL) {
        strncpy(ip,   stick->ip,   sizeof(ip)   - 1);
        strncpy(port, stick->port, sizeof(port) - 1);
        offset = dir_fisica - stick->base;
    }
    pthread_mutex_unlock(&g_mtx);

    if (ip[0] == '\0') {
        log_error(logger, "MS_LEER: dir=%u tam=%u no cae en ningún stick", dir_fisica, tam);
        return -1;
    }

    int fd = stick_conectar(ip, port);
    if (fd < 0) {
        log_error(logger, "MS_LEER: no se pudo conectar al stick %s:%s", ip, port);
        return -1;
    }

    /* Enviar OP_MS_LEER: [op_code][uint32 size][uint32 offset][uint32 tam] */
    t_buffer *req = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_uint32(req, offset);
    buffer_add_uint32(req, tam);
    enviar_paquete(fd, OP_MS_LEER, req);
    buffer_destroy(req);

    /* Recibir respuesta: [op_code][uint32 payload_size][tam bytes] */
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

    log_info(logger, "## MS_LEER OK: dir_fisica=%u offset_stick=%u tam=%u rango=[%u..%u)",
             dir_fisica, offset, tam, dir_fisica, dir_fisica + tam);
    return 0;
}

int km_sticks_escribir(uint32_t dir_fisica, uint32_t tam, const void *data, t_log *logger) {
    km_sticks_init();

    pthread_mutex_lock(&g_mtx);
    t_stick_entry *stick = buscar_stick_para(dir_fisica, tam);
    char     ip[INET_ADDRSTRLEN] = "";
    char     port[8]             = "";
    uint32_t offset              = 0;
    if (stick != NULL) {
        strncpy(ip,   stick->ip,   sizeof(ip)   - 1);
        strncpy(port, stick->port, sizeof(port) - 1);
        offset = dir_fisica - stick->base;
    }
    pthread_mutex_unlock(&g_mtx);

    if (ip[0] == '\0') {
        log_error(logger, "MS_ESCRIBIR: dir=%u tam=%u no cae en ningún stick", dir_fisica, tam);
        return -1;
    }

    int fd = stick_conectar(ip, port);
    if (fd < 0) {
        log_error(logger, "MS_ESCRIBIR: no se pudo conectar al stick %s:%s", ip, port);
        return -1;
    }

    /* Enviar OP_MS_ESCRIBIR: [op_code][uint32 size][uint32 offset][uint32 tam][data] */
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

    log_info(logger, "## MS_ESCRIBIR OK: dir_fisica=%u offset_stick=%u tam=%u rango=[%u..%u) datos enviados al stick",
             dir_fisica, offset, tam, dir_fisica, dir_fisica + tam);
    return 0;
}
