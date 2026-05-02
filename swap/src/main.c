#include <utils/hello.h>

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
    char *ip = "127.0.0.1";
    char *puerto = "3000";

    if (argc >= 2) {
        ip = argv[1];
    }
    if (argc >= 3) {
        puerto = argv[2];
    }

    int fd = crear_conexion(ip, puerto);
    if (fd < 0) {
        fprintf(stderr, "SWAP: no se pudo conectar a Kernel Memory en %s:%s\n", ip, puerto);
        return EXIT_FAILURE;
    }

    if (enviar_handshake(fd, OP_SWAP) < 0) {
        fprintf(stderr, "SWAP: error en handshake con Kernel Memory\n");
        close(fd);
        return EXIT_FAILURE;
    }

    fprintf(stderr, "SWAP: handshake OP_SWAP enviado correctamente\n");

    close(fd);
    return EXIT_SUCCESS;
}
