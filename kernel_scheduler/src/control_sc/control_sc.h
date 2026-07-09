
#ifndef CONTROL_SC_H_
#define CONTROL_SC_H_

#include <utils/protocolos.h>
#include <comunicacion_memoria/comunicacion_memoria.h>
#include <commons/config.h>
#include <stdio.h>
#include <unistd.h>
#include <commons/string.h>
#include "estructuras.h"

extern t_list* cola_NEW;
extern t_list* cola_READY;
extern t_list* cola_EXIT;
extern t_list* lista_cpus;
extern t_list* lista_ejecuciones;
extern t_list* lista_interfaces_conectadas;
extern t_list* lista_global_mutex;
extern t_list* lista_susp_ready;
extern t_list* lista_procesos_global;
extern t_list* lista_espera_creacion;
extern t_list* lista_espera_memoria;

extern pthread_mutex_t mutex_NEW;
extern pthread_mutex_t mutex_READY;
extern pthread_mutex_t mutex_EXIT;
extern pthread_mutex_t mutex_lista_cpus;
extern pthread_mutex_t mutex_ejecuciones;
extern pthread_mutex_t mutex_lista_interfaces;
extern pthread_mutex_t mutex_lista_global_mutex;
extern pthread_mutex_t mutex_socket_memoria;
extern pthread_mutex_t mutex_lista_susp_ready;
extern pthread_mutex_t mutex_lista_procesos_global;
extern pthread_mutex_t mutex_espera_creacion;
extern pthread_mutex_t mutex_espera_memoria;
extern pthread_mutex_t mutex_dessuspension;

extern sem_t sem_procesos_new;
extern sem_t sem_procesos_ready;
extern sem_t sem_cpus_libres;
extern sem_t sem_procesos_exit;
extern sem_t sem_cpus_desalojadas;
extern sem_t sem_fin_compactacion;

extern char* algoritmo_global;
extern int tiempo_para_suspender;
extern bool compactacion_en_curso;


bool consultar_espacio_a_memoria(int socket_memory, t_pcb* pcb);

extern t_pcb* pcb_en_exe;
extern pthread_mutex_t mutex_EXEC;

typedef struct{
    uint32_t id;
    int socket;
} t_cpu;

typedef struct{
    int nivel_prioridad;
    char* algoritmo;
    t_list* procesos;
    pthread_mutex_t mutex_cola;
} t_cola_ready;
typedef struct{
    t_log* log_sc;
    t_config* config_sc;
} corto_plazo_args;
typedef struct{
    int fd_cpu;
    uint32_t pid_a_monitorear;
    int valor_quantum;
    t_log* log_sc;
    uint32_t id_rafaga;
} t_args_quantum;

typedef struct{
    int socket_memory;
    t_log* logger;
} t_args_susp;
typedef struct{
    int socket_cpu;
    uint32_t cpu_id;
    t_pcb* pcb;
} t_ejecucion;

typedef struct{
    char* nombre;
    int tomado;
    t_pcb* duenio;
    t_list* bloqueados;
    pthread_mutex_t mutex_instancia;
} t_kernel_mutex;

typedef struct{
    int socket;
    io_tipo tipo;
    t_list* procesos_bloqueados;
    pthread_mutex_t mutex_cola;
    char* dato_compartido;
    sem_t sem_espera_memoria;
} t_interfaz_io;

typedef struct{
    t_pcb* pcb;
    uint32_t tiempo;
    uint32_t tam;
    uint32_t dir;
} t_peticion_io;

bool iniciar_sc(char* ruta_config, t_config** config_sc, t_log** log_sc);
void finalizar_sc(t_config** config_sc, t_log** log_sc, int fd_escucha, int fd_kernelmemory);
t_pcb* crear_pcb(uint32_t pid, uint32_t prioridad, t_log* logger);
void iniciar_planificador();
void iniciar_estructuras(t_config* config_sc);
void crear_proceso_inicial(char* path_inicial, int fd_kernelmemory, t_log* logger);
void manejar_creacion_proceso_syscall(char* path, uint32_t prioridad, int socket_memory, t_log* logger);

typedef struct {
    int socket_memory;
    t_log *logger;
} t_finalizador_args;

void* hilo_largo_plazo(void* args);
void* hilo_corto_plazo(void* args);
void* hilo_cronometro_suspension(void* args);
void* hilo_finalizador(void* args);

t_pcb* planificar_segun_algoritmo(char* algoritmo);
t_cpu* obtener_cpu_libre();
void iniciar_hilo_quantum(t_pcb* pcb, int socket_actual, int valor_quantum, t_log* log_sc, uint32_t id_rafaga);
void registrar_ejecucion(t_cpu* cpu, t_pcb* pcb);
void borrar_ejecucion(int socket, uint32_t pid);
t_pcb* obtener_pcb_ejecucion(int socket);
bool existe_en_lista(int socket, uint32_t pid);
void manejar_retorno_proceso(t_pcb* pcb, op_code motivo, t_log* logger, t_buffer* buffer, int socket_memory);
void bloquear_proceso_en_interfaz(t_pcb* pcb, uint32_t tiempo, uint32_t tam, uint32_t dir, io_tipo tipo_buscado, t_log* logger, int socket_memory);
t_interfaz_io* buscar_interfaz_por_tipo(io_tipo tipo_buscado);
void enviar_peticion_a_io_externo(t_interfaz_io* interfaz, t_peticion_io* peticion, int socket_memory);

void manejar_protocolo_mutex(t_pcb* pcb, op_code operacion, char* nombre, int socket_memory, t_log* logger);
char* estado_a_string(t_estado estado);
t_kernel_mutex* buscar_mutex_por_nombre(char* nombre_buscado);

void meter_en_ready(t_pcb* pcb, t_log* logger);
void despertar_proceso(t_pcb* pcb, t_log* logger);
void actualizar_en_colas_ready(t_pcb* pcb);
void disparar_interrupcion(int socket_cpu, t_pcb* pcb_victima, t_log* logger);
bool ordenar_suspendidos_por_prioridad_y_tiempo(void* a, void* b);
void intentar_des_suspender_procesos(int socket_memory, t_log* logger);
void finalizar_proceso(t_pcb* pcb, char* motivo, t_log* logger);
void purgar_proceso_de_mutex(t_pcb* pcb_a_morir, t_log* logger);
void purgar_proceso_de_io(t_pcb* pcb_a_morir, t_log* logger);
void purgar_proceso_de_colas_estaticas(t_pcb* pcb_a_morir, t_log* logger);

void* hilo_dessuspension(void* args);
void lanzar_des_suspension_async(int socket_memory, t_log* logger);

#endif