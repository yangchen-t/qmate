#ifndef QMATES_H
#define QMATES_H

#include <sys/types.h>
#include <msgpack.h>
#include <libssh/libssh.h>
#include <libssh/callbacks.h>
#include <event.h>
#include <time.h>

#include "tmux.h"
struct qmate_session;

/* log.c */

#define qmate_debug(...) log_emit(LOG_DEBUG, __VA_ARGS__)
#define qmate_info(...)  log_emit(LOG_INFO,  __VA_ARGS__)
#define qmate_fatal(...) fatalx( __VA_ARGS__)
#define qmate_fatal_quiet(...)  ({qmate_debug(__VA_ARGS__); log_set_exit_reason("fatal"); exit(1);})

/* qmate-auth-keys.c */
extern void qmate_hook_set_option_auth(const char *name, const char *val);
extern bool qmate_allow_auth(const char *pubkey);
extern bool would_qmate_session_allow_auth(const char *token, const char *pubkey);
extern int get_num_authorized_keys(ssh_key *keys);

/* qmate-msgpack.c */

typedef void qmate_encoder_write_cb(void *userdata, struct evbuffer *buffer);

struct qmate_encoder {
	msgpack_packer pk;
	int mpac_version;
	qmate_encoder_write_cb *ready_callback;
	void *userdata;
	struct evbuffer *buffer;
	struct event ev_buffer;
	bool ev_active;
};

extern void qmate_encoder_init(struct qmate_encoder *encoder,
			       qmate_encoder_write_cb *callback,
			       void *userdata);

/* These functions deal with dual v4/v5 support through mpac_version */
extern void msgpack_pack_string(msgpack_packer *pk, const char *str);
extern void msgpack_pack_boolean(msgpack_packer *pk, bool value);
extern int _msgpack_pack_object(msgpack_packer *pk, msgpack_object d);
#define msgpack_pack_object _msgpack_pack_object

#define _pack(enc, what, ...) msgpack_pack_##what(&(enc)->pk, ##__VA_ARGS__)

struct qmate_unpacker;
struct qmate_decoder;
typedef void qmate_decoder_reader(void *userdata, struct qmate_unpacker *uk);

struct qmate_decoder {
	struct msgpack_unpacker unpacker;
	qmate_decoder_reader *reader;
	void *userdata;
};

extern void qmate_decoder_init(struct qmate_decoder *decoder, qmate_decoder_reader *reader, void *userdata);
extern void qmate_decoder_get_buffer(struct qmate_decoder *decoder, char **buf, size_t *len);
extern void qmate_decoder_commit(struct qmate_decoder *decoder, size_t len);

struct qmate_unpacker {
	int argc;
	msgpack_object *argv;
};

extern void init_unpacker(struct qmate_unpacker *uk, msgpack_object obj);
extern void qmate_decoder_error(void);
extern int64_t unpack_int(struct qmate_unpacker *uk);
extern bool unpack_bool(struct qmate_unpacker *uk);
extern void unpack_buffer(struct qmate_unpacker *uk, const char **buf, size_t *len);
extern char *unpack_string(struct qmate_unpacker *uk);
extern void unpack_array(struct qmate_unpacker *uk, struct qmate_unpacker *nested);
extern msgpack_object_type unpack_peek_type(struct qmate_unpacker *uk);

#define unpack_each(nested_uk, tmp_uk, uk)						\
	for (unpack_array(uk, tmp_uk);							\
	     (tmp_uk)->argc > 0 && (init_unpacker(nested_uk, (tmp_uk)->argv[0]), 1);	\
	     (tmp_uk)->argv++, (tmp_uk)->argc--)

/* qmate-daemon-encoder.c */

extern void printflike(1, 2) qmate_notify(const char *fmt, ...);
extern void printflike(2, 3) qmate_notify_later(int timeout, const char *fmt, ...);

extern void qmate_client_resize(u_int sx, u_int sy);
extern void qmate_client_legacy_pane_key(int pane_id, int key);
extern void qmate_client_pane_key(int pane_id, key_code key);
extern void qmate_client_cmd_str(int client_id, const char *cmd);
extern void qmate_client_cmd_args(int client_id, int argc, const char **argv);
extern void qmate_client_cmd(int client_id, struct cmd *cmd);
extern void qmate_client_set_active_pane(int client_id, int win_idx, int pane_id);
extern int qmate_should_exec_cmd_locally(const struct cmd_entry *cmd);
extern void qmate_set_env(const char *name, const char *value);
extern void qmate_send_client_ready(void);
extern void qmate_send_mc_obj(msgpack_object *obj);

/* qmate-daemon-legacy.c */

extern void qmate_translate_legacy_key(int pane_id, key_code key);

/* qmate-daemon-decoder.c */

#define QMATES_HLIMIT 2000
#define QMATES_PANE_ACTIVE 1
#define QMATES_MAX_MESSAGE_SIZE (17*1024)
#define QMATES_MAX_PANES 1000

extern char *qmate_left_status, *qmate_right_status;
extern void qmate_dispatch_daemon_message(struct qmate_session *session,
					  struct qmate_unpacker *uk);

/* qmate-ssh-daemon.c */

#define QMATES_KEYFRAME_INTERVAL_SEC 10
#define QMATES_KEYFRAME_MAX_SIZE 1024*1024

extern void qmate_spawn_daemon(struct qmate_session *session);
extern void qmate_hook_set_option(const char *name, const char *val);

/* qmate-ssh-exec.c */
extern void qmate_spawn_exec(struct qmate_session *session);
extern void qmate_spawn_file_server(struct qmate_session *session);
extern void qmate_dump_exec_response(struct qmate_session *session,
				     int exit_code, const char *message);

