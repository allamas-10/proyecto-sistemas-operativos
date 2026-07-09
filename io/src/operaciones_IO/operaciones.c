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

    // Se lee la línea completa y se trunca/rellena a 'tam' bytes (enunciado:
    // si es más larga se corta, si es más corta se completa con '\0').
    char* buffer = malloc((size_t)tam);
    memset(buffer, '\0', tam);
    char linea[1024];
    if(fgets(linea, sizeof(linea), stdin) != NULL){
        linea[strcspn(linea, "\n")] = '\0';
        size_t len = strlen(linea);
        if(len > tam) len = tam;
        memcpy(buffer, linea, len);
    }

    // Protocolo que espera el Kernel Scheduler para STDIN:
    // [OP_FIN_CON_DATOS][uint32 size][size bytes leídos]
    op_code fin = OP_FIN_CON_DATOS;
    send(socket_ks, &fin, sizeof(op_code), 0);
    uint32_t payload_size = tam;
    send(socket_ks, &payload_size, sizeof(uint32_t), 0);
    send(socket_ks, buffer, tam, 0);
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
    op_code fin = OP_FIN;
    send(socket_ks, &fin, sizeof(op_code), 0);
    log_info(logger,"## PID: %d - Fin de IO",pid);
}