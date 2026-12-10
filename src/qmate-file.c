/*
 * qmate - terminal sharing server
 * File transfer subsystem ("qmate-file").
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 *
 * Wire protocol over the SSH subsystem channel (line based, binary safe for
 * file data):
 *   PUT <name> <size>\n  -> "OK\n" then <size> raw bytes -> "DONE\n"
 *   GET <name>\n         -> "SIZE <n>\n" then <n> raw bytes
 *   LIST\n               -> "<name>\t<size>\n"* then "END\n"
 *   DEL <name>\n         -> "OK\n" / "ERR ...\n"
 *   QUIT\n               -> close
 */

#include <libssh/server.h>

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "qmate.h"

#define QMATES_DEFAULT_FILE_QUOTA (5ULL * 1024ULL * 1024ULL * 1024ULL)
#define QMATES_FILE_BUFSZ	  65536

static char *file_dir;
static unsigned long long file_quota = QMATES_DEFAULT_FILE_QUOTA;

static int
valid_name(const char *name)
{
	const char *p;

	if (name == NULL || *name == '\0' || !strcmp(name, ".") ||
	    !strcmp(name, ".."))
		return 0;
	for (p = name; *p; p++) {
		if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
		    (*p >= '0' && *p <= '9') || *p == '.' || *p == '_' ||
		    *p == '-'))
			return 0;
	}
	return 1;
}

static char *
file_path(const char *name)
{
	char *path;

	xasprintf(&path, "%s/%s", file_dir, name);
	return path;
}

/* Sum of regular files directly in file_dir (the store is flat by design). */
static unsigned long long
dir_usage(void)
{
	DIR *d;
	struct dirent *de;
	struct stat st;
	unsigned long long total = 0;

	d = opendir(file_dir);
	if (d == NULL)
		return 0;
	while ((de = readdir(d)) != NULL) {
		char *path;

		if (de->d_name[0] == '.')
			continue;
		xasprintf(&path, "%s/%s", file_dir, de->d_name);
		if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
			total += (unsigned long long)st.st_size;
		free(path);
	}
	closedir(d);
	return total;
}

static void
send_line(ssh_channel ch, const char *fmt, ...)
{
	char buf[512];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(buf, sizeof buf, fmt, ap);
	va_end(ap);
	ssh_channel_write(ch, buf, strlen(buf));
}

/* Read one CRLF/LF-terminated command line. Returns -1 on EOF/error. */
static int
read_line(ssh_channel ch, char *buf, size_t cap)
{
	size_t len = 0;
	char c;

	while (len + 1 < cap) {
		int n = ssh_channel_read(ch, &c, 1, 0);

		if (n <= 0)
			return -1;
		if (c == '\n')
			break;
		if (c != '\r')
			buf[len++] = c;
	}
	buf[len] = '\0';
	return (int)len;
}

/* 会话存活 = 会话 socket 可连接(ro- 符号链接会跟随到真实 socket)。 */
static int
file_session_alive(const char *token)
{
	struct sockaddr_un sa;
	char *path;
	int fd, ret;

	path = get_socket_path(token);
	memset(&sa, 0, sizeof sa);
	sa.sun_family = AF_UNIX;
	if (strlcpy(sa.sun_path, path, sizeof sa.sun_path) >=
	    sizeof sa.sun_path) {
		free(path);
		return 0;
	}
	free(path);

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return 0;
	ret = connect(fd, (struct sockaddr *)&sa, sizeof sa);
	close(fd);
	return ret == 0;
}

