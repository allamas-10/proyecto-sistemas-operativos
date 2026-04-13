#include <stdio.h>
#include <stdlib.h>
#include <commons/config.h>
#include <commons/log.h>


int main(int argc, char* argv[]) {
    if (argc < 3){
        printf("Uso: %s [Archivo config] y [Tipo]\n", argv[0]);
        return 1;
    }
    
    t_config* config = config_create(argv[1]);
    if(config == NULL){
        printf("No se pudo abrir el archivo de config %s", argv[1]);
        return 0;
    }

    char* nivel = config_get_string_value(config,"LOG_LEVEL");
                  
    t_log* logger = log_create("io.log","IO",true,log_level_from_string(nivel));      // CREO LOGGER
    if(logger == NULL){
        printf("Error al crear log");
        return 0;
    }

    log_info(logger, "## Conectado al Kernel Scheduler");


    return 0;
}
