/*
 * qmate - terminal sharing server
 * Derived from tmate-ssh-server (MIT); see the NOTICE file.
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 */

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <libssh/libssh.h>
#include <sys/stat.h>
#include <sys/param.h>
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#ifdef HAVE_CURSES_H
#include <curses.h>
#else
#include <ncurses.h>
#endif
#include <term.h>
#include <time.h>
#include <fcntl.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include "qmate.h"

static char *cmdline;
static char *cmdline_end;

struct qmate_settings _qmate_settings = {
	.keys_dir        	= QMATES_SSH_DEFAULT_KEYS_DIR,
	.ssh_port        	= QMATES_SSH_DEFAULT_PORT,
	.ssh_port_advertized    = -1,
	.websocket_hostname  	= NULL,
	.bind_addr	 	= NULL,
	.websocket_port      	= QMATES_DEFAULT_WEBSOCKET_PORT,
	.qmate_host      	= NULL,
	.log_level      	= LOG_INFO,
	.use_proxy_protocol	= false,
	.authorized_keys_only	= false,
};

struct qmate_settings *qmate_settings = &_qmate_settings;

extern int server_fd;
extern void server_send_exit(void);
void request_server_termination(void)
{
	if (server_fd) {
		server_send_exit();
	} else
		exit(1);
}

static void usage(void)
{
	fprintf(stderr, "usage: qmate-ssh-server [-A] [-b ip] [-h hostname] [-k keys_dir] [-p listen_port] [-q ssh_port_advertized] [-w websocket_hostname] [-z websocket_port] [-x] [-v]\n");
}

static char* get_full_hostname(void)
{
	struct addrinfo hints, *info;
	char hostname[1024];
	int gai_result;
	char *ret;

	if (gethostname(hostname, sizeof(hostname)) < 0)
		qmate_fatal("cannot get hostname");
	hostname[1023] = '\0';

	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_UNSPEC; /*either IPV4 or IPV6*/
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_CANONNAME;

	if ((gai_result = getaddrinfo(hostname, NULL, &hints, &info)) != 0) {
		qmate_info("cannot lookup hostname: %s", gai_strerror(gai_result));
		return xstrdup(hostname);
	}

	ret = xstrdup(info->ai_canonname);

	freeaddrinfo(info);
	return ret;
}
#include <langinfo.h>
#include <locale.h>

static void setup_locale(void)
{
	const char *s;

	if (setlocale(LC_CTYPE, "en_US.UTF-8") == NULL) {
		if (setlocale(LC_CTYPE, "") == NULL)
			qmate_fatal("invalid LC_ALL, LC_CTYPE or LANG");
		s = nl_langinfo(CODESET);
		if (strcasecmp(s, "UTF-8") != 0 &&
		    strcasecmp(s, "UTF8") != 0)
			qmate_fatal("need UTF-8 locale (LC_CTYPE) but have %s", s);
	}

	setlocale(LC_TIME, "");
	tzset();
}

static int check_owned_directory_mode(const char *path, mode_t expected_mode)
{
	struct stat stat;
	if (lstat(path, &stat))
		return -1;

	if (!S_ISDIR(stat.st_mode))
		return -1;

	if (stat.st_uid != getuid())
		return -1;

	if ((stat.st_mode & 07777) != expected_mode)
		return -1;

	return 0;
}

int main(int argc, char **argv, char **envp)
{
	int opt;

	while ((opt = getopt(argc, argv, "Ab:h:k:p:q:w:z:xv")) != -1) {
		switch (opt) {
		case 'A':
			qmate_settings->authorized_keys_only = true;
			break;
		case 'b':
			qmate_settings->bind_addr = xstrdup(optarg);
			break;
		case 'h':
			qmate_settings->qmate_host = xstrdup(optarg);
			break;
		case 'k':
			qmate_settings->keys_dir = xstrdup(optarg);
			break;
		case 'p':
			qmate_settings->ssh_port = atoi(optarg);
			break;
		case 'q':
			qmate_settings->ssh_port_advertized = atoi(optarg);
			break;
		case 'w':
			qmate_settings->websocket_hostname = xstrdup(optarg);
			break;
		case 'z':
			qmate_settings->websocket_port = atoi(optarg);
			break;
		case 'x':
			qmate_settings->use_proxy_protocol = true;
			break;
		case 'v':
			qmate_settings->log_level++;
			break;
		default:
			usage();
			return 1;
		}
	}

	init_logging(qmate_settings->log_level);

	setup_locale();

	if (!qmate_settings->qmate_host)
		qmate_settings->qmate_host = get_full_hostname();

	cmdline = *argv;
	cmdline_end = *envp;

	qmate_preload_trace_lib();
	qmate_catch_sigsegv();
	qmate_init_rand();

	if ((mkdir(QMATES_WORKDIR, 0700)             < 0 && errno != EEXIST) ||
	    (mkdir(QMATES_WORKDIR "/sessions", 0700) < 0 && errno != EEXIST) ||
	    (mkdir(QMATES_WORKDIR "/jail", 0700)     < 0 && errno != EEXIST))
		qmate_fatal("Cannot prepare session in " QMATES_WORKDIR);

	if ((chmod(QMATES_WORKDIR, 0700)             < 0) ||
	    (chmod(QMATES_WORKDIR "/sessions", 0700) < 0) ||
	    (chmod(QMATES_WORKDIR "/jail", 0700)     < 0))
		qmate_fatal("Cannot prepare session in " QMATES_WORKDIR);

	if (check_owned_directory_mode(QMATES_WORKDIR, 0700) ||
	    check_owned_directory_mode(QMATES_WORKDIR "/sessions", 0700) ||
	    check_owned_directory_mode(QMATES_WORKDIR "/jail", 0700))
		qmate_fatal(QMATES_WORKDIR " and subdirectories has incorrect ownership/mode. "
			    "Try deleting " QMATES_WORKDIR " and try again");

	qmate_ssh_server_main(qmate_session,
			      qmate_settings->keys_dir, qmate_settings->bind_addr, qmate_settings->ssh_port);
	return 0;
}

