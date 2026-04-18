#include "servidor.h"

#include <commons/collections/list.h>
#include <utils/hello.h>
#include <utils/hilos.h>

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define SERVIDOR_BUF_CAP 65536
#define POLL_ESCUCHA_MS 200

typedef enum {
    OP_MENSAJE = 0,
    OP_PAQUETE = 1
} op_codigo_t;

typedef struct {
    int fd;
    unsigned char buf[SERVIDOR_BUF_CAP];
    size_t len;
} cliente_t;

typedef struct {
    int fd;
    t_log *logger;
} cliente_hilo_args_t;

struct km_servidor_multihilo {
    int fd_escucha;
    t_log *logger;
    pthread_t hilo_aceptador;
    bool aceptador_creado;
};

static volatile sig_atomic_t g_corriendo = 1;

static void manejar_senyal(int signo) {
    (void)signo;
    g_corriendo = 0;
}

static int socket_no_bloqueante(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static void socket_bloqueante(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) {
        fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
    }
}

static int abrir_conexion_escucha(const char *puerto_str) {
    int fd = iniciar_servidor((char *)puerto_str);
    if (fd < 0) {
        return -1;
    }
    if (socket_no_bloqueante(fd) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void cerrar_conexion(cliente_t *cli, int slot, t_log *logger) {
    if (cli->fd >= 0) {
        if (slot >= 0) {
            log_info(logger, "Cliente desconectado (FD %d, slot %d)", cli->fd, slot);
        } else {
            log_info(logger, "Cliente desconectado (FD %d)", cli->fd);
        }
        close(cli->fd);
        cli->fd = -1;
    }
    cli->len = 0;
}

static void deserializar_paquete_cuerpo(t_log *logger, const void *payload, int size) {
    int desplazamiento = 0;
    t_list *valores = list_create();
    int ok = 1;

    while (desplazamiento < size && ok) {
        if (desplazamiento + (int)sizeof(int) > size) {
            log_warning(logger, "Paquete corrupto (cabecera de string cortada)");
            ok = 0;
            break;
        }
        int tamanio;
        memcpy(&tamanio, (const char *)payload + desplazamiento, sizeof(int));
        desplazamiento += (int)sizeof(int);
        if (tamanio < 0 || desplazamiento + tamanio > size) {
            log_warning(logger, "Paquete corrupto (tamaño inválido)");
            ok = 0;
            break;
        }
        char *valor = malloc((size_t)tamanio + 1);
        if (valor == NULL) {
            log_error(logger, "malloc");
            ok = 0;
            break;
        }
        memcpy(valor, (const char *)payload + desplazamiento, (size_t)tamanio);
        valor[tamanio] = '\0';
        desplazamiento += tamanio;
        list_add(valores, valor);
    }

    if (ok) {
        log_info(logger, "Paquete recibido (%d strings):", list_size(valores));
        for (int i = 0; i < list_size(valores); i++) {
            char *s = (char *)list_get(valores, i);
            log_info(logger, "  [%d] %s", i, s);
        }
    }

    list_destroy_and_destroy_elements(valores, free);
}

static void deserializar_mensaje(cliente_t *cli, int slot, t_log *logger) {
    for (;;) {
        if (cli->len < sizeof(int)) {
            return;
        }

        op_codigo_t op;
        memcpy(&op, cli->buf, sizeof(int));

        if (op == OP_MENSAJE) {
            if (cli->len < 2 * sizeof(int)) {
                return;
            }
            int size;
            memcpy(&size, cli->buf + sizeof(int), sizeof(int));
            if (size < 0 || (size_t)size > SERVIDOR_BUF_CAP - 2 * sizeof(int)) {
                log_warning(logger, "Mensaje con tamaño inválido");
                cerrar_conexion(cli, slot, logger);
                return;
            }
            size_t need = 2 * sizeof(int) + (size_t)size;
            if (cli->len < need) {
                return;
            }
            log_info(logger, "Mensaje (FD %d, %d bytes): %.*s", cli->fd, size, size,
                     (const char *)cli->buf + 2 * sizeof(int));
            memmove(cli->buf, cli->buf + need, cli->len - need);
            cli->len -= need;
            continue;
        }

        if (op == OP_PAQUETE) {
            if (cli->len < 2 * sizeof(int)) {
                return;
            }
            int size;
            memcpy(&size, cli->buf + sizeof(int), sizeof(int));
            if (size < 0 || (size_t)size > SERVIDOR_BUF_CAP - 2 * sizeof(int)) {
                log_warning(logger, "Paquete con tamaño inválido");
                cerrar_conexion(cli, slot, logger);
                return;
            }
            size_t need = 2 * sizeof(int) + (size_t)size;
            if (cli->len < need) {
                return;
            }
            deserializar_paquete_cuerpo(logger, cli->buf + 2 * sizeof(int), size);
            memmove(cli->buf, cli->buf + need, cli->len - need);
            cli->len -= need;
            continue;
        }

        log_warning(logger, "Operación desconocida %d; cierro conexión", (int)op);
        cerrar_conexion(cli, slot, logger);
        return;
    }
}

static void *hilo_atencion_cliente(void *arg) {
    cliente_hilo_args_t *wa = arg;
    int fd = wa->fd;
    t_log *logger = wa->logger;
    free(wa);

    socket_bloqueante(fd);

    cliente_t cli = {.fd = fd, .len = 0};

    for (;;) {
        ssize_t r = recv(fd, cli.buf + cli.len, SERVIDOR_BUF_CAP - cli.len, 0);
        if (r < 0) {
            break;
        }
        if (r == 0) {
            break;
        }
        cli.len += (size_t)r;
        deserializar_mensaje(&cli, -1, logger);
        if (cli.fd < 0) {
            return NULL;
        }
    }

    cerrar_conexion(&cli, -1, logger);
    return NULL;
}

static void *hilo_aceptador(void *arg) {
    km_servidor_multihilo_t *srv = arg;

    while (g_corriendo) {
        struct pollfd p = {.fd = srv->fd_escucha, .events = POLLIN, .revents = 0};
        int pr = poll(&p, 1, POLL_ESCUCHA_MS);
        if (pr < 0) {
            if (errno == EINTR) {
                continue;
            }
            log_error(srv->logger, "poll (aceptador): %s", strerror(errno));
            break;
        }
        if (!g_corriendo) {
            break;
        }
        if (pr == 0) {
            continue;
        }
        if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            break;
        }
        if (!(p.revents & POLLIN)) {
            continue;
        }

        for (;;) {
            int cfd = accept(srv->fd_escucha, NULL, NULL);
            if (cfd < 0) {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                log_error(srv->logger, "accept: %s", strerror(errno));
                break;
            }

            log_info(srv->logger, "Conexión aceptada (FD %d); creando hilo de atención", cfd);

            cliente_hilo_args_t *wa = malloc(sizeof(*wa));
            if (wa == NULL) {
                log_error(srv->logger, "malloc args hilo cliente");
                close(cfd);
                continue;
            }
            wa->fd = cfd;
            wa->logger = srv->logger;

            pthread_t thr;
            if (!crear_hilo_detach(&thr, hilo_atencion_cliente, wa, "atencion_cliente", srv->logger,
                                   srv->logger)) {
                free(wa);
                close(cfd);
            }
        }
    }

    log_info(srv->logger, "Hilo aceptador finalizado");
    return NULL;
}

bool km_servidor_multihilo_inicializar(t_log *logger, t_config *cfg, km_servidor_multihilo_t **out) {
    *out = NULL;
    g_corriendo = 1;

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = manejar_senyal;
    sigemptyset(&sa.sa_mask);
    if (sigaction(SIGINT, &sa, NULL) != 0 || sigaction(SIGTERM, &sa, NULL) != 0) {
        log_error(logger, "No se pudieron registrar señales");
        return false;
    }

    if (!config_has_property(cfg, "PORT")) {
        log_error(logger, "Falta PORT en configuración");
        return false;
    }

    int puerto = config_get_int_value(cfg, "PORT");
    char puerto_str[16];
    snprintf(puerto_str, sizeof(puerto_str), "%d", puerto);

    int fd_escucha = abrir_conexion_escucha(puerto_str);
    if (fd_escucha < 0) {
        log_error(logger, "No se pudo abrir el puerto %d", puerto);
        return false;
    }

    km_servidor_multihilo_t *srv = calloc(1, sizeof(*srv));
    if (srv == NULL) {
        log_error(logger, "calloc servidor");
        close(fd_escucha);
        return false;
    }

    srv->fd_escucha = fd_escucha;
    srv->logger = logger;
    srv->aceptador_creado = false;

    log_info(logger, "Inicializando servidor multihilo en puerto %d", puerto);

    if (pthread_create(&srv->hilo_aceptador, NULL, hilo_aceptador, srv) != 0) {
        log_error(logger, "No se pudo crear el hilo aceptador");
        close(fd_escucha);
        free(srv);
        return false;
    }
    srv->aceptador_creado = true;
    log_info(logger, "Hilo aceptador en ejecución (escucha activa)");

    *out = srv;
    return true;
}

void km_servidor_multihilo_esperar(km_servidor_multihilo_t *srv) {
    (void)srv;
    struct timespec ts = {.tv_sec = 0, .tv_nsec = 100000000};
    while (g_corriendo) {
        nanosleep(&ts, NULL);
    }
}

void km_servidor_multihilo_finalizar(km_servidor_multihilo_t *srv) {
    if (srv == NULL) {
        return;
    }

    g_corriendo = 0;

    if (srv->aceptador_creado) {
        pthread_join(srv->hilo_aceptador, NULL);
    }

    if (srv->fd_escucha >= 0) {
        close(srv->fd_escucha);
        srv->fd_escucha = -1;
    }

    free(srv);
}
