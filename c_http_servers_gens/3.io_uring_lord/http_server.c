
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <bits/types/struct_iovec.h>
#include <err.h>
#include <liburing.h>
#include <liburing/io_uring.h>
#include <netinet/in.h>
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
  char received[BUFFER_SIZE];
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

struct request {
  int event_type;
  int iovec_count;
  int client_socket;
  struct iovec iov[];
};

void get_endpoint(connection *conn, client_request *request) {
  char *start;
  if (strncmp(request->method, "GET ", 1) == 0) {
    start = conn->received + 4;
  } else if (strncmp(request->method, "POST", 1) == 0) {
    start = conn->received + 5;
  }
  char *end = strstr(start, " ");

  if (end == NULL) {
    printf("Malformed Request\n");
    return;
  }
  int endpoint_len = (end - start) + 1;
  printf("Length of endpoint: %d\n", endpoint_len);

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
  printf("Endpoint path requested: %s\n", path);
  stripped_string('/', path);
  printf("stripped endpoint path: %s\n", path);
  printf("length of stripped endpoint: %lu\n", strlen(path));
  if (strncmp(path, "", 1) == 0) {
    FILE *file = fopen("index.html", "r");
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
    printf("Bytes written to file: %d\n", bytes_written);
    fclose(file);
  }
}

void parser(connection *conn) {
  int method_len = 4;
  char method[method_len + 1];
  snprintf(method, method_len + 1, "%.*s", method_len, conn->received);
  printf("Request Method: %s\n", method);
  if (strncmp(method, "GET ", method_len) == 0) {
    client_request *request = calloc(1, sizeof(client_request));
    request->method = method;
    get_endpoint(conn, request);
    if (!request->endpoint) {
      close(conn->accepted_fd);
      free(request);
      return;
    }
    get_handler(request->endpoint);

    char header[256];
    int header_len = snprintf(header, sizeof(header),
                              "HTTP/1.1 200 OK\r\n"
                              "Content-Type: text/html\r\n"
                              "Content-Length: %d\r\n"
                              "Connection: close\r\n\r\n",
                              bytes_read);

    send(conn->accepted_fd, header, header_len, MSG_NOSIGNAL);
    send(conn->accepted_fd, buffer, bytes_read, MSG_NOSIGNAL);

    close(conn->accepted_fd);
    free(request->endpoint);
    free(request);
  } else if (strncmp(method, "POST", method_len) == 0) {
    char *start = strstr(conn->received, "Content-Length: ");

    if (!start) {
      printf("Request missing content length header\n");
      return;
    }
    char *body_start = strstr(conn->received, "\r\n\r\n");
    if (!body_start) {
      printf("Request incomplete\n");
      return;
    }
    body_start = body_start + 4;
    int header_length = body_start - conn->received;
    char *length = start + 16;
    strsep(&length, "\r");
    int content_length = strtol(start + 16, NULL, 10);
    printf("content-length: %d\n", content_length);
    int body_bytes_received = conn->bytes_received - header_length;
    printf("Body Bytes received: %d\n", body_bytes_received);

    int stream_passes = 1;
    while (body_bytes_received < content_length) {

      int received =
          recv(conn->accepted_fd, conn->received + conn->bytes_received,
               BUFFER_SIZE - 1 - conn->bytes_received, 0);
      if (received <= 0) {
        perror("[POST] RECEIVED");
        return;
      }
      conn->bytes_received += received;
      body_bytes_received = conn->bytes_received - header_length;
      stream_passes += 1;
    }
    printf("Number of stream passes: %d\n\n", stream_passes);
    conn->received[conn->bytes_received] = '\0';
    printf("Received %d bytes\n\n", conn->bytes_received);
    client_request *request = malloc(sizeof(client_request));
    request->method = method;
    get_endpoint(conn, request);
    request->content_length = content_length;
    request->body = body_start + 4;
    post_handler(request);
  }
}

int add_read_request(int client_socket) {
  struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
  struct request *req = malloc(sizeof(*req) + sizeof(struct iovec));
  req->iov[0].iov_base = malloc(BUFFER_SIZE);
  req->event_type = EVENT_TYPE_READ;
  req->client_socket = client_socket;
  req->iov[0].iov_len = BUFFER_SIZE - 1;
  memset(req->iov[0].iov_base, 0, BUFFER_SIZE);
  io_uring_prep_readv(sqe, client_socket, &req->iov[0], 1, 0);
  io_uring_sqe_set_data(sqe, req);
  io_uring_submit(&ring);
  return 0;
}

int add_accept_request(int socket_fd) {
  struct io_uring_sqe *sqe = io_uring_get_sqe(&ring);
  io_uring_prep_accept(sqe, socket_fd, NULL, NULL, 0);
  struct request *req = malloc(sizeof(struct request));
  req->event_type = EVENT_TYPE_ACCEPT;
  io_uring_sqe_set_data(sqe, req);
  io_uring_submit(&ring);

  return 0;
}

void listener(int socket_fd) {

  struct io_uring_cqe *cqe;
  add_accept_request(socket_fd);

  while (1) {

    int ret = io_uring_wait_cqe(&ring, &cqe);

    if (ret < 0) {
      perror("IORING_CQE_WAIT_ERROR");
      continue;
    }
    struct request *req = (struct request *)cqe->user_data;
    int res = cqe->res;
    io_uring_cqe_seen(&ring, cqe);

    if (res < 0) {
      fprintf(stderr, "%s\n", strerror(-res));
      if (req->event_type == EVENT_TYPE_READ) {
        close(req->client_socket);
        free(req->iov[0].iov_base);
      }
      free(req);

      continue;
    }

    switch (req->event_type) {
    case EVENT_TYPE_ACCEPT:
      add_accept_request(socket_fd);
      add_read_request(res);
      free(req);
      break;
    case EVENT_TYPE_READ:
      if (!res) {

        fprintf(stderr, "Empty Request\n");
        close(req->client_socket);
        free(req->iov[0].iov_base);
        free(req);
        break;
      }
      connection *conn = malloc(sizeof(connection));
      if (!conn)
        continue;
      conn->accepted_fd = req->client_socket;
      conn->bytes_received = res;
      memcpy(conn->received, req->iov[0].iov_base, res);
      conn->received[res] = '\0';
      parser(conn);
      free(conn);
      free(req->iov[0].iov_base);
      free(req);

      break;
    }
  }
}

int main() {
  int socket_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
  if (socket_fd == -1) {
    perror("SOCKET");
    return 1;
  }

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
