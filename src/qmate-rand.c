/*
 * qmate - terminal sharing server
 * Derived from tmate-ssh-server (MIT); see the NOTICE file.
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 */

#include "qmate.h"
#include <fcntl.h>

static int dev_urandom_fd;

void qmate_init_rand(void)
{
	if ((dev_urandom_fd = open("/dev/urandom", O_RDONLY)) < 0)
		qmate_fatal("Cannot open /dev/urandom");
}

void qmate_get_random_bytes(void *buffer, ssize_t len)
{
	if (read(dev_urandom_fd, buffer, len) != len)
		qmate_fatal("Cannot read from /dev/urandom");
}

long qmate_get_random_long(void)
{
	long val;
	qmate_get_random_bytes(&val, sizeof(val));
	return val;
}

void random_stream_init(struct random_stream *rs)
{
	rs->pos = RS_BUF_SIZE;
}

char *random_stream_get(struct random_stream *rs, size_t count)
{
	char *ret;

	if (count > RS_BUF_SIZE) {
		qmate_fatal("buffer too small");
	}

	if (rs->pos + count > RS_BUF_SIZE) {
		qmate_get_random_bytes(rs->bytes, RS_BUF_SIZE);
		rs->pos = 0;
	}


	ret = &rs->bytes[rs->pos];
	rs->pos += count;
	return ret;
}
