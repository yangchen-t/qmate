/*
 * qmate - terminal sharing server
 * Derived from tmate-ssh-server (MIT); see the NOTICE file.
 * Copyright (c) jim-c
 * ISC licensed; see the LICENSE file.
 */

#ifndef QMATES_PROTOCOL_H
#define QMATES_PROTOCOL_H

enum qmates_control_out_msg_types {
	QMATES_CTL_HEADER,
	QMATES_CTL_DEAMON_OUT_MSG,
	QMATES_CTL_SNAPSHOT,
	QMATES_CTL_CLIENT_JOIN,
	QMATES_CTL_CLIENT_LEFT,
	QMATES_CTL_EXEC,
	QMATES_CTL_LATENCY,
};

/*
[QMATES_CTL_HEADER, int: ctl_proto_version, string: ip_address, string: pubkey,
                   string: session_token, string: session_token_ro, string: ssh_cmd_fmt]
	           string: client_version, int: client_protocol_version]
[QMATES_CTL_DEAMON_OUT_MSG, object: msg]
[QMATES_CTL_SNAPSHOT, [[int: pane_id, [int: cur_x, int: cur_y], int: mode,
                       [[string: line_utf8, [int: char_attr, ...]], ...], ...], ...]]
[QMATES_CTL_CLIENT_JOIN, int: client_id, string: ip_address, string: pubkey, boolean: readonly]
[QMATES_CTL_CLIENT_LEFT, int: client_id]
[QMATES_CTL_EXEC, string: username, string: ip_address, string: pubkey, string: command]
[QMATES_CTL_LATENCY, int: client_id, int: latency_ms] // client_id == -1: qmate host
*/

enum qmates_control_in_msg_types {
	QMATES_CTL_DEAMON_FWD_MSG,
	QMATES_CTL_REQUEST_SNAPSHOT,
	QMATES_CTL_PANE_KEYS,
	QMATES_CTL_RESIZE,
	QMATES_CTL_EXEC_RESPONSE,
	QMATES_CTL_RENAME_SESSION,
};

/*
[QMATES_CTL_DEAMON_FWD_MSG, object: msg]
[QMATES_CTL_REQUEST_SNAPSHOT, int: max_history_lines]
[QMATES_CTL_PANE_KEYS, int: pane_id, string: keys]
[QMATES_CTL_RESIZE, int: sx, int: sy] // sx == -1: no clients
[QMATES_CTL_EXEC_RESPONSE, int: exit_code, string: message]
[QMATES_CTL_RENAME_SESSION, string: stoken, string: stoken_ro]
*/

enum qmates_daemon_out_msg_types {
	QMATES_OUT_HEADER,
	QMATES_OUT_SYNC_LAYOUT,
	QMATES_OUT_PTY_DATA,
	QMATES_OUT_EXEC_CMD_STR,
	QMATES_OUT_FAILED_CMD,
	QMATES_OUT_STATUS,
	QMATES_OUT_SYNC_COPY_MODE,
	QMATES_OUT_WRITE_COPY_MODE,
	QMATES_OUT_FIN,
	QMATES_OUT_READY,
	QMATES_OUT_RECONNECT,
	QMATES_OUT_SNAPSHOT,
	QMATES_OUT_EXEC_CMD,
	QMATES_OUT_UNAME,
};

/*
[QMATES_OUT_HEADER, int: proto_version, string: version]
[QMATES_OUT_SYNC_LAYOUT, [int: sx, int: sy, [[int: win_id, string: win_name,
			  [[int: pane_id, int: sx, int: sy, int: xoff, int: yoff], ...],
			  int: active_pane_id], ...], int: active_win_id]
[QMATES_OUT_PTY_DATA, int: pane_id, binary: buffer]
[QMATES_OUT_EXEC_CMD_STR, string: cmd]
[QMATES_OUT_FAILED_CMD, int: client_id, string: cause]
[QMATES_OUT_STATUS, string: left, string: right]
[QMATES_OUT_SYNC_COPY_MODE, int: pane_id, [int: backing, int: oy, int: cx, int: cy,
					  [int: selx, int: sely, int: flags],
					  [int: type, string: input_prompt, string: input_str]])
                                          // Any of the array can be []
[QMATES_OUT_WRITE_COPY_MODE, int: pane_id, string: str]
[QMATES_OUT_FIN]
[QMATES_OUT_READY]
[QMATES_OUT_RECONNECT, string: reconnection_data]
[QMATES_OUT_SNAPSHOT, ...]
[QMATES_OUT_EXEC_CMD, string: cmd_name, ...string: args]
[QMATES_OUT_UNAME, string: name.sysname, string: name.nodename,
                  string: name.release, string: name.version, string: name.machine]
*/

enum qmates_daemon_in_msg_types {
	QMATES_IN_NOTIFY,
	QMATES_IN_LEGACY_PANE_KEY,
	QMATES_IN_RESIZE,
	QMATES_IN_EXEC_CMD_STR,
	QMATES_IN_SET_ENV,
	QMATES_IN_READY,
	QMATES_IN_PANE_KEY,
	QMATES_IN_EXEC_CMD,
};

/*
[QMATES_IN_NOTIFY, string: msg]
[QMATES_IN_PANE_KEY, int: key]
[QMATES_IN_RESIZE, int: sx, int: sy] // sx == -1: no clients
[QMATES_IN_EXEC_CMD_STR, int: client_id, string: cmd]
[QMATES_IN_SET_ENV, string: name, string: value]
[QMATES_IN_READY]
[QMATES_IN_PANE_KEY, int: pane_id, uint64 keycode] // pane_id == -1: active pane
[QMATES_IN_EXEC_CMD, int: client_id, ...string: args]
*/

#endif
