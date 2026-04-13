#include <utils/hello.h>

void saludar(char* quien) {
    printf("Hola desde %s!!\n", quien);
}
int iniciar_servidor(char *puerto){
    int err;

    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    err = getaddrinfo(NULL, puerto, &hints, &server_info);

    int fd_escucha = socket(server_info->ai_family, server_info->ai_socktype, server_info->ai_protocol);

    int opt = 1;
    setsockopt(fd_escucha, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    err = bind(fd_escucha, server_info->ai_addr, server_info->ai_addrlen);

    err = listen(fd_escucha, SOMAXCONN);

    freeaddrinfo(server_info);

    return fd_escucha;
}
int crear_conexion(char *ip, char *puerto){
    int err;

    struct addrinfo hints, *server_info;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    err = getaddrinfo(ip, puerto, &hints, &server_info);

    int fd_conexion = socket(server_info->ai_family, server_info->ai_socktype, server_info->ai_protocol);

    err = connect(fd_conexion, server_info->ai_addr, server_info->ai_addrlen);

    freeaddrinfo(server_info);

    return fd_conexion;
}
