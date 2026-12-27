// SPDX-License-Identifier: GPL-2.0-only
// Lets programs of root open X11 windows, for example those that ask for a password first. The X server accepts only programs of
// the user who started it, until one of these asks it to accept others too. So labwc starts this program in place of the X server
// (labw10-session names it in WLR_XWAYLAND). It starts the real one, waits until that is ready, and asks it to accept root. Only
// then it tells labwc that the server is ready. No other program gets through to the server before, so even the first may be one
// of root. If something fails here, the X server starts as it would without this program.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <xcb/xcb.h>

// Like "xhost +si:localuser:root"
static void accept_root(const struct sockaddr_un *address, socklen_t size)
{
	static const char root[] = "localuser\0root";
	const int line = socket(AF_UNIX, SOCK_STREAM, 0);
	if (line < 0 || connect(line, (const struct sockaddr *)address, size)) {
		perror("labw10-xwayland");
		return;
	}
	xcb_connection_t *server = xcb_connect_to_fd(line, NULL);
	const xcb_void_cookie_t request = xcb_change_hosts_checked(server, XCB_HOST_MODE_INSERT, XCB_FAMILY_SERVER_INTERPRETED, sizeof(root) - 1, (const uint8_t *)root);
	xcb_generic_error_t *refused = xcb_request_check(server, request); // waits for the answer
	if (refused || xcb_connection_has_error(server))
		fputs("labw10-xwayland: the X server does not accept programs of root\n", stderr);
	free(refused);
	xcb_disconnect(server);
}

int main(int argc, char **argv)
{
	int ready = 0, stays = 0;
	for (int i = 1; i + 1 < argc; i++) {
		if (!strcmp(argv[i], "-displayfd"))
			ready = i + 1; // the number of the file into which the server writes a line when it is ready
		else if (!strcmp(argv[i], "-terminate"))
			stays = atoi(argv[i + 1]); // for so many seconds after the last program. Without this number, it would end after our visit.
	}

	// The server opens its usual doors only when labwc knows that it is ready. So it gets one more, and Linux chooses the name of it.
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	socklen_t size = sizeof(address);
	const int door = socket(AF_UNIX, SOCK_STREAM, 0);
	int answer[2];
	char *more[argc + 3], numbers[2][16];
	if (ready && stays > 0 && door >= 0 && !bind(door, (struct sockaddr *)&address, sizeof(address.sun_family)) && !listen(door, 1) &&
		!getsockname(door, (struct sockaddr *)&address, &size) && !pipe(answer)) {
		const int labwc = atoi(argv[ready]);
		const pid_t server = fork();
		if (server > 0) {
			dup2(answer[0], STDIN_FILENO);
			dup2(labwc, STDOUT_FILENO);
			close_range(3, ~0U, 0); // labwc sees from some of these files that the server has ended, but only if nobody else has them.
			char text[32];
			if (fgets(text, sizeof(text), stdin)) {
				accept_root(&address, size);
				fputs(text, stdout);
			}
			return 0;
		}
		if (!server) {
			memcpy(more, argv, argc * sizeof(*argv));
			snprintf(numbers[0], sizeof(numbers[0]), "%d", answer[1]);
			snprintf(numbers[1], sizeof(numbers[1]), "%d", door);
			more[ready] = numbers[0];
			more[argc] = "-initfd";
			more[argc + 1] = numbers[1];
			more[argc + 2] = NULL;
			argv = more;
			close(answer[0]);
			close(labwc);
		}
	}
	execvp("Xwayland", argv);
	perror("Xwayland");
	return 1;
}
