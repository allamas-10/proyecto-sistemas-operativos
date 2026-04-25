#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "conexion/conexion.h"
#include "inicializacion/inicializacion_IO.h"


int main(int argc, char* argv[]) {
    if (argc < 3){
        printf("Uso: %s [Archivo config] y [Tipo]\n", argv[0]);
        return 1;
    }
    
    t_config *config = NULL;
    t_log *logger = NULL;
     
    io_inicializar(argv[1],&config,&logger);




    log_info(logger,"## Obtengo IP e PUERTO del archivo .config");
    int puerto = config_get_int_value(config,"PUERTO_KERNEL_SCHEDULER");   // Leo del archivo el puerto y la ip
    char* ip = config_get_string_value(config,"IP_KERNEL_SCHEDULER"); 
    
    int socket_ks = conectar_kernel_scheduler(ip,puerto,logger);
            // Creo el socket y lo conecto












    log_info(logger, "Finalizando módulo IO");
    close(socket_ks);
    io_finalizar(config,logger);
    return 0;
}
