#include <arpa/inet.h>
#include <err.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#define BUFFER_SIZE 8912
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
    printf("Malformed Request\n");
    return;
  }
  int endpoint_len = (end - start) + 1;
  printf("Length of endpoint: %d\n", endpoint_len);
  char endpoint[endpoint_len];
  snprintf(endpoint, sizeof(endpoint), "%.*s", endpoint_len, start);

  request->endpoint = endpoint;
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
    char *http_response = "HTTP/1.1 200 OK\r\nContent-Type:text/html\r\n\r\n";
    int bytes_sent =
        send(conn->accepted_fd, http_response, strlen(http_response), 0);
    if (bytes_sent == -1) {
      perror("Response Header: ");
    }

    client_request *request = malloc(sizeof(client_request));
    request->method = method;
    get_endpoint(conn, request);
    get_handler(request->endpoint);
    bytes_sent = send(conn->accepted_fd, buffer, 2048, 0);

    if (bytes_sent == -1) {
      perror("SEND");
      return;
    }

    memset(buffer, 0, bytes_read);
    close(conn->accepted_fd);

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

connection *listener(int socket_fd) {
  static char received[BUFFER_SIZE];
  struct sockaddr_in client_addr = {};
  socklen_t client_addr_len = sizeof(client_addr);
  while (1) {
    int accepted_fd =
        accept(socket_fd, (struct sockaddr *)&client_addr, &client_addr_len);
    if (accepted_fd == -1) {
      perror("ACCEPT");
      return NULL;
    }
    char client_ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &client_addr.sin_addr, client_ip, INET_ADDRSTRLEN);
    int client_port = ntohs(client_addr.sin_port);
    printf("connection accepted from %s:%d\n", client_ip, client_port);

    int bytes_received = recv(accepted_fd, &received, BUFFER_SIZE - 1, 0);
    if (bytes_received <= 0) {
      perror("RECEIVED");
      close(accepted_fd);
    }
    connection *conn = malloc(sizeof(connection));
    if (!conn)
      return NULL;
    received[bytes_received] = '\0';
    snprintf(conn->received, sizeof(conn->received), "%s", received);
    conn->accepted_fd = accepted_fd;
    conn->bytes_received = bytes_received;
    return conn;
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
  if (listen(socket_fd, 0) == -1) {
    perror("LISTEN");
    return 1;
  }

  printf("Listening on port %d\n", ntohs(internet_socket.sin_port));
  while (1) {
    connection *conn = listener(socket_fd);
    if (!conn)
      return -1;
    parser(conn);
  }
  return 0;
}
