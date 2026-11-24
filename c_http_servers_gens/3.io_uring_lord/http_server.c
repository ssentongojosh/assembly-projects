
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <bits/types/struct_iovec.h>
#include <err.h>
#include <liburing.h>
#include <liburing/io_uring.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define BUFFER_SIZE 8912
#define MAX_EVENTS 10
#define EVENT_TYPE_ACCEPT 0
#define EVENT_TYPE_READ 1

char buffer[BUFFER_SIZE];
int bytes_read = 0;
typedef struct connection {
  char *received;
  int accepted_fd;
  int bytes_received;
} connection;

typedef struct client_request {
  char *method;
  char *endpoint;
  int content_length;
  char *body;
  int event_type;
  int client_socket;
} client_request;

struct io_uring ring;

#define EVENT_TYPE_SEND 2
#define EVENT_TYPE_CLOSE 3

struct request {
  int event_type;
  int client_socket;
  char *out;
  int out_len;
  int out_off;
  int out_owned;
  char buf[BUFFER_SIZE];
};
static struct request accept_req = {.event_type = EVENT_TYPE_ACCEPT};

static struct io_uring_sqe *get_sqe() {
  struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
  if (!sqe) {
    io_uring_submit(&ring);
    sqe = io_uring_get_sqe(&ring);
  }
  return sqe;
}

void get_endpoint(connection *conn, client_request *request) {
  char *start;
  if (strncmp(request->method, "GET ", 1) == 0) {
    start = conn->received + 4;
  } else if (strncmp(request->method, "POST", 1) == 0) {
    start = conn->received + 5;
  }
  char *end = strstr(start, " ");

  if (end == NULL) {
    return;
  }
  int endpoint_len = (end - start) + 1;

  request->endpoint = strndup(start, end - start);
}

void stripped_string(char character, char *string) {
  int j = 0;
  for (size_t i = 0; string[i] != '\0'; i++) {
    if (string[i] != character) {
      string[j] = string[i];
      j++;
    }
  }
  string[j] = '\0';
}
void get_handler(char *path) {
  bytes_read = 0;
  stripped_string('/', path);
  if (strncmp(path, "", 1) == 0) {
    FILE *file = fopen("../../index.html", "r");
    if (file == NULL) {
      perror("FILE OPEN");
      return;
    }
    bytes_read = fread(buffer, sizeof(char), BUFFER_SIZE, file);
    fclose(file);
    return;
  }

  FILE *file = fopen(path, "r");
  if (file == NULL) {
    perror("FILE OPEN");
    return;
  }
  bytes_read = fread(buffer, sizeof(char), BUFFER_SIZE, file);
  fclose(file);
}

void post_handler(client_request *request) {
  if (strncmp(request->endpoint, "/upload", 1) == 0) {
    if (mkdir("upload", 0755) == -1) {
      perror("MKDIR");
    }
    FILE *file = fopen("upload/new_user_file", "w");
    int bytes_written =
        fwrite(request->body, sizeof(char), request->content_length, file);
    fclose(file);
  }
}

char *index_response = NULL;
int index_response_len = 0;

static const char not_found[] =
    "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
int load_index(void) {
  FILE *file = fopen("index.html", "rb");
  if (!file) {
    perror("INDEX OPEN");
    return -1;
  }
  fseek(file, 0, SEEK_END);
  long size = ftell(file);
  rewind(file);

  char header[256];
  int header_len = snprintf(header, sizeof(header),
                            "HTTP/1.1 200 OK\r\n"
                            "Content-Type: text/html\r\n"
                            "Content-Length: %ld\r\n"
                            "Connection: close\r\n\r\n",
                            size);

  index_response = malloc(header_len + size);
  if (!index_response) {
    fclose(file);
    return -1;
  }
  memcpy(index_response, header, header_len);
  if (fread(index_response + header_len, 1, size, file) != (size_t)size) {
    perror("INDEX READ");
    fclose(file);
    return -1;
  }
  fclose(file);
  index_response_len = header_len + size;
  return 0;
}

