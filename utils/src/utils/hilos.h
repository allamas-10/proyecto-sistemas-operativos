#ifndef UTILS_HILOS_H_
#define UTILS_HILOS_H_

#include <commons/log.h>
#include <pthread.h>
#include <stdbool.h>

/**
 * Crea un hilo con pthread_create y lo desacopla con pthread_detach.
 * `funcion` debe tener firma `void *f(void *arg)`.
 * Retorna false si create o detach fallan (el hilo no debe haberse lanzado o queda joinable si detach falla).
 */
bool crear_hilo_detach(pthread_t *thread, void *(*funcion)(void *), void *arg, const char *nombre,
                       t_log *logger_info, t_log *logger_error);

/**
 * Crea un hilo y hace join inmediato (bloquea hasta que termina).
 */
void crear_hilo_join(pthread_t *thread, void *(*funcion)(void *), void *arg, const char *nombre,
                     t_log *logger_info, t_log *logger_error);

#endif
