#include "memory_stick.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>

t_log    *logger;
t_config *config;

// El bloque de memoria física simulada (equivale a los chips de RAM reales)
uint8_t  *buffer_fisico   = NULL;

// Cuántos bytes tiene este Memory Stick en total (para validar que no escribamos fuera de rango)
uint32_t  tam_total        = 0;

// Cuántos milisegundos esperar antes de responder una lectura o escritura (simula latencia de hardware)
uint32_t  memory_delay_ms  = 0;

/*---------------- UTILIDADES DE LOG ----------------*/

static void log_hex_preview(const char *titulo, const uint8_t *datos, uint32_t tam) {
    if (datos == NULL || tam == 0) {
        log_info(logger, "%s: (sin datos)", titulo);
        return;
    }
    uint32_t mostrar = tam < 16 ? tam : 16;
    char linea[128];
    int pos = snprintf(linea, sizeof(linea), "%s (%u bytes, preview %u): ", titulo, tam, mostrar);
    for (uint32_t i = 0; i < mostrar && pos < (int)sizeof(linea) - 4; i++) {
        pos += snprintf(linea + pos, sizeof(linea) - (size_t)pos, "%02X ", datos[i]);
    }
    if (tam > mostrar) {
        snprintf(linea + pos, sizeof(linea) - (size_t)pos, "...");
    }
    log_info(logger, "%s", linea);
}

/*---------------- INICIALIZACION ----------------*/

void iniciar_config(char *config_path) {
    config = config_create(config_path);
    if (config == NULL) {
        fprintf(stderr, "Error al cargar config: %s\n", config_path);
        exit(EXIT_FAILURE);
    }

    // Leemos el delay de memoria desde el archivo de config
    memory_delay_ms = (uint32_t)config_get_int_value(config, "MEMORY_DELAY");
}

void iniciar_logger(void) {
    char *nivel_log = config_get_string_value(config, "LOG_LEVEL");
    t_log_level nivel = log_level_from_string(nivel_log);

    logger = log_create("memory_stick.log", "MEMORY_STICK", true, nivel);
    if (logger == NULL) {
        fprintf(stderr, "Error al crear logger\n");
        exit(EXIT_FAILURE);
    }
}

/*---------------- SERVIDOR PARA CPUs ----------------*/

// El SO asigna un puerto libre (bind en 0). Así pueden coexistir N Memory Sticks
// sin colisiones ni configuración manual de LISTEN_PORT.
int abrir_servidor_puerto_dinamico(uint32_t *listen_port_out) {
    int socket_servidor = iniciar_servidor("0");
    if (socket_servidor < 0) {
        return -1;
    }

    struct sockaddr_in direccion;
    socklen_t tam_direccion = sizeof(direccion);
    if (getsockname(socket_servidor, (struct sockaddr *)&direccion, &tam_direccion) != 0) {
        close(socket_servidor);
        return -1;
    }

    *listen_port_out = ntohs(direccion.sin_port);
    return socket_servidor;
}

/*---------------- CONEXION A KERNEL MEMORY ----------------*/

