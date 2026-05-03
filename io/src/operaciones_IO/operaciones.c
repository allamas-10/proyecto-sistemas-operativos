#include "operaciones.h"
#include <stdio.h>
#include <stdlib.h>


void ejecutar_sleep(int socket_ks, t_log* logger){
    int ms;
    uint32_t pid;
    
    recv(socket_ks, &pid, sizeof(pid), MSG_WAITALL);
    recv(socket_ks,&ms,sizeof(ms),MSG_WAITALL);
    log_info(logger, "## PID: %d - Inicio de IO",pid);
    log_info (logger,"## PID: %d - Haciendo sleep por %d milisegundos.",pid,ms);
    usleep(ms * 1000);
    log_info(logger,"## PID: %d - Fin de IO",pid);
    
}
void ejecutar_stdin(int socket_ks, t_log* logger){
    uint32_t size;
    uint32_t pid;
    
    recv(socket_ks, &pid, sizeof(pid), MSG_WAITALL);
    recv(socket_ks,&size,sizeof(size),MSG_WAITALL);
     log_info(logger, "## PID: %d - Inicio de IO",pid);
   
    log_info(logger, "## PID: %d - Ingrese %d caracteres:", pid, size);

    char* buffer = malloc((size_t)size);   //creo buffer donde se guardo lo que tipea por teclado
    fgets(buffer,size,stdin);   // leo linea que tipeo
    int lenght = strlen(buffer);    // chequeo si la longitud es mas chica del size -> lleno con \0 
    if(lenght < size){
        memset(buffer + lenght, '\0',size - lenght);
    }
     t_buffer* paquete = buffer_create(size);  // creo paquete 
           // agrego direccion y input
    buffer_add(paquete, buffer, size);
    send(socket_ks,paquete->stream,paquete->size,0);
    buffer_destroy(paquete);
    free(buffer);
    log_info(logger,"## PID: %d - Fin de IO",pid);
    

}

void ejecutar_stdout(int socket_ks, t_log* logger){
    uint32_t size;
    uint32_t pid;
    recv(socket_ks, &pid, sizeof(pid), MSG_WAITALL);
    recv(socket_ks,&size,sizeof(size),MSG_WAITALL);
     log_info(logger, "## PID: %d - Inicio de IO",pid);
    char* buffer = malloc(size);
    recv(socket_ks,buffer,size,MSG_WAITALL);
    log_info(logger, "## PID: %d - %.*s", pid, size, buffer);
    printf("%.*s\n",size, buffer);
    free(buffer);
    log_info(logger,"## PID: %d - Fin de IO",pid);
}