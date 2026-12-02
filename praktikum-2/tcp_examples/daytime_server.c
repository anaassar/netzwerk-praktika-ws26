#define _POSIX_C_SOURCE 200809L

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include "Socket.h"

//LAB A2: RFC 867: el servicio daytime escucha en el puerto 13
//LAB    Se usa si no se indica otro puerto como argumento. Es menor que 1024: necesita privilegios.
#define DAYTIME_PORT (13)
#define BUFFER_SIZE  (128)


int
main(int argc, char **argv)
{
    int fd, client_fd;
    int on = 1, off = 0;
    struct sockaddr_in6 server_addr;
    char buf[BUFFER_SIZE];
    time_t now;
    struct tm local_time;
    size_t len;

    //EXP: Puerto 13 por defecto (RFC 867); opcionalmente otro puerto como argumento.
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [port]\n", argv[0]);
        return EXIT_FAILURE;
    }

    //EXP: Evita que el proceso termine si escribe en una conexion ya cerrada; el error lo devuelve Send().
    signal(SIGPIPE, SIG_IGN);

    //EXP: Socket TCP IPv6. Con IPV6_V6ONLY = 0 acepta tambien clientes IPv4 (::ffff:a.b.c.d).
    //LAB A2: Servidor Daytime basado en TCP
    //LAB    Socket(familia, tipo, protocolo) crea el socket y devuelve su descriptor:
    //LAB    AF_INET6: familia IPv6 (direcciones sockaddr_in6).
    //LAB    SOCK_STREAM: flujo de bytes fiable y ordenado, es decir, TCP (SOCK_DGRAM sería UDP).
    //LAB    0: protocolo por defecto para ese tipo; con SOCK_STREAM es TCP.
    fd = Socket(AF_INET6, SOCK_STREAM, 0);

    //EXP: En FreeBSD net.inet6.ip6.v6only = 1, por eso lo desactivamos explicitamente.
    Setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &off, sizeof(off));

    //EXP: Permite reiniciar el servidor enseguida aunque el puerto siga en TIME_WAIT.
    Setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));

    //EXP: memset deja sin6_addr a cero, es decir :: (in6addr_any): todas las direcciones locales.
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin6_family = AF_INET6;

#ifdef HAVE_SIN_LEN
    server_addr.sin6_len = sizeof(server_addr);
#endif

    server_addr.sin6_port = htons(argc == 2 ? Parse_port(argv[1]) : DAYTIME_PORT);

    Bind(fd, (struct sockaddr *)&server_addr,
         sizeof(server_addr));

    //EXP: Convierte fd en un socket de escucha; las conexiones nuevas se aceptan con Accept().
    Listen(fd, SOMAXCONN);

    printf("Daytime server listening on port %u...\n", (unsigned)ntohs(server_addr.sin6_port));
    fflush(stdout);

    //EXP: Servidor iterativo: atiende un cliente cada vez.
    for (;;) {
        //EXP: Accept() crea un socket nuevo (client_fd) solo para este cliente; fd sigue escuchando.

        client_fd = Accept(fd, NULL, NULL);

        if (client_fd < 0) {
            continue;
        }

        //EXP: Hora actual -> struct tm local -> texto legible.
        time(&now);
        localtime_r(&now, &local_time);
        len = strftime(buf, sizeof(buf), "%a %b %d %H:%M:%S %Y\n", &local_time);

        //EXP: RFC 867: enviar la fecha y hora y cerrar la conexion. Los datos del cliente se descartan.
        //LAB A2: RFC 867: al conectarse el cliente, se le envía la fecha y la hora
        //LAB    client_fd: conexión de este cliente; buf y len: el texto y su longitud.
        //LAB    No espera ninguna petición: basta con que el cliente se conecte. >= 0: se envió todo.
        if (Send_all(client_fd, buf, len) >= 0) {
            printf("Sent time to client.\n");
            fflush(stdout);

            Shutdown(client_fd, SHUT_WR);
            while (Recv(client_fd, buf, sizeof(buf), 0) > 0){
                
            }
        }

        //LAB A2: RFC 867: el servidor cierra la conexión después de enviar la hora
        //LAB    Cierra solo client_fd; fd sigue escuchando y el bucle acepta al siguiente cliente.
        Close(client_fd);
    }

    Close(fd);
    return EXIT_SUCCESS;
}
