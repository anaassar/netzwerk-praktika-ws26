#define _POSIX_C_SOURCE 200809L

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include "Socket.h"

#define BUFFER_SIZE (1 << 16)

int main(int argc, char **argv)
{
    int fd, max_fd;
    int stdin_open = 1;
    struct sockaddr_in server_addr4;
    struct sockaddr_in6 server_addr6;
    struct sockaddr *server_addr;
    socklen_t addr_len;
    unsigned short port;
    fd_set readfds;
    ssize_t len;
    char buf[BUFFER_SIZE];

    // EXP: IP del servidor (IPv4 o IPv6) y puerto como argumentos.
    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return EXIT_FAILURE;
    }

    // EXP: Si el servidor cierra mientras enviamos, Send() devuelve -1 (EPIPE) en vez de matar el proceso.
    signal(SIGPIPE, SIG_IGN);

    port = Parse_port(argv[2]);

    // EXP: Primero probamos si la direccion es IPv6, si no IPv4 (igual que inet_pton() en udp_examples).
    memset(&server_addr6, 0, sizeof(server_addr6));
    memset(&server_addr4, 0, sizeof(server_addr4));

    if (inet_pton(AF_INET6, argv[1], &server_addr6.sin6_addr) == 1)
    {
        server_addr6.sin6_family = AF_INET6;
#ifdef HAVE_SIN_LEN
        server_addr6.sin6_len = sizeof(server_addr6);
#endif
        server_addr6.sin6_port = htons(port);
        server_addr = (struct sockaddr *)&server_addr6;
        addr_len = sizeof(server_addr6);
    }
    else if (inet_pton(AF_INET, argv[1], &server_addr4.sin_addr) == 1)
    {
        server_addr4.sin_family = AF_INET;
#ifdef HAVE_SIN_LEN
        server_addr4.sin_len = sizeof(server_addr4);
#endif
        server_addr4.sin_port = htons(port);
        server_addr = (struct sockaddr *)&server_addr4;
        addr_len = sizeof(server_addr4);
    }
    else
    {
        fprintf(stderr, "Invalid IP address: %s\n", argv[1]);
        return EXIT_FAILURE;
    }

    // EXP: Socket TCP de la familia correcta y conexion (three-way handshake) con el servidor.

    fd = Socket(server_addr->sa_family, SOCK_STREAM, 0);
    Connect(fd, server_addr, addr_len);

    printf("Connected to server.\n");
    fflush(stdout);

    // EXP: El cliente termina solo cuando el servidor cierra la conexion (Recv() devuelve 0).
    for (;;)
    {
        // LAB: No hay un orden de pregunta y respuesta
        // EXP: select() modifica readfds, por eso lo reconstruimos en cada vuelta.
        FD_ZERO(&readfds);    // vacia lo q revisamos
        FD_SET(fd, &readfds); // apunta al socket del servidor
        max_fd = fd;          // guarda el descriptor mas alto para select()

        // EXP: Despues de EOF en stdin ya no lo supervisamos (si no, select() lo marcaria siempre como listo).
        if (stdin_open)
        {
            FD_SET(STDIN_FILENO, &readfds);
            if (STDIN_FILENO > max_fd)
            {
                max_fd = STDIN_FILENO;
            }
        }

        // EXP: Espera sin timeout hasta que stdin o el socket tengan datos.

        Select(max_fd + 1, &readfds, NULL, NULL, NULL);

        // LAB: No hay ningun mensaje fijo
        // EXP: stdin abierto y listo para leer (el usuario escribio algo o Ctrl+D).
        if (stdin_open && FD_ISSET(STDIN_FILENO, &readfds))
        {
            len = Read(STDIN_FILENO, buf, sizeof(buf));

            if (len == 0) //
            {
                // EXP: EOF (Ctrl+D): half-close. Enviamos FIN pero seguimos recibiendo.
                printf("\nInput closed. Shutting down sending.\n");
                fflush(stdout);

                Shutdown(fd, SHUT_WR);
                stdin_open = 0;
            }
            else if (
                Send_all(fd, buf, (size_t)len) < 0)
            {
                break;
            }
        }

        // EXP: El socket del servidor tiene datos para leer
        if (FD_ISSET(fd, &readfds))
        {
            //LAB: No interpreta los datos, solo los muestra
            len = Recv(fd, buf, sizeof(buf), 0);

            if (len < 0)
            {
                break;
            }

            if (len == 0)
            {
                // EXP: El servidor cerro su direccion de envio: no llegaran mas datos.
                printf("\nServer closed the connection.\n");
                break;
            }

            fwrite(buf, 1, (size_t)len, stdout);
            fflush(stdout);
        }
    }

    Close(fd);
    return EXIT_SUCCESS;
}
