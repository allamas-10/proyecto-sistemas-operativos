#ifndef CICLO_H
#define CICLO_H

#include <utils/protocolos.h>
#include <commons/log.h>
extern t_log* logger;

typedef enum {
    NOOP,
    SET,
    SUM,
    SUB,
    JNZ,
    COPY_MEM,
    MOV_IN,
    MOV_OUT,
    MUTEX_CREATE,
    MUTEX_LOCK,
    MUTEX_UNLOCK,
    MEM_ALLOC,
    MEM_FREE,
    SLEEP,
    STDOUT,
    STDIN,
    INIT_PROC,
    INST_EXIT, 
} t_tipo_instruccion; //acordarse de ver porque EXIT puede entrar en conflicto

typedef struct {
    t_tipo_instruccion tipo;
    char* params[4]; //es la máxima cantidad de parametros que tienen las instrucciones en el enunciado (en realidad son 2, pero para asegurar)
    int num_params;
} t_instruccion;

char*        fetch(t_pcb* pcb, int fd_memory); 
t_instruccion decode(char* linea);
void         execute(t_instruccion inst, t_pcb* pcb, int fd_scheduler);
void         check_interrupt(t_pcb* pcb, int fd_scheduler);

#endif
