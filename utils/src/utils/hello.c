#include <utils/hello.h>

void saludar(char *quien) { printf("Hola desde %s!!\n", quien); }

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

void enviar_pcb(int fd, t_pcb* pcb, op_code cod_op){

  t_paquete* paquete = malloc(sizeof(t_paquete));

  t_buffer* buffer = buffer_create(sizeof(t_pcb));
  pcb_serializar(pcb, buffer);
  paquete->buffer = buffer;
  paquete->cod_op = cod_op;
  
  void* a_enviar = malloc(buffer->size + sizeof(uint8_t) + sizeof(uint32_t));
  int offset = 0;

  memcpy(a_enviar + offset, &(paquete->cod_op), sizeof(uint8_t));
  offset += sizeof(uint8_t);

  memcpy(a_enviar + offset, &(paquete->buffer->size), sizeof(uint32_t));
  offset += sizeof(uint32_t);

  memcpy(a_enviar + offset, paquete->buffer->stream, paquete->buffer->size);

  send(fd, a_enviar, buffer->size + sizeof(uint8_t) + sizeof(uint32_t), 0);

  free(a_enviar);
  buffer_destroy(paquete->buffer);
  free(paquete);
  return;
}

t_pcb* recibir_pcb(int fd){

  uint32_t size;
  if(recv(fd, &size, sizeof(uint32_t), MSG_WAITALL) <= 0){
    return NULL;
  }
  t_buffer* buffer = buffer_create(size);

  if(recv(fd, buffer->stream, size, MSG_WAITALL)){
    buffer_destroy(buffer);
    return NULL;
  }

  t_pcb* pcb = pcb_deserializar(buffer);
  buffer_destroy(buffer);

  return pcb;
}


