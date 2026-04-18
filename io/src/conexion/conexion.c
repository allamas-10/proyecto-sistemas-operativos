 
    
   #include "conexion.h"
   #include <utils/hello.h>
   #include <stdio.h>
   #include <unistd.h>
   
   
   int conectar_kernel_scheduler(char* ip, int puerto, t_log* logger){
    char puerto_str[6];
    snprintf(puerto_str,sizeof(puerto_str),"%d",puerto);   // Convierto INT a array de chars   puerto_str = "8101"

    int socket_ks = crear_conexion(ip, puerto_str);   // creo socket y corroboro que no tire error
    if(socket_ks < 0){
        log_error(logger,"No se pudo conectar al Kernel Scheduler\n");
        return -1;
    }
    log_info(logger,"## Conectado a Kernel Scheduler");

    
    int32_t handshake;
    send(socket_ks,&handshake,sizeof(int32_t),0);
    recv(socket_ks,&handshake,sizeof(int32_t),MSG_WAITALL);
    if(handshake == -1){
        printf("Error, en handshake con Kernel Scheduler");
        return -1;
    }
    log_info(logger, "handshake completado ");

    close(socket_ks);

    return 1;

   }