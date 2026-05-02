#include "servidor.h"

#include "atencion_cliente.h"

#include <commons/config.h>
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

#define POLL_ESCUCHA_MS 200

typedef struct {
    int fd;
    t_log *logger;
    t_config *cfg;
} cliente_hilo_args_t;

struct km_servidor_multihilo {
    int fd_escucha;
    t_log *logger;
    t_config *cfg;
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

static void *hilo_atencion_cliente(void *arg) {
    cliente_hilo_args_t *wa = arg;
    int fd = wa->fd;
    t_log *logger = wa->logger;
    t_config *cfg = wa->cfg;
    free(wa);

    socket_bloqueante(fd);
    km_procesar_conexion_cliente(fd, logger, cfg);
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
            wa->cfg = srv->cfg;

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
    srv->cfg = cfg;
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
