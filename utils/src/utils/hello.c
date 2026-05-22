#include <utils/hello.h>

/** Tope de bytes de la ruta relativa en wire (evita malloc desmesurado). */
#define KM_MAX_RUTA_INSTRUCCIONES_BYTES (64u * 1024u)

static int enviar_todo(int fd, const void *buf, size_t n) {
  const unsigned char *p = (const unsigned char *)buf;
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

static int recibir_todo(int fd, void *buf, size_t n) {
  unsigned char *p = (unsigned char *)buf;
  size_t off = 0;
  while (off < n) {
    ssize_t r = recv(fd, p + off, n - off, MSG_WAITALL);
    if (r <= 0) {
      return -1;
    }
    off += (size_t)r;
  }
  return 0;
}

void saludar(char *quien) { printf("Hola desde %s!!\n", quien); }

int enviar_cod_op(int fd, op_code op) {
  return enviar_todo(fd, &op, sizeof(op));
}

int enviar_handshake(int fd, op_code op) {
  if (enviar_todo(fd, &op, sizeof(op)) != 0) {
    return -1;
  }
  int32_t ack = 0;
  if (recibir_todo(fd, &ack, sizeof(ack)) != 0) {
    return -1;
  }
  return (int)ack;
}

op_code recibir_handshake(int fd) {
  op_code op;
  if (recibir_todo(fd, &op, sizeof(op)) != 0) {
    return OP_HANDSHAKE_INVALID;
  }
  return op;
}

int enviar_ack(int fd, int32_t valor) {
  return enviar_todo(fd, &valor, sizeof(valor));
}

int recibir_ack(int fd, int32_t *out) {
  if (out == NULL) {
    return -1;
  }
  return recibir_todo(fd, out, sizeof(*out));
}

int enviar_uint32(int fd, uint32_t v) {
  return enviar_todo(fd, &v, sizeof(v));
}

int recibir_uint32(int fd, uint32_t *out) {
  if (out == NULL) {
    return -1;
  }
  return recibir_todo(fd, out, sizeof(*out));
}

int enviar_int32(int fd, int32_t v) { return enviar_todo(fd, &v, sizeof(v)); }

int recibir_int32(int fd, int32_t *out) {
  if (out == NULL) {
    return -1;
  }
  return recibir_todo(fd, out, sizeof(*out));
}

int enviar_crear_contexto_proceso(int fd, uint32_t pid, const char *ruta_relativa_instrucciones) {
  if (ruta_relativa_instrucciones == NULL) {
    return -1;
  }
  uint32_t len = (uint32_t)strlen(ruta_relativa_instrucciones);
  if (len > KM_MAX_RUTA_INSTRUCCIONES_BYTES) {
    return -1;
  }
  if (enviar_cod_op(fd, OP_CREAR_CONTEXTO_PROCESO) != 0) {
    return -1;
  }
  if (enviar_uint32(fd, pid) != 0) {
    return -1;
  }
  if (enviar_uint32(fd, len) != 0) {
    return -1;
  }
  if (len > 0 && enviar_todo(fd, ruta_relativa_instrucciones, len) != 0) {
    return -1;
  }
  return 0;
}

int recibir_crear_contexto_proceso_payload(int fd, uint32_t *pid, char **ruta_relativa_instrucciones) {
  if (pid == NULL || ruta_relativa_instrucciones == NULL) {
    return -1;
  }
  if (recibir_uint32(fd, pid) != 0) {
    return -1;
  }
  uint32_t len = 0;
  if (recibir_uint32(fd, &len) != 0) {
    return -1;
  }
  if (len > KM_MAX_RUTA_INSTRUCCIONES_BYTES) {
    return -1;
  }
  char *s = malloc((size_t)len + 1u);
  if (s == NULL) {
    return -1;
  }
  if (len > 0) {
    if (recibir_todo(fd, s, len) != 0) {
      free(s);
      return -1;
    }
  }
  s[len] = '\0';
  *ruta_relativa_instrucciones = s;
  return 0;
}

// Inicia el servidor solo pasando el puerto de escucha, devuelve -1 en caso de
// no poder hacerlo
int iniciar_servidor(char *puerto) {

  struct addrinfo hints, *server_info;

  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;

  getaddrinfo(NULL, puerto, &hints, &server_info);

  int fd_escucha = socket(server_info->ai_family, server_info->ai_socktype,
                          server_info->ai_protocol);

  int opt = 1;
  setsockopt(fd_escucha, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));


  if (bind(fd_escucha, server_info->ai_addr, server_info->ai_addrlen) == -1) {
    close(fd_escucha);
    freeaddrinfo(server_info);
    return -1;
  }

  if (listen(fd_escucha, SOMAXCONN) == -1) {
    close(fd_escucha);
    freeaddrinfo(server_info);
    return -1;
  }

  freeaddrinfo(server_info);

  return fd_escucha;
}

