#include <stdio.h>
#include <stdlib.h>
#include "inicializacion/inicializacion_IO.h"


int main(int argc, char* argv[]) {
    if (argc < 3){
        printf("Uso: %s [Archivo config] y [Tipo]\n", argv[0]);
        return 1;
    }
    
    t_config *config = NULL;
    t_log *logger = NULL;
     
    io_inicializar(argv[1],&config,&logger);

















    log_info(logger, "Finalizando módulo IO");
    io_finalizar(config,logger);
    return 0;
}
