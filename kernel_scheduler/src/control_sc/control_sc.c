#include "control_sc.h"

bool iniciar_sc(char* ruta_config, t_config** config_sc, t_log** log_sc){

    *config_sc = config_create(ruta_config);
    if(*config_sc == NULL){
        fprintf(stderr, "No se ha podido abrir la ruta de configuracion %s\n", ruta_config);
        return false;
    }

    char* level_log = config_get_string_value(*config_sc, "LOG_LEVEL");

    if(level_log == NULL){
        fprintf(stderr, "No se ha encontrado el valor del LOG_LEVEL");
        config_destroy(*config_sc);
        return false;
    }

    t_log_level nivel = log_level_from_string(level_log);

    if(nivel == (t_log_level)-1){
        fprintf(stderr, "El valor añadido al LOG_LEVEL es invalido %s\n", level_log);
        config_destroy(*config_sc);
        return false;
    }

    *log_sc = log_create("kernel_scheduler.log", "kernel_scheduler", true, nivel);
    if(*log_sc == NULL){
        fprintf(stderr, "no se pudo crear el logger\n");
        config_destroy(*config_sc);
        return false;
    }

    return true;
}

void finalizar_sc(t_config** config_sc, t_log** log_sc, int fd_escucha, int fd_kernelmemory){

    close(fd_kernelmemory);
    close(fd_escucha);
    log_destroy(*log_sc);
    config_destroy(*config_sc);

    return;
}