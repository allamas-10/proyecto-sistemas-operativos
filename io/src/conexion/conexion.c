 
    
   #include "conexion.h"
   #include <utils/hello.h>
   #include <stdio.h>
   #include <unistd.h>
   #include <utils/protocolos.h>
   
   int conectar_kernel_scheduler(char* ip, int puerto, t_log* logger,io_tipo tipo){
    char puerto_str[6];
    snprintf(puerto_str,sizeof(puerto_str),"%d",puerto);   // Convierto INT a array de chars   puerto_str = "8101"

    int socket_ks = crear_conexion(ip, puerto_str);   // creo socket y corroboro que no tire error
    if(socket_ks < 0){
        log_error(logger,"No se pudo conectar al Kernel Scheduler\n");
        return -1;
    }
    log_info(logger,"## Conectado a Kernel Scheduler");

    op_code cod_op = OP_IO;

    send(socket_ks,&cod_op,sizeof(cod_op),0);
    int32_t resultado;
    recv(socket_ks,&resultado,sizeof(int32_t),MSG_WAITALL);
    if(resultado == -1){
        printf("Error, en handshake con Kernel Scheduler");
        return -1;
    }
    log_info(logger, "Handshake completado ");
    
    send(socket_ks, &tipo, sizeof(tipo), 0);

    return socket_ks;
   }