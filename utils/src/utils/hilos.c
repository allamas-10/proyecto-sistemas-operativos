#include <utils/hilos.h>

bool crear_hilo_detach(pthread_t *thread, void *(*funcion)(void *), void *arg, const char *nombre,
                       t_log *logger_info, t_log *logger_error) {
    if (pthread_create(thread, NULL, funcion, arg) != 0) {
        log_error(logger_error, "Hilo \"%s\": pthread_create falló", nombre);
        return false;
    }
    log_info(logger_info, "Hilo \"%s\" creado", nombre);
    if (pthread_detach(*thread) != 0) {
        log_error(logger_error, "Hilo \"%s\": pthread_detach falló", nombre);
        return false;
    }
    log_info(logger_info, "Hilo \"%s\" detach OK", nombre);
    return true;
}

void crear_hilo_join(pthread_t *thread, void *(*funcion)(void *), void *arg, const char *nombre,
                     t_log *logger_info, t_log *logger_error) {
    if (pthread_create(thread, NULL, funcion, arg) == 0) {
        log_info(logger_info, "Hilo \"%s\" creado (join)", nombre);
        pthread_join(*thread, NULL);
    } else {
        log_error(logger_error, "Hilo \"%s\": pthread_create falló", nombre);
    }
}
