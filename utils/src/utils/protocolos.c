#include "utils/protocolos.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

void registros_inicializar_cero(t_registros *regs) {
    if (regs == NULL) {
        return;
    }
    memset(regs, 0, sizeof(*regs));
}

t_buffer *buffer_create(uint32_t size){

  t_buffer* buffer = malloc(sizeof(t_buffer));

  buffer->size = size;
  buffer->offset = 0;
  buffer->stream = malloc(size);

  return buffer;
}

void buffer_destroy(t_buffer* buffer){
  
  if(buffer != NULL){
    free(buffer->stream);
    free(buffer);
  }

  return;
}

void buffer_add(t_buffer* buffer, void* data, uint32_t size){

  memcpy(buffer->stream + buffer->offset, data, size);
  buffer->offset += size;

  return;
}

void buffer_read(t_buffer* buffer, void* data, uint32_t size){
  
  memcpy(data, buffer->stream + buffer->offset, size);
  buffer->offset += size;

  return;
}

void buffer_add_uint32(t_buffer* buffer, uint32_t data){

  buffer_add(buffer, &data, sizeof(uint32_t));

  return;
}

uint32_t buffer_read_uint32(t_buffer* buffer){

  uint32_t data;
  buffer_read(buffer, &data, sizeof(uint32_t));

  return data;
}

void buffer_add_uint8(t_buffer* buffer, uint8_t data){

  buffer_add(buffer, &data, sizeof(uint8_t));

  return;
}

uint8_t buffer_read_uint8(t_buffer* buffer){

  uint8_t data;
  buffer_read(buffer, &data, sizeof(uint8_t));

  return data;
}

void buffer_add_string(t_buffer* buffer, uint32_t lenght, char* string){
  buffer_add(buffer, &lenght, sizeof(uint32_t));

  buffer_add(buffer, string, lenght);
  return;
}

char* buffer_read_string(t_buffer* buffer){

  uint32_t lenght = buffer_read_uint32(buffer);
  char* string = malloc(lenght);
  buffer_read(buffer, string, lenght);

  return string;
}

void registros_serializar(t_registros regs, t_buffer* buffer){

  buffer_add_uint32(buffer, regs.PC);
  buffer_add_uint8(buffer, regs.AX);
  buffer_add_uint8(buffer, regs.BX);
  buffer_add_uint8(buffer, regs.CX);
  buffer_add_uint8(buffer, regs.DX);
  buffer_add_uint32(buffer, regs.EAX);
  buffer_add_uint32(buffer, regs.EBX);
  buffer_add_uint32(buffer, regs.ECX);
  buffer_add_uint32(buffer, regs.EDX);
  buffer_add_uint32(buffer, regs.SI);
  buffer_add_uint32(buffer, regs.DI);
}

t_registros registros_deserializar(t_buffer* buffer){

  t_registros regs;
  regs.PC = buffer_read_uint32(buffer);
  regs.AX = buffer_read_uint8(buffer);
  regs.BX = buffer_read_uint8(buffer);
  regs.CX = buffer_read_uint8(buffer);
  regs.DX = buffer_read_uint8(buffer);
  regs.EAX = buffer_read_uint32(buffer);
  regs.EBX = buffer_read_uint32(buffer);
  regs.ECX = buffer_read_uint32(buffer);
  regs.EDX = buffer_read_uint32(buffer);
  regs.SI = buffer_read_uint32(buffer);
  regs.DI = buffer_read_uint32(buffer);

  return regs;
}

void pcb_serializar(t_pcb* pcb, t_buffer* buffer){

  buffer_add_uint32(buffer, pcb->pid);
  buffer_add_uint32(buffer, (uint32_t) pcb->estado);
  buffer_add_uint32(buffer, pcb->prioridad);
  registros_serializar(pcb->registros, buffer);

  return;
}

t_pcb* pcb_deserializar(t_buffer* buffer){

  t_pcb* pcb = malloc(sizeof(t_pcb));
  pcb->pid = buffer_read_uint32(buffer);
  pcb->estado = (t_estado)buffer_read_uint32(buffer);
  pcb->prioridad = buffer_read_uint32(buffer);
  pcb->registros = registros_deserializar(buffer);

  return pcb;
}