char *get_socket_path(const char *_token)
{
	char *path;
	char *token = xstrdup(_token);

	for (char *c = token; *c; c++) {
		if (*c == '/' || *c == '.')
			*c = '=';
	}

	xasprintf(&path, QMATES_WORKDIR "/sessions/%s", token);
	free(token);
	return path;
}

static const char *session_end_ip;

static void
log_session_end(void)
{
	qmate_info("session end ip=%s reason=%s",
	    session_end_ip ? session_end_ip : "unknown", log_get_exit_reason());
}

/* Read-only viewers connect with a separate random "ro-<token>" whose symlink
 * points at the real session. Resolve it so all viewers of one session share
 * the same log tag; the SSH token itself (and socket path) is left unchanged.
 * Shared with the file subsystem for token/session checks. */
const char *
qmate_resolve_session_token(const char *token)
{
	static char real[QMATES_TOKEN_LEN + 1];
	char path[PATH_MAX];
	ssize_t n;

	if (strncmp(token, "ro-", 3) != 0)
		return token;

	snprintf(path, sizeof path, QMATES_WORKDIR "/sessions/%s", token);
	n = readlink(path, real, sizeof(real) - 1);
	if (n <= 0)
		return token;
	real[n] = '\0';
	return real;
}

void set_session_token(struct qmate_session *session, const char *token)
{
	const char *log_token = qmate_resolve_session_token(token);

	session->session_token = xstrdup(token);
	socket_path = get_socket_path(token);

	xasprintf((char **)&session->obfuscated_session_token, "%.4s...", log_token);

	size_t size = cmdline_end - cmdline;
	memset(cmdline, 0, size);
	snprintf(cmdline, size-1, "qmate-ssh-server [%s] %s %s",
		qmate_session->obfuscated_session_token,
		session->ssh_client.role == QMATES_ROLE_DAEMON ? "(daemon)" : "(pty client)",
		session->ssh_client.ip_address);

	/* One stable tag per session across daemon and viewer processes.
	 * set_log_identity is a no-op on a second call (e.g. websocket rename),
	 * so a process never drifts its tag mid-session. */
	if (set_log_identity(log_token,
	    session->ssh_client.role == QMATES_ROLE_DAEMON ? "daemon" : "viewer")) {
		session_end_ip = session->ssh_client.ip_address;
		atexit(log_session_end);
		qmate_info("session begin ip=%s token=%s", session_end_ip,
		    session->obfuscated_session_token);
		if (log_token != token)
			qmate_info("session alias %s -> %s", token,
			    log_get_session_id());
	}
}

void close_fds_except(int *fd_to_preserve, int num_fds)
{
	int fd, i, preserve;

	for (fd = 0; fd < 1024; fd++) {
		preserve = 0;
		for (i = 0; i < num_fds; i++)
			if (fd_to_preserve[i] == fd)
				preserve = 1;

		if (!preserve)
			close(fd);
	}
}

void get_in_jail(void)
{
	struct passwd *pw;
	uid_t uid;
	gid_t gid;

	pw = getpwnam(QMATES_JAIL_USER);
	if (!pw) {
		qmate_fatal("Cannot get the /etc/passwd entry for %s",
			    QMATES_JAIL_USER);
	}
	uid = pw->pw_uid;
	gid = pw->pw_gid;

	if (getuid() != 0)
		qmate_fatal("Need root privileges to create the jail");

	if (chroot(QMATES_WORKDIR "/jail") < 0)
		qmate_fatal("Cannot chroot()");

	if (chdir("/") < 0)
		qmate_fatal("Cannot chdir()");

#ifdef IS_LINUX
	if (unshare(CLONE_NEWPID | CLONE_NEWIPC | CLONE_NEWNS | CLONE_NEWNET) < 0)
		qmate_fatal("Cannot create new namespace");
#endif

	if (setgroups(1, (gid_t[]){gid}) < 0)
		qmate_fatal("Cannot setgroups()");

#if defined(HAVE_SETRESGID)
	if (setresgid(gid, gid, gid) < 0)
		qmate_fatal("Cannot setresgid() %d", gid);
#elif defined(HAVE_SETREGID)
	if (setregid(gid, gid) < 0)
		qmate_fatal("Cannot setregid()");
#else
	if (setgid(gid) < 0)
		qmate_fatal("Cannot setgid()");
#endif

#if defined(HAVE_SETRESUID)
	if (setresuid(uid, uid, uid) < 0)
		qmate_fatal("Cannot setresuid()");
#elif defined(HAVE_SETREUID)
	if (setreuid(uid, uid) < 0)
		qmate_fatal("Cannot setreuid()");
#else
	if (setuid(uid) < 0)
		qmate_fatal("Cannot setuid()");
#endif

	nice(1);

	qmate_debug("Dropped priviledges to %s (%d,%d), jailed in %s",
		    QMATES_JAIL_USER, uid, gid, QMATES_WORKDIR "/jail");
}

void setup_ncurse(int fd, const char *name)
{
	int error;
	if (setupterm((char *)name, fd, &error) != OK)
		qmate_fatal("Cannot setup terminal");
}

