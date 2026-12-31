/* SPDX-License-Identifier: MIT */
/* Copyright (c) 2026 Chris <goabonga@pm.me> */

#include "fixture.h"
#include "server.h"
#include "socket.h"
#include "wire.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>

static void test_default(void)
{
	unsetenv("SDR_GPD_SOCKET");
	CHECK(strcmp(sdr_gpd_socket_default(),
		     "/run/sdr-gpd/sdr-daemon.sock") == 0);
	setenv("SDR_GPD_SOCKET", "/tmp/elsewhere.sock", 1);
	CHECK(strcmp(sdr_gpd_socket_default(), "/tmp/elsewhere.sock") == 0);
	setenv("SDR_GPD_SOCKET", "", 1);
	CHECK(strcmp(sdr_gpd_socket_default(), SDR_GPD_SOCKET_DEFAULT) == 0);
	unsetenv("SDR_GPD_SOCKET");
}

/* Answers a frame of type 7 with its payload in a frame of type 8, and
 * nothing else. */
static int echo(void *context, int type, struct sdr_gpd_reader *request,
		struct sdr_gpd_wire *answer)
{
	int *calls = context;

	(*calls)++;
	if (type != 7)
		return 0;
	sdr_gpd_put_bytes(answer, request->p, request->left);
	return 8;
}

static int connect_to(const char *path)
{
	struct sockaddr_un address;
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);

	if (fd < 0 || sdr_gpd_unix_address(&address, path) != 0 ||
	    connect(fd, (const struct sockaddr *)&address, sizeof(address)) !=
		0) {
		if (fd >= 0)
			close(fd);
		return -1;
	}
	return fd;
}

/* A client in a process of its own: 0 when a frame of a type got the
 * answer expected, 3 when it got none. */
static pid_t client(const char *path, int type)
{
	pid_t pid = fork();

	if (pid == 0) {
		struct sdr_gpd_wire answer;
		int fd = connect_to(path), got = 0, error;

		if (fd < 0)
			_exit(2);
		sdr_gpd_wire_init(&answer);
		if (sdr_gpd_frame_send(fd, type, "hello", 5) != 0)
			_exit(2);
		error = sdr_gpd_frame_recv(fd, &got, &answer);
		if (error == ECONNRESET)
			_exit(3);
		_exit(!error && got == 8 && answer.size == 5 &&
			      memcmp(answer.data, "hello", 5) == 0
			  ? 0
			  : 1);
	}
	return pid;
}

static int status_of(pid_t pid)
{
	int status;

	if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
		return -1;
	return WEXITSTATUS(status);
}

static void test_serve(void)
{
	struct sdr_gpd_server server;
	char path[4096];
	struct stat st;
	int calls = 0;
	pid_t pid;

	snprintf(path, sizeof(path), "%s/serve.sock", fixture_root);
	CHECK(sdr_gpd_server_open(&server, path, 0660) == 0);
	CHECK(stat(path, &st) == 0 && S_ISSOCK(st.st_mode));
	CHECK((st.st_mode & 0777U) == 0660);
	/* Nobody asks: the wait times out. */
	CHECK(sdr_gpd_server_serve(&server, 10, echo, &calls) == 0);
	CHECK(calls == 0);

	pid = client(path, 7);
	CHECK(sdr_gpd_server_serve(&server, 5000, echo, &calls) == 1);
	CHECK(status_of(pid) == 0);
	CHECK(calls == 1);
	/* A request the handler does not answer closes the connection. */
	pid = client(path, 99);
	CHECK(sdr_gpd_server_serve(&server, 5000, echo, &calls) == 1);
	CHECK(status_of(pid) == 3);
	CHECK(calls == 2);

	sdr_gpd_server_close(&server);
	/* The socket file goes with the server. */
	CHECK(access(path, F_OK) != 0);
	sdr_gpd_server_close(&server);
}

static void test_stale_socket(void)
{
	struct sdr_gpd_server first, second;
	char path[4096];

	/* A socket file left by a daemon that is gone is replaced... */
	snprintf(path, sizeof(path), "%s/stale.sock", fixture_root);
	CHECK(sdr_gpd_server_open(&first, path, 0600) == 0);
	close(first.fd);
	CHECK(sdr_gpd_server_open(&second, path, 0600) == 0);
	sdr_gpd_server_close(&second);

	/* ...but nothing else is. */
	fixture_put("regular", "x");
	snprintf(path, sizeof(path), "%s/regular", fixture_root);
	CHECK(sdr_gpd_server_open(&second, path, 0600) == EADDRINUSE);
	CHECK(sdr_gpd_server_open(&second, "/nonexistent/dir/daemon.sock",
				  0600) == ENOENT);
	memset(path, 'a', 200);
	path[200] = '\0';
	CHECK(sdr_gpd_server_open(&second, path, 0600) == ENAMETOOLONG);
}

static void test_bad_client(void)
{
	struct sdr_gpd_server server;
	char path[4096];
	int calls = 0, fd;
	pid_t pid;

	snprintf(path, sizeof(path), "%s/bad.sock", fixture_root);
	CHECK(sdr_gpd_server_open(&server, path, 0600) == 0);
	/* A client that sends noise is dropped without reaching the
	 * handler, and the next one served. */
	fd = connect_to(path);
	CHECK(fd >= 0);
	if (fd >= 0) {
		CHECK(write(fd, "garbage garbage garbage garbage", 32) == 32);
		CHECK(sdr_gpd_server_serve(&server, 1000, echo, &calls) == 1);
		close(fd);
	}
	CHECK(calls == 0);
	pid = client(path, 7);
	CHECK(sdr_gpd_server_serve(&server, 5000, echo, &calls) == 1);
	CHECK(status_of(pid) == 0);
	sdr_gpd_server_close(&server);
}

int main(void)
{
	fixture_init();
	test_default();
	test_serve();
	test_stale_socket();
	test_bad_client();
	fixture_free();
	if (failures)
		return 1;
	puts("server tests passed");
	return 0;
}