void
qmate_spawn_file_server(struct qmate_session *session)
{
	struct qmate_ssh_client *client = &session->ssh_client;
	ssh_channel ch = client->channel;
	const char *env, *home, *token = client->username;
	const char *real_token;
	int read_only;
	char line[512];
	char buf[QMATES_FILE_BUFSZ];

	ssh_set_blocking(client->session, 1);

	/* 必须持有有效会话 token:格式合法 + 会话仍存活。 */
	if (token == NULL || qmate_validate_session_token(token) < 0 ||
	    !file_session_alive(token)) {
		send_line(ch, "ERR invalid-token\n");
		ssh_channel_send_eof(ch);
		ssh_channel_close(ch);
		if (event_base_loopexit(session->ev_base, NULL) < 0)
			qmate_fatal("Cannot stop event loop");
		return;
	}

	read_only = strncmp(token, "ro-", 3) == 0;
	real_token = qmate_resolve_session_token(token);
	set_log_identity(real_token, "file");

	env = getenv("QMATES_FILE_DIR");
	if (env != NULL && *env != '\0')
		file_dir = xstrdup(env);
	else {
		home = getenv("HOME");
		if (home == NULL || *home == '\0')
			home = "/root";
		xasprintf(&file_dir, "%s/qmate-files", home);
	}
	if (mkdir(file_dir, 0700) < 0 && errno != EEXIST)
		qmate_fatal("Cannot create file directory %s", file_dir);

	env = getenv("QMATES_FILE_QUOTA");
	if (env != NULL && *env != '\0')
		file_quota = strtoull(env, NULL, 10);

	qmate_info("file server start dir=%s quota=%llu ip=%s readonly=%d",
	    file_dir, file_quota, client->ip_address, read_only);
	send_line(ch, "READY\n");

	for (;;) {
		if (read_line(ch, line, sizeof line) < 0)
			break;

		if (!strncmp(line, "PUT ", 4)) {
			char name[256];
			unsigned long long size, left;
			char *path;
			FILE *f;

			if (read_only) {
				send_line(ch, "ERR readonly\n");
				continue;
			}
			if (sscanf(line + 4, "%255s %llu", name, &size) != 2 ||
			    !valid_name(name)) {
				send_line(ch, "ERR invalid-name\n");
				continue;
			}
			if (size > file_quota - dir_usage()) {
				send_line(ch, "ERR quota\n");
				continue;
			}
			path = file_path(name);
			f = fopen(path, "wb");
			if (f == NULL) {
				send_line(ch, "ERR open\n");
				free(path);
				continue;
			}
			send_line(ch, "OK\n");
			left = size;
			while (left > 0) {
				size_t want = left > sizeof(buf) ? sizeof(buf) :
				    (size_t)left;
				int n = ssh_channel_read(ch, buf, want, 0);

				if (n <= 0)
					break;
				if (fwrite(buf, 1, n, f) != (size_t)n)
					break;
				left -= n;
			}
			fclose(f);
			if (left > 0) {
				unlink(path);
				send_line(ch, "ERR incomplete\n");
			} else {
				send_line(ch, "DONE\n");
				qmate_info("file upload name=%s size=%llu ip=%s",
				    name, size, client->ip_address);
			}
			free(path);

		} else if (!strncmp(line, "GET ", 4)) {
			const char *name = line + 4;
			char *path;
			FILE *f;
			long size;
			size_t n;

			if (!valid_name(name)) {
				send_line(ch, "ERR invalid-name\n");
				continue;
			}
			path = file_path(name);
			f = fopen(path, "rb");
			if (f == NULL) {
				send_line(ch, "ERR not-found\n");
				free(path);
				continue;
			}
			fseek(f, 0, SEEK_END);
			size = ftell(f);
			rewind(f);
			send_line(ch, "SIZE %ld\n", size);
			while ((n = fread(buf, 1, sizeof buf, f)) > 0) {
				if (ssh_channel_write(ch, buf, n) < 0)
					break;
			}
			fclose(f);
			free(path);
			qmate_info("file download name=%s size=%ld ip=%s",
			    name, size, client->ip_address);

		} else if (!strcmp(line, "LIST")) {
			DIR *d;
			struct dirent *de;

			d = opendir(file_dir);
			if (d != NULL) {
				while ((de = readdir(d)) != NULL) {
					char *path;
					struct stat st;

					if (de->d_name[0] == '.')
						continue;
					xasprintf(&path, "%s/%s", file_dir,
					    de->d_name);
					if (stat(path, &st) == 0 &&
					    S_ISREG(st.st_mode))
						send_line(ch, "%s\t%llu\n",
						    de->d_name,
						    (unsigned long long)st.st_size);
					free(path);
				}
				closedir(d);
			}
			send_line(ch, "END\n");
			qmate_info("file list ip=%s", client->ip_address);

		} else if (!strncmp(line, "DEL ", 4)) {
			const char *name = line + 4;
			char *path;

			if (read_only) {
				send_line(ch, "ERR readonly\n");
				continue;
			}
			if (!valid_name(name)) {
				send_line(ch, "ERR invalid-name\n");
				continue;
			}
			path = file_path(name);
			if (unlink(path) < 0)
				send_line(ch, "ERR not-found\n");
			else {
				send_line(ch, "OK\n");
				qmate_info("file delete name=%s ip=%s", name,
				    client->ip_address);
			}
			free(path);

		} else if (!strcmp(line, "QUIT")) {
			break;
		} else {
			send_line(ch, "ERR unknown-command\n");
		}
	}

	ssh_channel_send_eof(ch);
	ssh_channel_close(ch);
	if (event_base_loopexit(session->ev_base, NULL) < 0)
		qmate_fatal("Cannot stop event loop");
}
