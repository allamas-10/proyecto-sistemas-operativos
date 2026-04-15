 
    
   #include "conexion.h"
   #include <utils/hello.h>
   #include <stdio.h>

   int conectar_kernel_scheduler(char* ip, int puerto, t_log* logger){
    char puerto_str[6];
    snprintf(puerto_str,sizeof(puerto_str),"%d",puerto);   // Convierto INT a array de chars   puerto_str = "8101"

    int socket_ks = crear_conexion(ip, puerto_str);   // creo socket y corroboro que no tire error
    if(socket_ks < 0){
        log_error(logger,"No se pudo conectar al Kernel Scheduler\n");
        return -1;
    }
    log_info(logger,"## Conectado a Kernel Scheduler");

    return socket_ks;

   }