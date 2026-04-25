#include "servidor.h"
volatile sig_atomic_t seguir_corriendo = 1;

void sc_servidor_espera(int fd_escucha, int fd_kernelmemory, t_log* log_sc, t_config* config_sc){

    while(seguir_corriendo){

        //Compilamos los argumentos para luego pasarlos al hilo
        atender_cliente_args* args = malloc(sizeof(atender_cliente_args));
        args->fd_cliente = accept(fd_escucha, NULL, NULL);
        args->fd_kernelmemory = fd_kernelmemory;
        args->log_sc = log_sc;
        args->config_sc = config_sc;

        if(args->fd_cliente != -1){
            pthread_t hilo_cliente;

            pthread_create(&hilo_cliente, NULL, (void*) atender_cliente, args);

            pthread_detach(hilo_cliente);
        }
        else{
            free(args);
        }
    }

    return;
}

void capturar_sigint(int señal){
    seguir_corriendo = 0;
}

void atender_cliente(void* args){

    atender_cliente_args* temp_args = (atender_cliente_args*)args;
    int socket_cliente = temp_args->fd_cliente;
    int socket_memory = temp_args->fd_kernelmemory;
    t_log* logger = temp_args->log_sc;
    t_config* config = temp_args->config_sc;
    free(args);

    op_code cod_op;

    //Recibimos el handshake para luego evaluarlo
    if(recv(socket_cliente, &cod_op, sizeof(op_code), MSG_WAITALL) <= 0){

        log_error(logger, "Error al recibir el handshake");
        close(socket_cliente);
        return;
    }
    int32_t resultOk = 0;
    int32_t resultError = -1;

    switch (cod_op)
    {
    case OP_CPU:
    
        send(socket_cliente, &resultOk, sizeof(int32_t), 0);
        gestionar_cpu(socket_cliente, socket_memory, logger, config, cod_op);
        break;
    case OP_IO:

        send(socket_cliente, &resultOk, sizeof(int32_t), 0);
        gestionar_io(socket_cliente, socket_memory, logger, cod_op);
        break;
    default:

        log_error(logger, "error: codigo de operacion desconocida");
        send(socket_cliente, &resultError, sizeof(resultError), 0);
        close(socket_cliente);
        break;
    }
    return;
}

void gestionar_cpu(int socket, int socket_memory, t_log* logger, t_config* config, op_code cod_op){
    log_info(logger, "## CPU %d Conectada", socket);

    if(recv(socket, &cod_op, sizeof(cod_op), MSG_WAITALL) <= 0){
        log_warning(logger, "Un modulo se desconecto cerrando el socket %d\n", socket);

        close(socket);
        return;
    }
}

void gestionar_io(int socket, int socket_memory, t_log* logger, op_code cod_op){
    log_info(logger, "## Interfaz de IO conectada");

    if(recv(socket, &cod_op, sizeof(cod_op), MSG_WAITALL) <= 0){
        log_warning(logger, "Un modulo se desconecto cerrando el socket %d\n", socket);

        close(socket);
        return;
    }
}