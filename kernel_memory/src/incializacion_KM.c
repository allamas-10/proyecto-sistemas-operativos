#include <utils/hello.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char* argv[]) {
    if (argc < 2){
        printf("Uso %s [Archivo config]\n", argv[0]);
        return -1;
    }
    printf("Iniciando Kernel Memory con config: %s\n", argv[1]);
    
    return 0;
}
