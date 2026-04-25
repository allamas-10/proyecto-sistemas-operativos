#include <utils/hello.h>
#include "memory_stick.h"

int main(int argc, char* argv[]) {

    iniciar_config(argv[1]);
    iniciar_logger();

    conectar_a_kernel_memory();

    iniciar_servidor_memory_stick();

    terminar_programa();

    return EXIT_SUCCESS;
}
