#include "operaciones.h"
#include <stdio.h>
#include <stdlib.h>


void ejecutar_sleep(int socket_ks, t_log* logger){
    int ms;
    uint32_t pid;
    uint32_t tambuffer;
    op_code codigoOperacion;
    recv(socket_ks, &codigoOperacion, sizeof(op_code), MSG_WAITALL);
    recv(socket_ks, &tambuffer,sizeof(tambuffer), MSG_WAITALL);
    t_buffer* buffer = buffer_create(tambuffer);
    recv(socket_ks,buffer->stream,tambuffer,MSG_WAITALL);
    pid = buffer_read_uint32(buffer);
    ms = buffer_read_uint32(buffer);

    log_info(logger, "## PID: %d - Inicio de IO",pid);
    log_info (logger,"## PID: %d - Haciendo sleep por %d milisegundos.",pid,ms);
    usleep(ms * 1000);
    log_info(logger,"## PID: %d - Fin de IO",pid);
    op_code confirmacion = OP_FIN;
    send(socket_ks,&confirmacion,sizeof(int32_t),0);
    
}
void ejecutar_stdin(int socket_ks, t_log* logger){
    uint32_t pid;
    uint32_t tam;
    op_code codigooperacion;
    uint32_t tambuffer;

    // Recibir op_code + tamaño + payload
    recv(socket_ks, &codigooperacion, sizeof(op_code), MSG_WAITALL);
    recv(socket_ks, &tambuffer, sizeof(tambuffer), MSG_WAITALL);
    t_buffer* buf = buffer_create(tambuffer);
    recv(socket_ks, buf->stream, tambuffer, MSG_WAITALL);

    // Deserializar
    pid = buffer_read_uint32(buf);
    tam = buffer_read_uint32(buf);
    buffer_destroy(buf);

    log_info(logger, "## PID: %d - Inicio de IO", pid);
    log_info(logger, "## PID: %d - Ingrese %d caracteres:", pid, tam);

    // Leer del teclado, truncar o rellenar con \0
    char* contenido = malloc(tam);
    fgets(contenido, tam, stdin);
    uint32_t leido = strlen(contenido);
    if(leido < tam){
        memset(contenido + leido, '\0', tam - leido);
    }

    // Enviar datos al KS: op_code + size + bytes
    op_code datos_op = OP_STDIN_DATA;
    send(socket_ks, &datos_op, sizeof(op_code), 0);
    send(socket_ks, &tam, sizeof(uint32_t), 0);
    send(socket_ks, contenido, tam, 0);
    free(contenido);

    // Notificar fin de IO
    op_code fin = OP_FIN;
    send(socket_ks, &fin, sizeof(op_code), 0);
    log_info(logger, "## PID: %d - Fin de IO", pid);
}

void ejecutar_stdout(int socket_ks, t_log* logger){
    uint32_t size;
    uint32_t pid;
    op_code codigooperacion;
    recv(socket_ks,&codigooperacion,sizeof(codigooperacion),MSG_WAITALL);
    recv(socket_ks,&size,sizeof(size),MSG_WAITALL);
    t_buffer* buffer = buffer_create(size);
    recv(socket_ks,buffer->stream,size,MSG_WAITALL);
    pid = buffer_read_uint32;
    contenido = buffer_read_string;
     log_info(logger, "## PID: %d - Inicio de IO",pid);



    log_info(logger, "## PID: %d - %.*s", pid, size, contenido);
    printf("%.*s\n",size, contenido);
    free(buffer);
    log_info(logger,"## PID: %d - Fin de IO",pid);
}