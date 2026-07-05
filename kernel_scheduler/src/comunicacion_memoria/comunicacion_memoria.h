#ifndef COMUNICACION_MEMORIA_H_
#define COMUNICACION_MEMORIA_H_

#include <utils/protocolos.h>
#include <commons/log.h>
#include <utils/hello.h>
#include <control_sc/control_sc.h>

typedef struct{
    t_log* log_sc;
    int socket;
} kernel_memory_args;


void notificar_creacion_a_memoria(int socket, uint32_t pid, char* path);
void* hilo_escucha_memoria(void* args);

void pedir_lectura_a_memoria(int socket_memory, uint32_t pid, uint32_t dir, uint32_t tam);
void solicitar_escritura_a_memoria(int socket_memory, uint32_t pid, uint32_t dir_logica, uint32_t tam, char* texto_a_escribir);

/** Reenvía a Kernel Memory un paquete ya recibido (op + buffer con payload completo). */
void reenviar_paquete_a_memoria(int socket_memory, op_code op, uint32_t pid, uint32_t id_segmento);

bool consultar_espacio_a_memoria(int socket_memory, t_pcb* pcb);

#endif