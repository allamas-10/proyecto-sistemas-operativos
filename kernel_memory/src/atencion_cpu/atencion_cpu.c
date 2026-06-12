#include "atencion_cpu.h"

#include "contexto_proceso/contexto_proceso.h"
#include "memoria/km_segmentos.h"
#include "memoria/km_sticks.h"

#include <utils/hello.h>

#include <sys/socket.h>
#include <unistd.h>

void km_atencion_cpu_actualizar_registros(uint32_t pid, t_registros regs, t_log *logger) {
    km_actualizar_registros_contexto(pid, regs, logger);
}

static int enviar_traduccion_error(int fd) {
    uint32_t cant = 0;
    return enviar_uint32(fd, cant);
}

static int enviar_traduccion_multi(int fd, t_tramo_stick *tramos, uint32_t cant, t_log *logger) {
    if (tramos == NULL || cant == 0) {
        return enviar_traduccion_error(fd);
    }

    if (enviar_uint32(fd, cant) != 0) {
        return -1;
    }

    for (uint32_t i = 0; i < cant; i++) {
        if (send(fd, tramos[i].ip, INET_ADDRSTRLEN, 0) <= 0 ||
            send(fd, tramos[i].port, 8, 0) <= 0 ||
            enviar_uint32(fd, tramos[i].offset) != 0 ||
            enviar_uint32(fd, tramos[i].tam) != 0) {
            return -1;
        }
        log_info(logger, "## TRADUCIR tramo[%u]: %s:%s offset=%u tam=%u",
                 i, tramos[i].ip, tramos[i].port, tramos[i].offset, tramos[i].tam);
    }

    return 0;
}

int km_atencion_cpu_responder_traduccion(int fd, uint32_t pid, uint32_t dir_logica, uint32_t tam,
                                         uint32_t segment_max_size, t_log *logger) {
    uint32_t dir_fisica = 0;
    int ok = km_segmentos_traducir(pid, dir_logica, tam, segment_max_size, &dir_fisica, logger);
    if (ok != 0) {
        log_warning(logger, "TRADUCIR: SEG_FAULT pid=%u dir_logica=%u tam=%u", pid, dir_logica, tam);
        return enviar_traduccion_error(fd);
    }

    if (km_sticks_rango_valido(dir_fisica, tam, logger) != 0) {
        log_warning(logger, "TRADUCIR: rango físico inválido pid=%u dir_fisica=%u tam=%u",
                    pid, dir_fisica, tam);
        return enviar_traduccion_error(fd);
    }

    uint32_t cant = 0;
    t_tramo_stick *tramos = km_sticks_descomponer_rango(dir_fisica, tam, &cant, logger);
    if (tramos == NULL || cant == 0) {
        free(tramos);
        return enviar_traduccion_error(fd);
    }

    log_info(logger, "## TRADUCIR: pid=%u dir_logica=%u → fisica=%u tam=%u tramos=%u",
             pid, dir_logica, dir_fisica, tam, cant);

    int rc = enviar_traduccion_multi(fd, tramos, cant, logger);
    free(tramos);
    return rc;
}
