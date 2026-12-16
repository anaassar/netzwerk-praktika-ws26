/*
 * gamepeer.c - Gamepeer para 4 en raya (Vier gewinnt) sobre UDP.
 * Solo comunicacion Gamepeer-Gamepeer, con cblib (eventos) y 4clib (tablero).
 *
 * Uso: gamepeer <puerto_local> <ip_peer> <puerto_peer> <jugador 1|2>
 * El jugador 1 (X) empieza. Se juega escribiendo una columna 0..6 y Enter.
 *
 * Mensajes (TLV): Type(16) Length(16) Payload, relleno a 4 bytes, orden de red.
 *   0 MOVE(seq32, column8)   1 MOVE_ACK(seq32)
 *   2 HEARTBEAT(datos)       3 HEARTBEAT_RESP(eco)   4 ERROR(code32, ...)
 */

#define _DEFAULT_SOURCE   /* inet_pton y ssize_t con -std=c99 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include "Socket.h"
#include "cblib.h"
#include "4clib.h"

#define MOVE           0
#define MOVE_ACK       1
#define HEARTBEAT      2
#define HEARTBEAT_RESP 3
#define ERROR          4

#define ERR_TYPE   1
#define ERR_LENGTH 2
#define ERR_MOVE   3

#define BUFFER_SIZE 1500

enum state { MY_TURN, WAIT_ACK, PEER_TURN };

static int fd;
static struct sockaddr_in peer;
static enum state state;
static int me, other;        /* PLAYER_1 o PLAYER_2 */
static uint32_t my_seq = 1;      /* seq de mi proximo MOVE */
static uint32_t peer_seq = 1;    /* seq que espero del peer */
static int moves;            /* jugadas hechas, 42 = tablero lleno */

/* Arma el TLV con relleno a 4 bytes y lo envia al peer. */
static void
send_msg(uint16_t type, const void *payload, uint16_t len)
{
	char buf[BUFFER_SIZE];
	uint16_t t = htons(type), l = htons(len);
	size_t total = 4 + ((len + 3) & ~3u);

	memset(buf, 0, total);
	memcpy(buf, &t, 2);
	memcpy(buf + 2, &l, 2);
	memcpy(buf + 4, payload, len);
	Sendto(fd, buf, total, 0, (struct sockaddr *)&peer, sizeof(peer));
}

static void
send_ack(uint32_t seq)
{
	uint32_t s = htonl(seq);

	send_msg(MOVE_ACK, &s, 4);
}

/* ERROR: code32 + extra (type16, type16+len16 o seq32 segun el codigo). */
static void
send_error(uint32_t code, const void *extra, uint16_t extra_len)
{
	char p[8];
	uint32_t c = htonl(code);

	memcpy(p, &c, 4);
	memcpy(p + 4, extra, extra_len);
	send_msg(ERROR, p, 4 + extra_len);
}

/* Fin de partida: alguien gano o el tablero esta lleno (4clib no ve el empate). */
static void
check_end(void)
{
	int w = winner();

	if (w == 0 && moves < NUMBER_OF_ROWS * NUMBER_OF_COLUMNS)
		return;
	if (w == me)
		printf("You won.\n");
	else if (w == other)
		printf("You lost.\n");
	else
		printf("Draw.\n");
	exit(EXIT_SUCCESS);
}

static void
prompt(void)
{
	if (state == MY_TURN)
		printf("Your turn, column (0-%d): ", NUMBER_OF_COLUMNS - 1);
	else
		printf("Waiting for peer...\n");
	fflush(stdout);
}

/* Evento: el jugador escribe una columna. */
static void
on_stdin(void *arg)
{
	char line[64];
	char p[5];
	uint32_t s;
	ssize_t n;
	int col;

	(void)arg;
	n = read(0, line, sizeof(line) - 1);
	if (n <= 0)
		exit(EXIT_SUCCESS);      /* EOF: salir, si no cblib entra en bucle */
	line[n] = '\0';
	if (state != MY_TURN) {
		printf("Not your turn.\n");
		return;
	}
	if (sscanf(line, "%d", &col) != 1 || !valid_move(col)) {
		printf("Invalid column.\n");
		prompt();
		return;
	}
	make_move(col, me);
	moves++;
	print_board();
	s = htonl(my_seq);
	memcpy(p, &s, 4);
	p[4] = (char)col;
	send_msg(MOVE, p, 5);
	state = WAIT_ACK;
	prompt();
}

