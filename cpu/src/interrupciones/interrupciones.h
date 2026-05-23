#ifndef INTERRUPCIONES_H
#define INTERRUPCIONES_H

#include <pthread.h> 
#include <semaphore.h>
#include <stdint.h>

extern int hay_interrupcion;
extern pthread_mutex_t mutex_interrupcion;

typedef struct {
    int fd_scheduler;
    // Para interrupciones
    int hay_interrupcion;
    pthread_mutex_t mutex_interrupcion;
    // Para despacho
    uint32_t pid_a_ejecutar;
    sem_t sem_proceso_listo;
} t_args_hilo_scheduler;

void* escuchar_scheduler(void* args);



#endif