#ifndef ESTRUCTURAS_H_
#define ESTRUCTURAS_H_

#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <semaphore.h>
#include <pthread.h>
#include <commons/collections/list.h>
#include <utils/hello.h>
#include <commons/log.h>


typedef enum { NEW, READY, EXEC, BLOCK, EXIT, SUSP_READY, SUSP_BLOCK } t_estado;

typedef struct{
    uint32_t pid;
    bool en_syscall_memoria;
    bool interrupcion_pendiente;
    bool interrupcion_enviada;
    uint32_t id_bloqueo_actual;
    time_t tiempo_en_susp_ready;
    t_estado estado;
    uint32_t prioridad_original;
    uint32_t prioridad_actual;
    sem_t sem_espera_memoria;
    pthread_mutex_t mutex_interrupcion;
    bool entra_en_memoria;
    uint32_t id_rafaga;
    // true si Kernel Memory respondió que el MEM_ALLOC quedó en espera de espacio
    bool alloc_en_espera;
} t_pcb;

typedef struct{
    t_pcb* pcb;
    uint32_t id_bloqueo;
    int socket_memory;
    t_log* logger;
} t_args_suspension;


#endif