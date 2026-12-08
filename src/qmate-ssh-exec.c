/*
 * qmate - terminal sharing server
 * Derived from tmate-ssh-server (MIT); see the NOTICE file.
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 */

#include "qmate.h"
#include <errno.h>
#include <libssh/server.h>

void qmate_dump_exec_response(struct qmate_session *session,
			      int exit_code, const char *message)
{
	struct qmate_ssh_client *client = &session->ssh_client;

	ssh_channel_write(client->channel, message, strlen(message));
	ssh_channel_request_send_exit_status(client->channel, exit_code);

	ssh_channel_send_eof(client->channel);
	ssh_channel_close(client->channel);

	if (event_base_loopexit(session->ev_base, NULL) < 0)
		qmate_fatal("Cannot stop event loop");
}

static void on_websocket_error(struct qmate_session *session, __unused short events)
{
	qmate_info("Lost websocket server connection");
	qmate_dump_exec_response(session, 1, "Internal Error\r\n");
}

static void qmate_client_exec_init(struct qmate_session *session)
{
	struct qmate_ssh_client *client = &session->ssh_client;

	memset(&client->channel_cb, 0, sizeof(client->channel_cb));
	ssh_callbacks_init(&client->channel_cb);
	ssh_set_channel_callbacks(client->channel, &client->channel_cb);

	qmate_init_websocket(session, on_websocket_error);

	qmate_websocket_exec(session, client->exec_command);
}

void qmate_spawn_exec(struct qmate_session *session)
{
	struct qmate_ssh_client *client = &session->ssh_client;

	qmate_info("Spawning exec client ip=%s", client->ip_address);

	close_fds_except((int[]){ssh_get_fd(session->ssh_client.session),
				 log_file ? fileno(log_file) : -1,
				 session->websocket_fd}, 3);
	get_in_jail();
	event_reinit(session->ev_base);

	qmate_client_exec_init(session);

	if (event_base_dispatch(session->ev_base) < 0)
		qmate_fatal("Cannot run event loop");
	exit(0);
}
