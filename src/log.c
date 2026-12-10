/* $Id$ */

/*
 * Copyright (c) 2007 Nicholas Marriott <nicholas.marriott@gmail.com>
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF MIND, USE, DATA OR PROFITS, WHETHER
 * IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING
 * OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */

#include <sys/types.h>
#include <sys/time.h>

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "tmux.h"
#include "qmate.h"

FILE *log_file;

static void	log_event_cb(int, const char *);
static void	log_vwrite(int, const char *, va_list);
static const char *log_level_name(int);

static int log_level;
static int log_identity_set;
static char log_session_id[9];
static char *log_exit_reason;
char *log_prefix;

static void
log_event_cb(__unused int severity, const char *msg)
{
	log_debug("%s", msg);
}

/* Increment log level. */
void
log_add_level(void)
{
	log_level++;
}

/* Get log level. */
int
log_get_level(void)
{
	return log_level;
}

void init_logging(int _log_level)
{
	log_level = _log_level;
	set_log_prefix("[server] server ");

	log_file = fdopen(dup(STDERR_FILENO), "a");
	if (!log_file)
		exit(1);

	event_set_log_callback(log_event_cb);
}

void set_log_prefix(char *_log_prefix)
{
	free(log_prefix);
	log_prefix = xstrdup(_log_prefix);
}

/* Derive a stable 8-hex session ID from the token. No crypto dependency:
 * FNV-1a 32-bit is enough to keep concurrent sessions distinguishable in logs,
 * and the same token always maps to the same tag across daemon/viewer processes.
 * The identity is set once per process: a later rename must not drift the tag. */
int
set_log_identity(const char *token, const char *role)
{
	uint32_t h = 2166136261u;
	const unsigned char *p;
	char prefix[64];

	if (log_identity_set)
		return 0;

	for (p = (const unsigned char *)token; *p; p++) {
		h ^= *p;
		h *= 16777619u;
	}
	snprintf(log_session_id, sizeof log_session_id, "%08x", h);
	snprintf(prefix, sizeof prefix, "[%s] %-6s ", log_session_id,
	    role ? role : "server");
	set_log_prefix(prefix);
	log_identity_set = 1;
	return 1;
}

const char *
log_get_session_id(void)
{
	return log_session_id;
}

void
log_set_exit_reason(const char *reason)
{
	free(log_exit_reason);
	log_exit_reason = xstrdup(reason);
}

const char *
log_get_exit_reason(void)
{
	return log_exit_reason ? log_exit_reason : "normal";
}

static const char *
log_level_name(int level)
{
	if (level <= 0)
		return "ERROR";
	if (level == 1)
		return "INFO";
	return "DEBUG";
}

/* Write a log message. */
__attribute__((__format__(__printf__, 2, 0)))
static void
log_vwrite(int level, const char *msg, va_list ap)
{
	char		*fmt, *out, ts[32];
	struct timeval	 tv;
	struct tm	 tm;

	if (log_file == NULL)
		return;

	if (vasprintf(&fmt, msg, ap) == -1)
		exit(1);
	if (stravis(&out, fmt, VIS_OCTAL|VIS_CSTYLE|VIS_TAB|VIS_NL) == -1)
		exit(1);

	/* Self-contained timestamp: useful even when logs are exported to a
	 * file without journald's own prefixes. */
	gettimeofday(&tv, NULL);
	gmtime_r(&tv.tv_sec, &tm);
	snprintf(ts, sizeof ts, "%04d-%02d-%02dT%02d:%02d:%02d.%03ldZ",
	    tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour,
	    tm.tm_min, tm.tm_sec, (long)tv.tv_usec / 1000);

	if (fprintf(log_file, "%s %-5s %s%s\n", ts, log_level_name(level),
	    log_prefix, out) == -1)
		exit(1);

	fflush(log_file);

	free(out);
	free(fmt);
}

void
log_emit(int level, const char *msg, ...)
{
	va_list	ap;

	if (log_level < level)
		return;

	va_start(ap, msg);
	log_vwrite(level, msg, ap);
	va_end(ap);
}

/* Log a critical error with error string and die. */
__attribute__((__format__(__printf__, 1, 0)))
__dead void
fatal(const char *msg, ...)
{
	char	*fmt;
	va_list	 ap;

	va_start(ap, msg);
	if (asprintf(&fmt, "fatal: %s: %s", msg, strerror(errno)) == -1)
		exit(1);
	msg = fmt;
	log_set_exit_reason("fatal");
	log_vwrite(0, msg, ap);
	exit(1);
}

/* Log a critical error and die. */
__attribute__((__format__(__printf__, 1, 0)))
__dead void
fatalx(const char *msg, ...)
{
	char	*fmt;
	va_list	 ap;

	va_start(ap, msg);
	if (asprintf(&fmt, "fatal: %s", msg) == -1)
		exit(1);
	msg = fmt;
	log_set_exit_reason("fatal");
	log_vwrite(0, msg, ap);
	exit(1);
}