// Al arrancar, el Memory Stick se conecta al Kernel Memory para avisarle cuánta
// memoria aporta al sistema. A partir de ahí KM lo considera en la memoria total.
void conectar_a_kernel_memory(uint32_t memoria_bytes, uint32_t listen_port) {
    char *ip_kernel_memory     = config_get_string_value(config, "KERNEL_MEMORY_IP");
    char *puerto_kernel_memory = config_get_string_value(config, "KERNEL_MEMORY_PORT");

    int socket_kernel_memory = crear_conexion(ip_kernel_memory, puerto_kernel_memory);
    if (socket_kernel_memory < 0) {
        log_error(logger, "No se pudo conectar a Kernel Memory en %s:%s",
                  ip_kernel_memory, puerto_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    // Mandamos OP_STICK para que KM sepa que somos un Memory Stick (no una CPU ni el Scheduler)
    // enviar_handshake manda el op_code y espera un int32_t de confirmacion de KM
    if (enviar_handshake(socket_kernel_memory, OP_STICK) < 0) {
        log_error(logger, "Handshake con Kernel Memory falló");
        close(socket_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    // Le informamos cuánta memoria física tenemos disponible
    if (enviar_uint32(socket_kernel_memory, memoria_bytes) != 0) {
        log_error(logger, "No se pudo enviar tamaño a Kernel Memory");
        close(socket_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    // Le informamos en qué puerto escuchamos peticiones de datos
    if (enviar_uint32(socket_kernel_memory, listen_port) != 0) {
        log_error(logger, "No se pudo enviar listen_port a Kernel Memory");
        close(socket_kernel_memory);
        terminar_programa();
        exit(EXIT_FAILURE);
    }

    // Log obligatorio del enunciado
    log_info(logger, "## Conectado a Kernel Memory");
}

// El Memory Stick se queda escuchando conexiones entrantes de CPUs.
// Cada vez que una CPU se conecta, lanzamos un hilo dedicado para atenderla.
// Así podemos atender múltiples CPUs al mismo tiempo (concurrente).
void atender_conexiones_cpu(int socket_servidor) {
    // Loop infinito: el main thread se queda acá para siempre aceptando nuevas conexiones
    while (1) {
        // accept() bloquea hasta que alguien (una CPU) se conecta a nuestro puerto
        int socket_cpu_nuevo = accept(socket_servidor, NULL, NULL);
        if (socket_cpu_nuevo < 0) {
            log_error(logger, "Error al aceptar conexión entrante");
            continue;
        }

        // Guardamos el socket en heap porque el hilo lo va a necesitar después
        // de que esta iteración del while termine (si fuera stack se perdería)
        int *socket_para_hilo = malloc(sizeof(int));
        *socket_para_hilo = socket_cpu_nuevo;

        // Creamos un hilo nuevo para atender a esta CPU en paralelo
        // mientras el main thread vuelve a esperar la próxima conexión
        pthread_t hilo_cpu;
        pthread_create(&hilo_cpu, NULL, atender_cpu, socket_para_hilo);

        // detach: el hilo se limpia solo al terminar, no necesitamos hacer join
        pthread_detach(hilo_cpu);
    }
}

/*---------------- ATENCION CPU ----------------*/

// Esta función corre en un hilo separado por cada CPU conectada.
// Recibe todos los pedidos de lectura y escritura de esa CPU
// hasta que se desconecta.
void *atender_cpu(void *arg) {
    // Recuperamos el socket que nos pasó el creador del hilo y liberamos el heap
    int socket_cpu = *(int *)arg;
    free(arg);

    // --- HANDSHAKE ---
    // La CPU manda primero OP_CPU para identificarse como CPU (y no otro módulo).
    op_code tipo_conexion;
    if (recv(socket_cpu, &tipo_conexion, sizeof(op_code), MSG_WAITALL) <= 0
            || tipo_conexion != OP_CPU) {
        log_error(logger, "Handshake inválido: se esperaba OP_CPU");
        close(socket_cpu);
        return NULL;
    }

    // Respondemos con OP_OK para confirmarle que aceptamos la conexión
    op_code respuesta_handshake = OP_OK;
    send(socket_cpu, &respuesta_handshake, sizeof(op_code), 0);

    // Recibimos el tamaño del payload con el ID → creamos buffer → leemos el ID
    uint32_t tamanio_payload;
    recv(socket_cpu, &tamanio_payload, sizeof(uint32_t), MSG_WAITALL);
    t_buffer *buffer_handshake = buffer_create(tamanio_payload);
    recv(socket_cpu, buffer_handshake->stream, tamanio_payload, MSG_WAITALL);
    uint32_t id_cliente = buffer_read_uint32(buffer_handshake);
    buffer_destroy(buffer_handshake);

    /* KM se conecta con el mismo handshake OP_CPU pero id=UINT32_MAX (reservado). */
    const bool es_kernel_memory = (id_cliente == UINT32_MAX);
    const char *nombre_cliente = es_kernel_memory ? "Kernel Memory" : "CPU";

    if (es_kernel_memory) {
        log_info(logger, "## Kernel Memory Conectado");
    } else {
        log_info(logger, "## CPU %u Conectada", id_cliente);
    }

    // --- LOOP DE OPERACIONES ---
    // Esperamos pedidos de esta CPU/KM hasta que se desconecte (recv devuelve <= 0)
    op_code operacion;
    while (recv(socket_cpu, &operacion, sizeof(op_code), MSG_WAITALL) > 0) {

        // Antes de crear el buffer necesitamos saber el tamaño que viene
        uint32_t tamanio_mensaje;
        if (recv(socket_cpu, &tamanio_mensaje, sizeof(uint32_t), MSG_WAITALL) <= 0) {
            break;
        }
        t_buffer *buffer_entrada = buffer_create(tamanio_mensaje);
        if (recv(socket_cpu, buffer_entrada->stream, tamanio_mensaje, MSG_WAITALL) <= 0) {
            // La conexión se cortó en medio del mensaje: liberamos el buffer antes de salir
            buffer_destroy(buffer_entrada);
            break;
        }

        if (operacion == OP_MS_LEER) {
            // === LECTURA ===
            // Del buffer leemos: dirección física donde empezar + cuántos bytes leer
            uint32_t direccion_fisica = buffer_read_uint32(buffer_entrada);
            uint32_t cantidad_bytes   = buffer_read_uint32(buffer_entrada);
            buffer_destroy(buffer_entrada);

            // Validamos que no se salga del rango de este Memory Stick
            if (direccion_fisica + cantidad_bytes > tam_total) {
                if (es_kernel_memory) {
                    log_error(logger, "Kernel Memory: lectura fuera de rango (dir=%u tam=%u total=%u)",
                              direccion_fisica, cantidad_bytes, tam_total);
                } else {
                    log_error(logger, "CPU %u: lectura fuera de rango (dir=%u tam=%u total=%u)",
                              id_cliente, direccion_fisica, cantidad_bytes, tam_total);
                }
                break;
            }

            // Simulamos la latencia del hardware (enunciado: "antes de contestar")
            usleep(memory_delay_ms * 1000);

            if (es_kernel_memory) {
                log_info(logger,
                         "## Lectura de %u bytes - Dir. Física: %u - Rango: [%u..%u) - Kernel Memory",
                         cantidad_bytes, direccion_fisica, direccion_fisica,
                         direccion_fisica + cantidad_bytes);
            } else {
                log_info(logger,
                         "## Lectura de %u bytes - Dir. Física: %u - Rango: [%u..%u) - CPU %u",
                         cantidad_bytes, direccion_fisica, direccion_fisica,
                         direccion_fisica + cantidad_bytes, id_cliente);
            }
            log_hex_preview("## Contenido leído del segmento físico", buffer_fisico + direccion_fisica,
                            cantidad_bytes);

            // Armamos el buffer de respuesta con los bytes leídos y lo enviamos
            // enviar_paquete manda: op_code + tamaño + datos (el receptor sabe cuánto leer)
            t_buffer *buffer_respuesta = buffer_create(cantidad_bytes);
            buffer_add(buffer_respuesta, buffer_fisico + direccion_fisica, cantidad_bytes);
            enviar_paquete(socket_cpu, OP_MS_LEER, buffer_respuesta);
            buffer_destroy(buffer_respuesta);

        } else if (operacion == OP_MS_ESCRIBIR) {
            // === ESCRITURA ===
            // Del buffer leemos: dirección física + cuántos bytes + los datos a escribir
            uint32_t direccion_fisica = buffer_read_uint32(buffer_entrada);
            uint32_t cantidad_bytes   = buffer_read_uint32(buffer_entrada);

            // Reservamos un buffer temporal para los datos y los leemos del mensaje
            uint8_t *datos_a_escribir = malloc(cantidad_bytes);
            buffer_read(buffer_entrada, datos_a_escribir, cantidad_bytes);
            buffer_destroy(buffer_entrada);

            // Validamos que no se salga del rango de este Memory Stick
            if (direccion_fisica + cantidad_bytes > tam_total) {
                if (es_kernel_memory) {
                    log_error(logger, "Kernel Memory: escritura fuera de rango (dir=%u tam=%u total=%u)",
                              direccion_fisica, cantidad_bytes, tam_total);
                } else {
                    log_error(logger, "CPU %u: escritura fuera de rango (dir=%u tam=%u total=%u)",
                              id_cliente, direccion_fisica, cantidad_bytes, tam_total);
                }
                free(datos_a_escribir);
                break;
            }

            // Simulamos la latencia del hardware (enunciado: "antes de contestar")
            usleep(memory_delay_ms * 1000);

            if (es_kernel_memory) {
                log_info(logger,
                         "## Escritura de %u bytes - Dir. Física: %u - Rango: [%u..%u) - Kernel Memory",
                         cantidad_bytes, direccion_fisica, direccion_fisica,
                         direccion_fisica + cantidad_bytes);
            } else {
                log_info(logger,
                         "## Escritura de %u bytes - Dir. Física: %u - Rango: [%u..%u) - CPU %u",
                         cantidad_bytes, direccion_fisica, direccion_fisica,
                         direccion_fisica + cantidad_bytes, id_cliente);
            }
            log_hex_preview("## Datos recibidos para escribir", datos_a_escribir, cantidad_bytes);

            // Copiamos los datos al buffer físico en la dirección indicada
            memcpy(buffer_fisico + direccion_fisica, datos_a_escribir, cantidad_bytes);
            log_info(logger,
                     "## Datos movidos al buffer físico: destino offset=%u tam=%u (segmento actualizado)",
                     direccion_fisica, cantidad_bytes);
            free(datos_a_escribir);

            // Enviamos confirmación (enunciado: "devolver una confirmación al módulo que los haya llamado")
            // Solo mandamos el op_code, sin datos adicionales
            enviar_cod_op(socket_cpu, OP_MS_OK_ESCRITURA);

        } else {
            log_warning(logger, "%s: operación desconocida (%d)", nombre_cliente, (int)operacion);
            buffer_destroy(buffer_entrada);
            break;
        }
    }

    // El cliente se desconectó (recv devolvió <= 0 o salimos del loop por error)
    if (es_kernel_memory) {
        log_warning(logger, "Kernel Memory desconectado");
    } else {
        log_warning(logger, "CPU %u desconectada", id_cliente);
    }
    close(socket_cpu);
    return NULL;
}

/*---------------- FINALIZACION ----------------*/

void terminar_programa(void) {
    free(buffer_fisico);
    if (logger) log_destroy(logger);
    if (config) config_destroy(config);
}