/* qmate-ssh-client-pty.c */
extern void qmate_spawn_pty_client(struct qmate_session *session);
extern int qmate_validate_session_token(const char *token);
extern const char *qmate_resolve_session_token(const char *token);

/* qmate-ssh-server.c */

#define QMATES_SSH_BANNER "qmate"
#define QMATES_SSH_KEEPALIVE_SEC 300

#define QMATES_ROLE_DAEMON	1
#define QMATES_ROLE_PTY_CLIENT	2
#define QMATES_ROLE_EXEC		3
#define QMATES_ROLE_FILE		4

struct qmate_ssh_client;
typedef void ssh_client_latency_cb(void *userdata, int latency_ms);
extern char *get_ssh_conn_string(const char *session_token);
extern void start_keepalive_timer(struct qmate_ssh_client *client, int timeout_ms);

struct qmate_ssh_client {
	char ip_address[64];

	ssh_session session;
	ssh_channel channel;
	/*
	 * We need to store the entire callback struct because
	 * libssh stores the userdata within the cb struct...
	 */
	struct ssh_channel_callbacks_struct channel_cb;

	int role;

	char *username;
	char *pubkey;

	char *exec_command;

	struct winsize winsize_pty;

	struct event ev_ssh;

	struct event ev_keepalive_timer;
	int keepalive_interval_ms;
};

extern void qmate_ssh_server_main(struct qmate_session *session,
				  const char *keys_dir, const char *bind_addr, int port);

/* qmate-main.c */

#ifdef DEVENV
#define QMATES_SSH_DEFAULT_PORT 2200
#else
#define QMATES_SSH_DEFAULT_PORT 22
#endif

#define QMATES_SSH_GRACE_PERIOD 20

#define QMATES_SSH_DEFAULT_KEYS_DIR "keys"

#define QMATES_DEFAULT_WEBSOCKET_PORT 4002

#define QMATES_TOKEN_LEN 25
#define QMATES_WORKDIR "/tmp/qmate"
#define QMATES_JAIL_USER "nobody"

struct qmate_settings {
	const char *keys_dir;
	const char *authorized_keys_path;
	bool authorized_keys_only;
	int ssh_port;
	int ssh_port_advertized;
	const char *websocket_hostname;
	int websocket_port;
	const char *qmate_host;
	const char *bind_addr;
	int log_level;
	bool use_proxy_protocol;
};
extern struct qmate_settings *qmate_settings;

typedef void on_websocket_error_cb(struct qmate_session *session, short events);

struct qmate_session {
	struct event_base *ev_base;
	struct qmate_ssh_client ssh_client;
	int tmux_socket_fd;

	/* only for role deamon */
	ssh_key *authorized_keys; /* array with NULL as last element */

	const char *session_token;
	const char *session_token_ro;
	const char *obfuscated_session_token; /* for logging purposes */

	struct qmate_encoder daemon_encoder;
	struct qmate_decoder daemon_decoder;
	const char *client_version;
	int client_protocol_version;
	struct event ev_notify_timer;
	bool fin_received;

	/* 发起方终端尺寸(来自 SYNC_LAYOUT)与上一次下发的共享尺寸 */
	u_int init_sx, init_sy;
	u_int synced_sx, synced_sy;

	int websocket_fd;
	struct bufferevent *bev_websocket;
	struct qmate_encoder websocket_encoder;
	struct qmate_decoder websocket_decoder;
	u_int websocket_sx, websocket_sy;
	on_websocket_error_cb *on_websocket_error;

	/* only for role client-pty */
	int pty;
	struct event ev_pty;
	bool readonly;

	/* only for role-exec */
	bool response_received;
	bool response_status;
	const char *response_message;
};

extern struct qmate_session *qmate_session;
extern void qmate_get_random_bytes(void *buffer, ssize_t len);
extern long qmate_get_random_long(void);
extern void request_server_termination(void);
extern char *get_socket_path(const char *_token);
extern void set_session_token(struct qmate_session *session, const char *token);

extern void close_fds_except(int *fd_to_preserve, int num_fds);
extern void get_in_jail(void);

/* qmate-rand.c */
#define RS_BUF_SIZE 256

struct random_stream {
	char bytes[RS_BUF_SIZE];
	off_t pos;
};

extern void qmate_init_rand(void);
extern void qmate_get_random_bytes(void *buffer, ssize_t len);
extern long qmate_get_random_long(void);
extern void random_stream_init(struct random_stream *rs);
extern char *random_stream_get(struct random_stream *rs, size_t count);
extern void setup_ncurse(int fd, const char *name);

/* qmate-websocket.c */

extern void qmate_websocket_exec(struct qmate_session *session, const char *command);
extern void qmate_notify_client_join(struct qmate_session *s, struct client *c);
extern void qmate_notify_client_left(struct qmate_session *s, struct client *c);

extern void qmate_send_websocket_daemon_msg(struct qmate_session *session,
					struct qmate_unpacker *uk);
extern void qmate_send_websocket_header(struct qmate_session *session);
extern void qmate_init_websocket(struct qmate_session *session,
				 on_websocket_error_cb on_websocket_error);

extern int qmate_connect_to_websocket(void);
static inline bool qmate_has_websocket(void)
{
	return !!qmate_settings->websocket_hostname;
}

/* qmate-debug.c */

extern void qmate_preload_trace_lib(void);
extern void qmate_print_stack_trace(void);
extern void qmate_catch_sigsegv(void);

/* tmux.c */

extern void tmux_server_init(void);

/* server.c */
extern int server_create_socket(void);

/* log.c */
extern FILE *log_file;

/* client.c */
extern void client_signal(int sig);
extern int client_connect(struct event_base *base, const char *path, int start_server);

#endif
