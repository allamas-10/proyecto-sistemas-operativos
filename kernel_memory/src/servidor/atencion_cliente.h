#ifndef ATENCION_CLIENTE_H_
#define ATENCION_CLIENTE_H_

#include <commons/config.h>
#include <commons/log.h>

/**
 * Tras `accept`, realiza handshake (`recibir_handshake` + `enviar_ack`),
 * identifica el módulo y delega en el bucle de atención correspondiente.
 */
void km_procesar_conexion_cliente(int fd, t_log *logger, t_config *cfg);

#endif
