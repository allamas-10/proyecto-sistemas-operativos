#ifndef CICLO_H
#define CICLO_H

#include <utils/protocolos.h>
#include <commons/log.h>
extern t_log* logger;

// Se le asigna un valor por el orden en que se encuentran
typedef enum {
    NOOP, // = 0
    SET, // = 1
    SUM, // = 2 (así sucesivamente)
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
    EXIT,
    INST_INVALIDA // instrucción no reconocida o fetch vacío: el proceso vuelve por SEG_FAULT
} t_tipo_instruccion; //acordarse de ver porque EXIT puede entrar en conflicto

typedef struct {
    t_tipo_instruccion tipo;
    char* params[4]; //es la máxima cantidad de parametros que tienen las instrucciones en el enunciado (en realidad son 2, pero para asegurar)
    int num_params;
} t_instruccion;


typedef enum {
    CONTINUAR,
    CONTINUAR_SIN_PC,  // la instrucción ya modificó el PC
    SYSCALL,
    ERROR
} t_resultado_execute;

typedef enum {
    MOTIVO_INTERRUPCION,
    MOTIVO_SYSCALL,
    MOTIVO_EXIT,
    MOTIVO_SEG_FAULT
} t_motivo_salida;

typedef struct {
    t_motivo_salida motivo;
    t_instruccion   inst;
} t_resultado_ciclo;


typedef struct {
    void*    ptr;
    uint32_t tamanio;
} t_registro_ref;
// Función auxiliar: resuelve el puntero y tamaño de un registro por nombre
t_registro_ref obtener_registro(t_registros* regs, char* nombre); // Obtener el valor de dentro del registro


char*               fetch(uint32_t pid, t_registros* regs, int fd_memory);
t_instruccion       decode(char* linea);
t_resultado_execute execute(t_instruccion inst, t_registros* regs);
int                 check_interrupt(int fd_scheduler);
t_resultado_ciclo   ciclo_instruccion(uint32_t pid, t_registros* regs, int fd_memory, int fd_scheduler);
#endif