// Crea la conexion al servidor pasando solo su ip y puerto, devuelve -1 en caso
// de no poder hacerlo
int crear_conexion(char *ip, char *puerto) {
  int err;

  struct addrinfo hints, *server_info;

  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;

  err = getaddrinfo(ip, puerto, &hints, &server_info);

  int fd_conexion = socket(server_info->ai_family, server_info->ai_socktype,
                           server_info->ai_protocol);

  err = connect(fd_conexion, server_info->ai_addr, server_info->ai_addrlen);

  freeaddrinfo(server_info);

  if (err == -1) {
    close(fd_conexion);
    return -1;
  }

  return fd_conexion;
}

void enviar_paquete(int socket_destino, op_code cod_op, t_buffer* buffer){
  
  uint32_t payload_size = (buffer != NULL) ? buffer->size : 0;
  uint32_t total_size = sizeof(op_code) + sizeof(uint32_t) + payload_size;

  void* a_enviar = malloc(total_size);
  int offset = 0;

  memcpy(a_enviar + offset, &cod_op, sizeof(op_code));
  offset += sizeof(op_code);

  memcpy(a_enviar + offset, &(buffer->size), sizeof(uint32_t));
  offset += sizeof(uint32_t);

  if(payload_size > 0){
    memcpy(a_enviar + offset, buffer->stream, payload_size);

  }
  send(socket_destino, a_enviar, total_size, 0);
  free(a_enviar);

  return;
}

void enviar_pcb(int fd, t_pcb* pcb, op_code cod_op){


  t_buffer* buffer = buffer_create(sizeof(t_pcb));
  pcb_serializar(pcb, buffer);

  enviar_paquete(fd, cod_op, buffer);

  buffer_destroy(buffer);
  return;
}

t_pcb* recibir_pcb(int fd){

  uint32_t size;
  if(recv(fd, &size, sizeof(uint32_t), MSG_WAITALL) <= 0){
    return NULL;
  }
  t_buffer* buffer = buffer_create(size);

  if (recibir_todo(fd, buffer->stream, size) != 0) {
    buffer_destroy(buffer);
    return NULL;
  }

  t_pcb* pcb = pcb_deserializar(buffer);
  buffer_destroy(buffer);

  return pcb;
}

int enviar_respuesta_fetch_instruccion(int fd, const char *linea) {
  const char *texto = linea != NULL ? linea : "";
  uint32_t str_len = (uint32_t)(strlen(texto) + 1);

  t_buffer *buffer = buffer_create(sizeof(uint32_t) + str_len);
  if (buffer == NULL) {
    return -1;
  }
  buffer_add_string(buffer, str_len, (char *)texto);

  if (enviar_uint32(fd, buffer->size) != 0) {
    buffer_destroy(buffer);
    return -1;
  }
  if (enviar_todo(fd, buffer->stream, buffer->size) != 0) {
    buffer_destroy(buffer);
    return -1;
  }
  buffer_destroy(buffer);
  return 0;
}

