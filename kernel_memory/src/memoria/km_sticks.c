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

/*
 * Representa un Memory Stick registrado en el sistema.
 * Cada vez que un MS se conecta a KM, se crea una entrada con estos datos.
 *
 * El espacio de memoria total es la concatenación de todos los sticks en orden
 * de llegada. Por eso guardamos 'base': es la dirección física donde empieza
 * este stick dentro del espacio global.
 *
 *  Espacio global:
 *  [  stick 0  ][  stick 1  ][  stick 2  ] ...
 *   base=0       base=4096    base=8192
 */
typedef struct {
    uint32_t base;              // dirección física de inicio en el espacio global
    uint32_t size;              // cuántos bytes aporta este stick
    char     ip[INET_ADDRSTRLEN]; // IP donde escucha el stick
    char     port[8];           // puerto donde escucha el stick
} t_stick_entry;

/* Lista de todos los sticks actualmente conectados, ordenada por base. */
static t_list          *g_sticks = NULL;
static pthread_mutex_t  g_mtx    = PTHREAD_MUTEX_INITIALIZER;

/* Inicializa la lista si todavía no existe. Llamado de forma lazy. */
void km_sticks_init(void) {
    pthread_mutex_lock(&g_mtx);
    if (g_sticks == NULL) {
        g_sticks = list_create();
    }
    pthread_mutex_unlock(&g_mtx);
}

/*
 * Registra un nuevo Memory Stick.
 *
 * Calcula la base asignando la dirección siguiente al último stick existente,
 * lo agrega a la lista y devuelve la base asignada.
 *
 * Ejemplo: si ya hay un stick de 4096 bytes en base=0, el próximo queda en base=4096.
 */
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

    /* La base del nuevo stick es base+size del último stick registrado. */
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

/*
 * Desregistra un Memory Stick por su base.
 * Se llama cuando el MS se desconecta.
 */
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

/* Devuelve la suma de bytes de todos los sticks conectados. */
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
 * Abre una conexión TCP al Memory Stick en ip:port y completa el handshake
 * como si fuéramos una CPU (el MS solo acepta conexiones de CPUs).
 *
 * Protocolo de handshake:
 *   → OP_CPU
 *   ← OP_OK
 *   → [uint32 payload_size][uint32 km_id]
 *
 * Devuelve el fd listo para enviar OP_MS_LEER / OP_MS_ESCRIBIR, o -1 en error.
 */
static int stick_conectar(const char *ip, const char *port) {
    int fd = crear_conexion((char *)ip, (char *)port);
    if (fd < 0) return -1;

    op_code op = OP_CPU;
    if (send(fd, &op, sizeof(op_code), 0) <= 0) { close(fd); return -1; }

    op_code resp;
    if (recv(fd, &resp, sizeof(op_code), MSG_WAITALL) <= 0) { close(fd); return -1; }

    /* El MS espera un payload con el ID del cliente (usamos 0 porque somos KM). */
    uint32_t km_id   = 0;
    uint32_t id_size = sizeof(uint32_t);
    if (send(fd, &id_size, sizeof(uint32_t), 0) <= 0 ||
        send(fd, &km_id,   sizeof(uint32_t), 0) <= 0) {
        close(fd); return -1;
    }

    return fd;
}

/*
 * Busca cuál stick cubre el rango [dir_fisica, dir_fisica+tam).
 * Devuelve el entry o NULL si ningún stick lo cubre.
 * Debe llamarse con g_mtx tomado.
 */
static t_stick_entry *buscar_stick_para(uint32_t dir_fisica, uint32_t tam) {
    for (int i = 0; i < list_size(g_sticks); i++) {
        t_stick_entry *s = list_get(g_sticks, i);
        if (dir_fisica >= s->base && dir_fisica + tam <= s->base + s->size) {
            return s;
        }
    }
    return NULL;
}

/*
 * Dado una dirección física y un tamaño, devuelve la información de conexión
 * al Memory Stick que cubre ese rango: ip, port y el offset dentro del stick.
 *
 * Uso: permite a la CPU conectarse directamente al MS correcto sin saber
 * internamente cómo están distribuidos los sticks.
 *
 * Devuelve 0 si encontró el stick, -1 si la dirección no cae en ninguno.
 */
int km_sticks_resolver_direccion(uint32_t dir_fisica, uint32_t tam,
                                  char *out_ip, char *out_port,
                                  uint32_t *out_offset, t_log *logger) {
    km_sticks_init();

    pthread_mutex_lock(&g_mtx);
    t_stick_entry *stick = buscar_stick_para(dir_fisica, tam);
    if (stick == NULL) {
        pthread_mutex_unlock(&g_mtx);
        log_error(logger, "RESOLVER: dir=%u tam=%u no cae en ningún stick", dir_fisica, tam);
        return -1;
    }

    strncpy(out_ip,   stick->ip,   INET_ADDRSTRLEN - 1);
    strncpy(out_port, stick->port, 7);
    *out_offset = dir_fisica - stick->base;

    pthread_mutex_unlock(&g_mtx);
    return 0;
}

/*
 * Lee 'tam' bytes desde la dirección física 'dir_fisica' del Memory Stick
 * correspondiente y los escribe en 'out'.
 *
 * KM actúa aquí como proxy: conecta al MS, pide los datos y los devuelve.
 * Esto es usado para operaciones de lectura pedidas por el Kernel Scheduler.
 */
int km_sticks_leer(uint32_t dir_fisica, uint32_t tam, void *out, t_log *logger) {
    km_sticks_init();

    /* Resolver qué stick cubre esta dirección y calcular el offset interno. */
    char     ip[INET_ADDRSTRLEN] = "";
    char     port[8]             = "";
    uint32_t offset              = 0;

    if (km_sticks_resolver_direccion(dir_fisica, tam, ip, port, &offset, logger) != 0) {
        return -1;
    }

    int fd = stick_conectar(ip, port);
    if (fd < 0) {
        log_error(logger, "MS_LEER: no se pudo conectar al stick %s:%s", ip, port);
        return -1;
    }

    /* Enviar pedido de lectura: [op_code][uint32 size][uint32 offset][uint32 tam] */
    t_buffer *req = buffer_create(sizeof(uint32_t) * 2);
    buffer_add_uint32(req, offset);
    buffer_add_uint32(req, tam);
    enviar_paquete(fd, OP_MS_LEER, req);
    buffer_destroy(req);

    /* Recibir respuesta: [op_code][uint32 payload_size][tam bytes de datos] */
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

/*
 * Escribe 'tam' bytes de 'data' en la dirección física 'dir_fisica' del
 * Memory Stick correspondiente.
 *
 * KM actúa aquí como proxy: conecta al MS y envía los datos.
 * Esto es usado para operaciones de escritura pedidas por el Kernel Scheduler.
 */
int km_sticks_escribir(uint32_t dir_fisica, uint32_t tam, const void *data, t_log *logger) {
    km_sticks_init();

    char     ip[INET_ADDRSTRLEN] = "";
    char     port[8]             = "";
    uint32_t offset              = 0;

    if (km_sticks_resolver_direccion(dir_fisica, tam, ip, port, &offset, logger) != 0) {
        return -1;
    }

    int fd = stick_conectar(ip, port);
    if (fd < 0) {
        log_error(logger, "MS_ESCRIBIR: no se pudo conectar al stick %s:%s", ip, port);
        return -1;
    }

    /* Enviar pedido de escritura: [op_code][uint32 size][uint32 offset][uint32 tam][datos] */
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