int parser(connection *conn, struct request *req) {
  if (strncmp(conn->received, "GET ", 4) == 0) {
    char method[5];
    snprintf(method, sizeof(method), "%.4s", conn->received);
    client_request request = {0};
    request.method = method;
    get_endpoint(conn, &request);
    if (!request.endpoint)
      return -1;

    if (strcmp(request.endpoint, "/") == 0) {
      free(request.endpoint);
      req->out = index_response;
      req->out_len = index_response_len;
      req->out_owned = 0;
      return 0;
    }

    get_handler(request.endpoint);
    free(request.endpoint);

    if (bytes_read <= 0) {
      req->out = (char *)not_found;
      req->out_len = sizeof(not_found) - 1;
      req->out_owned = 0;
      return 0;
    }

    char header[256];
    int header_len = snprintf(header, sizeof(header),
                              "HTTP/1.1 200 OK\r\n"
                              "Content-Type: text/html\r\n"
                              "Content-Length: %d\r\n"
                              "Connection: close\r\n\r\n",
                              bytes_read);
    char *out = malloc(header_len + bytes_read);
    if (!out)
      return -1;
    memcpy(out, header, header_len);
    memcpy(out + header_len, buffer, bytes_read);
    req->out = out;
    req->out_len = header_len + bytes_read;
    req->out_owned = 1;
    return 0;

  } else if (strncmp(conn->received, "POST", 4) == 0) {
    char *start = strstr(conn->received, "Content-Length: ");

    if (!start) {
      return -1;
    }
    char *body_start = strstr(conn->received, "\r\n\r\n");
    if (!body_start) {
      return -1;
    }
    body_start = body_start + 4;
    int header_length = body_start - conn->received;
    char *length = start + 16;
    strsep(&length, "\r");
    int content_length = strtol(start + 16, NULL, 10);
    int body_bytes_received = conn->bytes_received - header_length;

    int stream_passes = 1;
    while (body_bytes_received < content_length) {

      int received =
          recv(conn->accepted_fd, conn->received + conn->bytes_received,
               BUFFER_SIZE - 1 - conn->bytes_received, 0);
      if (received <= 0) {
        perror("[POST] RECEIVED");
        return -1;
      }
      conn->bytes_received += received;
      body_bytes_received = conn->bytes_received - header_length;
      stream_passes += 1;
    }
    conn->received[conn->bytes_received] = '\0';
    client_request *request = malloc(sizeof(client_request));
    char method[5];
    snprintf(method, sizeof(method), "%.4s", conn->received);

    request->method = method;
    get_endpoint(conn, request);
    request->content_length = content_length;
    request->body = body_start + 4;
    post_handler(request);
    
  }
  return -1;
}

static void queue_send(struct request *req) {
  req->event_type = EVENT_TYPE_SEND;
  struct io_uring_sqe *sqe = get_sqe();
  io_uring_prep_send(sqe, req->client_socket, req->out + req->out_off,
                     req->out_len - req->out_off, MSG_NOSIGNAL);
  io_uring_sqe_set_data(sqe, req);
}

static void queue_close(struct request *req) {
  req->event_type = EVENT_TYPE_CLOSE;
  struct io_uring_sqe *sqe = get_sqe();
  io_uring_prep_close(sqe, req->client_socket);
  io_uring_sqe_set_data(sqe, req);
}

void add_read_request(int client_socket) {
  struct request *req = malloc(sizeof(*req));
  if (!req) {
    close(client_socket);
    return;
  }
  req->event_type = EVENT_TYPE_READ;
  req->client_socket = client_socket;
  req->out = NULL;
  req->out_len = 0;
  req->out_off = 0;
  req->out_owned = 0;
  struct io_uring_sqe *sqe = get_sqe();
  io_uring_prep_read(sqe, client_socket, req->buf, BUFFER_SIZE - 1, 0);
  io_uring_sqe_set_data(sqe, req);
}

void add_accept_request(int socket_fd) {
  struct io_uring_sqe *sqe = get_sqe();
  io_uring_prep_accept(sqe, socket_fd, NULL, NULL, 0);
  io_uring_sqe_set_data(sqe, &accept_req);
}

void listener(int socket_fd) {
  add_accept_request(socket_fd);

  while (1) {
    io_uring_submit_and_wait(&ring, 1);

    struct io_uring_cqe *cqe;
    unsigned head, count = 0;
    io_uring_for_each_cqe(&ring, head, cqe) {
      count++;
      struct request *req = io_uring_cqe_get_data(cqe);
      int res = cqe->res;

      switch (req->event_type) {
      case EVENT_TYPE_ACCEPT:
        add_accept_request(socket_fd);
        if (res >= 0)
          add_read_request(res);
        break;

      case EVENT_TYPE_READ: {
        if (res <= 0) {
          queue_close(req);
          break;
        }
        req->buf[res] = '\0';
        connection conn = {req->buf, req->client_socket, res};
        if (parser(&conn, req) == 0)
          queue_send(req);
        else
          queue_close(req);
        break;
      }

      case EVENT_TYPE_SEND:
        if (res > 0 && req->out_off + res < req->out_len) {
          req->out_off += res;
          queue_send(req);
          break;
        }
        if (req->out_owned)
          free(req->out);
        queue_close(req);
        break;

      case EVENT_TYPE_CLOSE:
        free(req);
        break;
      }
    }
    io_uring_cq_advance(&ring, count);
  }
}
int main() {
  signal(SIGPIPE, SIG_IGN);
  if (load_index() == -1)
    return 1;
  int socket_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (socket_fd == -1) {
    perror("SOCKET");
    return 1;
  }
  int one = 1;
  setsockopt(socket_fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  uint16_t network_port = htons(8082);
  struct sockaddr_in internet_socket = {.sin_addr = {.s_addr = INADDR_ANY},
                                        .sin_port = network_port,
                                        .sin_family = AF_INET};

  if (bind(socket_fd, (struct sockaddr *)&internet_socket,
           sizeof(internet_socket))) {
    perror("BIND");
    return 1;
  }
  if (listen(socket_fd, 128) == -1) {
    perror("LISTEN");
    return 1;
  }

  printf("Listening on port %d\n", ntohs(internet_socket.sin_port));
  if (io_uring_queue_init(256, &ring, 0) < 0) {
    perror("IO_URING_INIT");
    return 1;
  }
  listener(socket_fd);
  return 0;
}