t_pcb* crear_pcb(uint32_t pid, uint32_t prioridad, t_log* logger){

  t_pcb* pcb = malloc(sizeof(t_pcb));
  pcb->pid = pid;
  pcb->prioridad = prioridad;
  pcb->estado = NEW;

  pcb->registros.PC = 0;
  pcb->registros.AX = 0;
  pcb->registros.EAX = 0;
  pcb->registros.BX = 0;
  pcb->registros.CX = 0;
  pcb->registros.ECX = 0;
  pcb->registros.DX = 0;
  pcb->registros.EDX = 0;
  pcb->registros.SI = 0;
  pcb->registros.DI = 0;

  log_info(logger, "## (%d) Se crea el proceso en Estado: NEW", pcb->pid);
  return pcb;
}

static void trim_linea(char *s) {
    if (s == NULL) {
        return;
    }
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || isspace((unsigned char)s[n - 1]))) {
        s[--n] = '\0';
    }
    char *inicio = s;
    while (*inicio && isspace((unsigned char)*inicio)) {
        inicio++;
    }
    if (inicio != s) {
        memmove(s, inicio, strlen(inicio) + 1);
    }
}

t_ctx *ctx_crear(uint32_t pid) {
    t_ctx *ctx = calloc(1, sizeof(t_ctx));
    if (ctx == NULL) {
        return NULL;
    }
    ctx->pid = pid;
    registros_inicializar_cero(&ctx->registros);
    return ctx;
}

void ctx_destruir(t_ctx *ctx) {
    if (ctx == NULL) {
        return;
    }
    if (ctx->instrucciones != NULL) {
        for (uint32_t i = 0; i < ctx->cant_instrucciones; i++) {
            free(ctx->instrucciones[i]);
        }
        free(ctx->instrucciones);
    }
    free(ctx);
}

int ctx_cargar_instrucciones_desde_archivo(t_ctx *ctx, const char *ruta_absoluta, t_log *logger) {
    if (ctx == NULL || ruta_absoluta == NULL) {
        return -1;
    }

    FILE *archivo = fopen(ruta_absoluta, "r");
    if (archivo == NULL) {
        log_error(logger, "No se pudo abrir el archivo de pseudocódigo: %s", ruta_absoluta);
        return -1;
    }

    char *linea = NULL;
    size_t cap = 0;
    ssize_t leidos;
    uint32_t capacidad = 8;
    char **lineas = calloc(capacidad, sizeof(char *));
    if (lineas == NULL) {
        fclose(archivo);
        return -1;
    }
    uint32_t cant = 0;

    while ((leidos = getline(&linea, &cap, archivo)) != -1) {
        trim_linea(linea);
        if (linea[0] == '\0') {
            continue;
        }
        if (cant >= capacidad) {
            capacidad *= 2;
            char **nuevo = realloc(lineas, capacidad * sizeof(char *));
            if (nuevo == NULL) {
                free(linea);
                for (uint32_t i = 0; i < cant; i++) {
                    free(lineas[i]);
                }
                free(lineas);
                fclose(archivo);
                return -1;
            }
            lineas = nuevo;
        }
        lineas[cant] = strdup(linea);
        if (lineas[cant] == NULL) {
            free(linea);
            for (uint32_t i = 0; i < cant; i++) {
                free(lineas[i]);
            }
            free(lineas);
            fclose(archivo);
            return -1;
        }
        cant++;
    }

    free(linea);
    fclose(archivo);

    if (ctx->instrucciones != NULL) {
        for (uint32_t i = 0; i < ctx->cant_instrucciones; i++) {
            free(ctx->instrucciones[i]);
        }
        free(ctx->instrucciones);
    }

    ctx->instrucciones = lineas;
    ctx->cant_instrucciones = cant;

    log_info(logger, "## Contexto pid=%u: %u instrucciones cargadas desde «%s»", ctx->pid, cant,
             ruta_absoluta);
    return 0;
}

const char *ctx_obtener_instruccion(const t_ctx *ctx, uint32_t pc) {
    if (ctx == NULL || ctx->instrucciones == NULL || pc >= ctx->cant_instrucciones) {
        return NULL;
    }
    return ctx->instrucciones[pc];
}

void ctx_actualizar_registros(t_ctx *ctx, t_registros regs) {
    if (ctx != NULL) {
        ctx->registros = regs;
    }
}