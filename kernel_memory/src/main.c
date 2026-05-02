#include "demo/demo_crear_proceso.h"
#include "inicializacion/inicializacion_km.h"
#include "servidor/servidor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char *argv[]) {
  if (argc < 2) {
    fprintf(stderr,
            "Uso: %s [archivo config]\n"
            "     %s [archivo config] --demo-crear-proceso [PID] [ruta_relativa_instrucciones]\n",
            argv[0], argv[0]);
    return EXIT_FAILURE;
  }

  t_config *cfg = NULL;
  t_log *logger = NULL;

  if (!km_inicializar(argv[1], &cfg, &logger)) {
    return EXIT_FAILURE;
  }

  bool lanzar_demo = false;
  uint32_t demo_pid = 0;
  const char *demo_ruta = NULL;

  if (argc >= 5 && strcmp(argv[2], "--demo-crear-proceso") == 0) {
    lanzar_demo = true;
    demo_pid = (uint32_t)strtoul(argv[3], NULL, 10);
    demo_ruta = argv[4];
  }

  km_servidor_multihilo_t *servidor = NULL;
  if (!km_servidor_multihilo_inicializar(logger, cfg, &servidor)) {
    km_finalizar(cfg, logger);
    return EXIT_FAILURE;
  }

  if (lanzar_demo) {
    km_demo_lanzar_cliente_crear_proceso(logger, cfg, demo_pid, demo_ruta);
  }

  km_servidor_multihilo_esperar(servidor);
  km_servidor_multihilo_finalizar(servidor);

  km_finalizar(cfg, logger);
  return EXIT_SUCCESS;
}
