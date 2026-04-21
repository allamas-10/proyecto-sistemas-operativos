#include "operaciones.h"
#include <stdio.h>
#include <stdlib.h>


void ejecutar_sleep(int socket_ks, t_log* logger){
    int ms;
    recv(socket_ks,&ms,sizeof(ms),MSG_WAITALL);
    usleep(ms * 1000);
}
void ejecutar_stdin(int socket_ks, t_log* logger){
    uint32_t size;
    uint32_t direccion;
    recv(socket_ks,&size,sizeof(size),MSG_WAITALL);
    recv(socket_ks,&direccion,sizeof(direccion),MSG_WAITALL);

    char buffer[size];    //creo buffer donde se guardo lo que tipea por teclado
    fgets(buffer,size,stdin);   // leo linea que tipeo
    int lenght = strlen(buffer);    // chequeo si la longitud es mas chica del size -> lleno con \0 
    if(lenght < size){
        memset(buffer + lenght, '\0',size - lenght);
    }
     t_buffer* paquete = buffer_create(sizeof(uint32_t) + size);  // creo paquete 
    buffer_add(paquete,&direccion,sizeof(direccion));        // agrego direccion y input
    buffer_add(paquete, buffer, size);
    send(socket_ks,paquete->stream,paquete->size,0);

}

void ejecutar_stdout(int socket_ks, t_log* logger){
    uint32_t direccion;
    uint32_t size;
    recv(socket_ks,&size,sizeof(size),MSG_WAITALL);
    recv(socket_ks,&direccion,sizeof(direccion),MSG_WAITALL);
    char* buffer = malloc(size);
    recv(socket_ks,buffer,size,MSG_WAITALL);
    printf("%.*s\n",size, buffer);
    free(buffer);
}