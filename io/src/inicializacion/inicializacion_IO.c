#include "inicializacion_IO.h"// su propio header
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <utils/protocolos.h>



void io_inicializar(char* ruta_config, t_config** config, t_log** logger){
*config = config_create(ruta_config);
    if(*config == NULL){
        printf("No se pudo abrir el archivo de config %s\n", ruta_config);
        return;
    }

    char* nivel_log = config_get_string_value(*config,"LOG_LEVEL");
    if(nivel_log == NULL){
        printf("Falta LOG_LEVEL en el archivo .config\n");
        return;
    }
    
    t_log_level nivel = log_level_from_string(nivel_log);

    *logger = log_create("io.log","IO",true,nivel);      // CREO LOGGER
    if(*logger == NULL){
        printf("Error al crear log\n");
        return;
    }
    log_info(*logger, "## Config y logger inicializados correctamente.");
}


void io_finalizar(t_config *config, t_log *logger) {
    if (logger != NULL) {
        log_destroy(logger);
    }
    if (config != NULL) {
        config_destroy(config);
    }
}

io_tipo io_obtener_tipo(char* tipo_str, t_log* logger) {
    if (strcmp(tipo_str, "SLEEP") == 0)
        return IO_SLEEP;
    else if (strcmp(tipo_str, "STDIN") == 0)
        return IO_STDIN;
    else if (strcmp(tipo_str, "STDOUT") == 0)
        return IO_STDOUT;
    else {
        log_error(logger, "Tipo de operacion invalido: %s", tipo_str);
        return -1;
    }
}










