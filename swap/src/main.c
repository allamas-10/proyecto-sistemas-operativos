#include <utils/hello.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { OP_MENSAJE = 0 };

static int enviar_todo(int fd, const void *buf, size_t n) {
    const unsigned char *p = buf;
    size_t off = 0;

    while (off < n) {
        ssize_t w = send(fd, p + off, n - off, 0);
        if (w <= 0) {
            return -1;
        }
        off += (size_t)w;
    }
    return 0;
}

static int enviar_mensaje_kernel_memory(int fd, const char *texto) {
    int op = OP_MENSAJE;
    int len = (int)strlen(texto);
    if (enviar_todo(fd, &op, sizeof(op)) != 0) {
        return -1;
    }
    if (enviar_todo(fd, &len, sizeof(len)) != 0) {
        return -1;
    }
    if (len > 0 && enviar_todo(fd, texto, (size_t)len) != 0) {
        return -1;
    }
    return 0;
}

int main(int argc, char *argv[]) {
    char *ip = "127.0.0.1";
    char *puerto = "8001";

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

    if (enviar_mensaje_kernel_memory(fd, "SWAP conectado") != 0) {
        fprintf(stderr, "SWAP: error al enviar mensaje\n");
        close(fd);
        return EXIT_FAILURE;
    }

    close(fd);
    return EXIT_SUCCESS;
}