/* Evento: llega un paquete UDP. */
static void
on_socket(void *arg)
{
	char buf[BUFFER_SIZE];
	uint16_t type, len, t, l;
	uint32_t seq, code;
	ssize_t n;
	int col;

	(void)arg;
	n = Recvfrom(fd, buf, sizeof(buf), 0, NULL, NULL);
	if (n < 4)
		return;
	memcpy(&type, buf, 2);
	memcpy(&len, buf + 2, 2);
	type = ntohs(type);
	len = ntohs(len);

	/* longitud invalida: no cabe en el paquete o no es la del tipo */
	if (4 + len > n ||
	    (type == MOVE && len != 5) || (type == MOVE_ACK && len != 4) ||
	    (type == ERROR && len < 4)) {
		t = htons(type);
		l = htons(len);
		memcpy(buf, &t, 2);
		memcpy(buf + 2, &l, 2);
		send_error(ERR_LENGTH, buf, 4);
		return;
	}

	switch (type) {
	case MOVE:
		memcpy(&seq, buf + 4, 4);
		seq = ntohl(seq);
		col = (unsigned char)buf[8];
		if (state == PEER_TURN && seq == peer_seq && valid_move(col)) {
			make_move(col, other);
			moves++;
			peer_seq++;
			send_ack(seq);
			print_board();
			check_end();
			state = MY_TURN;
			prompt();
		} else if (seq + 1 == peer_seq) {
			send_ack(seq);   /* MOVE repetido: el peer no recibio el ACK */
		} else {
			send_error(ERR_MOVE, buf + 4, 4);
		}
		break;
	case MOVE_ACK:
		memcpy(&seq, buf + 4, 4);
		if (state == WAIT_ACK && ntohl(seq) == my_seq) {
			my_seq++;
			check_end();
			state = PEER_TURN;
		}
		break;
	case HEARTBEAT:
		send_msg(HEARTBEAT_RESP, buf + 4, len);
		break;
	case HEARTBEAT_RESP:
		break;
	case ERROR:
		memcpy(&code, buf + 4, 4);
		printf("ERROR received, code %u.\n", (unsigned)ntohl(code));
		break;
	default:
		t = htons(type);
		send_error(ERR_TYPE, &t, 2);
	}
}

int
main(int argc, char *argv[])
{
	struct sockaddr_in local;
	int player;

	if (argc != 5 || ((player = atoi(argv[4])) != 1 && player != 2)) {
		fprintf(stderr, "Usage: %s <local_port> <peer_ip> <peer_port> <1|2>\n", argv[0]);
		return EXIT_FAILURE;
	}

	memset(&local, 0, sizeof(local));
	local.sin_family = AF_INET;
	local.sin_addr.s_addr = htonl(INADDR_ANY);
	local.sin_port = htons(atoi(argv[1]));

	memset(&peer, 0, sizeof(peer));
	peer.sin_family = AF_INET;
	peer.sin_port = htons(atoi(argv[3]));
	if (inet_pton(AF_INET, argv[2], &peer.sin_addr) != 1) {
		fprintf(stderr, "Invalid IP address: %s\n", argv[2]);
		return EXIT_FAILURE;
	}

	fd = Socket(AF_INET, SOCK_DGRAM, 0);
	Bind(fd, (struct sockaddr *)&local, sizeof(local));

	me = (player == 1) ? PLAYER_1 : PLAYER_2;
	other = -me;
	state = (player == 1) ? MY_TURN : PEER_TURN;

	init_4clib();
	init_cblib();
	register_fd_callback(fd, on_socket, NULL);
	register_stdin_callback(on_stdin, NULL);
	print_board();
	prompt();
	handle_events();
	return EXIT_SUCCESS;
}
