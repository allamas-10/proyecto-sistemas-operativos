#include "operaciones.h"
#include <stdio.h>
#include <stdlib.h>


void ejecutar_sleep(int socket_ks, t_log* logger){

   uint32_t size = sizeof(uint32_t) * 2;  // pid + tiempo = 8 bytes
    t_buffer* buf = buffer_create(size);
    recv(socket_ks, buf->stream, size, MSG_WAITALL);
    uint32_t pid = buffer_read_uint32(buf);
    uint32_t ms = buffer_read_uint32(buf);
    buffer_destroy(buf);


    log_info(logger, "## PID: %d - Inicio de IO",pid);
    log_info (logger,"## PID: %d - Haciendo sleep por %d milisegundos.",pid,ms);
    usleep(ms * 1000);
    
    op_code fin = OP_FIN;
    send(socket_ks, &fin, sizeof(op_code), 0);
    log_info(logger,"## PID: %d - Fin de IO",pid);
    
}
void ejecutar_stdin(int socket_ks, t_log* logger){
    uint32_t size = sizeof(uint32_t) * 2;
    t_buffer* buf = buffer_create(size);

    recv(socket_ks, buf->stream, size, MSG_WAITALL);

    uint32_t pid = buffer_read_uint32(buf);
    uint32_t tam = buffer_read_uint32(buf);
    buffer_destroy(buf);

     log_info(logger, "## PID: %d - Inicio de IO",pid);
   
    log_info(logger, "## PID: %d - Ingrese %d caracteres:", pid, tam);

    char* buffer = malloc((size_t)tam);   //creo buffer donde se guardo lo que tipea por teclado
    memset(buffer, '\0', tam);  // si fgets no lee nada (EOF/error), el buffer queda relleno de \0
    if(fgets(buffer, tam, stdin) != NULL){
        int lenght = strlen(buffer);    // chequeo si la longitud es mas chica del size -> lleno con \0
        if(lenght < tam){
            memset(buffer + lenght, '\0',tam - lenght);
        }
    }


     t_buffer* paquete = buffer_create(tam);  // creo paquete 
           // agrego direccion y input
    buffer_add(paquete, buffer, tam);
    send(socket_ks,paquete->stream,paquete->size,0);
    buffer_destroy(paquete);
    free(buffer);
    op_code fin = OP_FIN;  // lE aviso que termino
    send(socket_ks, &fin, sizeof(op_code), 0);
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
    op_code fin = OP_FIN;
    send(socket_ks, &fin, sizeof(op_code), 0);
    log_info(logger,"## PID: %d - Fin de IO",pid);
}