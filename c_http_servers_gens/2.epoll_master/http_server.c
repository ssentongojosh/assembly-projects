#define _GNU_SOURCE
#include <arpa/inet.h>
#include <err.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>

#define BUFFER_SIZE 8912
#define MAX_EVENTS 10

char buffer[BUFFER_SIZE];
int bytes_read = 0;
typedef struct connection {
  char received[BUFFER_SIZE];
  int accepted_fd;
  int bytes_received;
} connection;

typedef struct request {
  char *method;
  char *endpoint;
  int content_length;
  char *body;
} client_request;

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

void parser(connection *conn) {
  int method_len = 4;
  char method[method_len + 1];
  snprintf(method, method_len + 1, "%.*s", method_len, conn->received);

  if (strncmp(method, "GET ", method_len) == 0) {
    client_request *request = calloc(1, sizeof(client_request));
    request->method = method;
    get_endpoint(conn, request);
    if (!request->endpoint) {
      close(conn->accepted_fd);
      free(request);
      return;
    }

    if (strcmp(request->endpoint, "/") == 0) {
      send(conn->accepted_fd, index_response, index_response_len, MSG_NOSIGNAL);
    } else {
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
    }
    close(conn->accepted_fd);
    free(request->endpoint);
    free(request);
  } else if (strncmp(method, "POST", method_len) == 0) {
    char *start = strstr(conn->received, "Content-Length: ");

    if (!start) {
      return;
    }
    char *body_start = strstr(conn->received, "\r\n\r\n");
    if (!body_start) {
      return;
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
        return;
      }
      conn->bytes_received += received;
      body_bytes_received = conn->bytes_received - header_length;
      stream_passes += 1;
    }
    conn->received[conn->bytes_received] = '\0';
    client_request *request = malloc(sizeof(client_request));
    request->method = method;
    get_endpoint(conn, request);
    request->content_length = content_length;
    request->body = body_start + 4;
    post_handler(request);
  }
}

void listener(int socket_fd) {
  static char received[BUFFER_SIZE];
  struct sockaddr_in client_addr = {};
  socklen_t client_addr_len = sizeof(client_addr);
  struct epoll_event ready_fds;
  struct epoll_event events[MAX_EVENTS];
  int epollfd = epoll_create1(0);
  int accepted_fd;

  if (epollfd == -1) {
    perror("EPOLL CREATE");
    exit(-1);
  }

  ready_fds.data.fd = socket_fd;
  ready_fds.events = EPOLLIN | EPOLLHUP;

  if (epoll_ctl(epollfd, EPOLL_CTL_ADD, socket_fd, &ready_fds) == -1) {
    perror("EPOLL CONTROL");
    exit(-1);
  }

  while (1) {
    int nfds = epoll_wait(epollfd, events, MAX_EVENTS, -1);
    if (nfds == -1) {
      perror("EPOLL WAIT");
      exit(-1);
    }

    for (int i = 0; i < nfds; i++) {
      int client_fd = events[i].data.fd;
      if (events[i].data.fd == socket_fd) {
        accepted_fd = accept4(socket_fd, (struct sockaddr *)&client_addr,
                              &client_addr_len, SOCK_NONBLOCK);
        if (accepted_fd == -1) {
          perror("ACCEPT");
          continue;
        }
        ready_fds.data.fd = accepted_fd;
        ready_fds.events = EPOLLIN | EPOLLHUP;

        if (epoll_ctl(epollfd, EPOLL_CTL_ADD, accepted_fd, &ready_fds) == -1) {
          perror("EPOLL CTL CLIENT");
          exit(-1);
        }
      } else if (events[i].events & EPOLLIN) {
        int bytes_received = recv(client_fd, &received, BUFFER_SIZE - 1, 0);
        if (bytes_received <= 0) {
          perror("RECEIVED");
          close(client_fd);
          continue;
        }
        static connection conn;
        received[bytes_received] = '\0';
        snprintf(conn.received, sizeof(conn.received), "%s", received);
        conn.accepted_fd = client_fd;
        conn.bytes_received = bytes_received;
        parser(&conn);
      } else if (events[i].events & EPOLLHUP) {
        epoll_ctl(epollfd, EPOLL_CTL_DEL, client_fd, &ready_fds);
        close(client_fd);
        return;
      }
    }
  }
}

int main() {

  load_index();
  signal(SIGPIPE, SIG_IGN);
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
  listener(socket_fd);
  return 0;
}
