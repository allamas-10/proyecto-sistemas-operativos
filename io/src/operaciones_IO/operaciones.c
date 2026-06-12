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
    printf("## PID: %d - Ingrese %d caracteres:\n", pid, tam);
    fflush(stdout);

    // Leemos la línea completa del teclado (hasta Enter), sin importar su largo
    char* linea = NULL;
    size_t cap = 0;
    ssize_t leidos = getline(&linea, &cap, stdin);
    if (leidos < 0) {
        leidos = 0; // EOF: se envía todo en '\0'
    }
    // Recortar el '\n' final
    if (leidos > 0 && linea[leidos - 1] == '\n') {
        linea[--leidos] = '\0';
    }

    // Enunciado: si la cadena es mayor al tamaño se corta; si es menor se
    // completa con '\0' hasta alcanzar el límite.
    char* buffer = malloc((size_t)tam);
    memset(buffer, '\0', tam);
    size_t copiar = (size_t)leidos < tam ? (size_t)leidos : tam;
    if (linea != NULL && copiar > 0) {
        memcpy(buffer, linea, copiar);
    }
    free(linea);

    // El scheduler espera: [OP_FIN_CON_DATOS][uint32 size][datos]
    t_buffer* paquete = buffer_create(tam);
    buffer_add(paquete, buffer, tam);
    enviar_paquete(socket_ks, OP_FIN_CON_DATOS, paquete);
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
    op_code fin = OP_FIN;
    send(socket_ks, &fin, sizeof(op_code), 0);
    log_info(logger,"## PID: %d - Fin de IO",pid);
}