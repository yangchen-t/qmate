# Makefile.am

# Obvious program stuff.
bin_PROGRAMS = qmate-ssh-server
CLEANFILES = qmate.1.mdoc qmate.1.man

# Distribution tarball options.
EXTRA_DIST = \
	CHANGES FAQ README TODO COPYING example_tmux.conf compat/*.[ch] \
	src/array.h src/compat.h src/tmux.h src/osdep-*.c src/xmalloc.h mdoc2man.awk src/window-copy.h \
	src/qmate.h src/qmate-protocol.h qmate.1
dist-hook:
	make clean
	grep "^#found_debug=" configure

# Preprocessor flags.
CPPFLAGS += @XOPEN_DEFINES@ -DTMUX_CONF="\"$(sysconfdir)/tmux.conf\""

# glibc as usual does things ass-backwards and hides useful things by default,
# so everyone has to add this.
if IS_GLIBC
CFLAGS += -D_GNU_SOURCE
endif

if IS_DEVENV
CFLAGS += -DDEVENV
endif

if IS_LINUX
CFLAGS += -rdynamic # for stack traces
endif

# Set flags for gcc.
if IS_GCC
CFLAGS += -std=gnu99 -O2
if IS_DEBUG
CFLAGS += -g
CFLAGS += -Wno-long-long -Wall -W -Wnested-externs -Wformat=2
CFLAGS += -Wmissing-prototypes -Wstrict-prototypes -Wmissing-declarations
CFLAGS += -Wwrite-strings -Wshadow -Wpointer-arith -Wsign-compare
CFLAGS += -Wundef -Wbad-function-cast -Winline
CFLAGS += -Wno-pointer-sign -Wno-attributes
CPPFLAGS += -DDEBUG
endif
if IS_COVERAGE
CFLAGS += -g -O0 --coverage
LDFLAGS += --coverage
endif
CPPFLAGS += -iquote src -iquote .
endif

CFLAGS += -Wno-unused-parameter -Wno-unused-variable -Wno-null-pointer-arithmetic
CFLAGS += -Wno-format-nonliteral

# Set flags for Solaris.
if IS_SUNOS
if IS_GCC
CPPFLAGS += -D_XPG6 -D__EXTENSIONS__ -D_POSIX_PTHREAD_SEMANTICS
else
CPPFLAGS += -D_XPG4_2 -D__EXTENSIONS__ -D_POSIX_PTHREAD_SEMANTICS
endif
endif

# Set flags for Sun CC.
if IS_SUNCC
CFLAGS += -erroff=E_EMPTY_DECLARATION
endif

# Set _LINUX_SOURCE_COMPAT for AIX for malloc(0).
if IS_AIX
DEFS += -D_LINUX_SOURCE_COMPAT=1
endif

# List of sources.
dist_qmate_ssh_server_SOURCES = \
	src/alerts.c \
	src/arguments.c \
	src/attributes.c \
	src/cfg.c \
	src/client.c \
	src/cmd-attach-session.c \
	src/cmd-bind-key.c \
	src/cmd-break-pane.c \
	src/cmd-capture-pane.c \
	src/cmd-choose-buffer.c \
	src/cmd-choose-client.c \
	src/cmd-choose-tree.c \
	src/cmd-clear-history.c \
	src/cmd-command-prompt.c \
	src/cmd-confirm-before.c \
	src/cmd-copy-mode.c \
	src/cmd-detach-client.c \
	src/cmd-display-message.c \
	src/cmd-display-panes.c \
	src/cmd-find.c \
	src/cmd-find-window.c \
	src/cmd-if-shell.c \
	src/cmd-join-pane.c \
	src/cmd-kill-pane.c \
	src/cmd-kill-server.c \
	src/cmd-kill-session.c \
	src/cmd-kill-window.c \
	src/cmd-list-buffers.c \
	src/cmd-list-clients.c \
	src/cmd-list-keys.c \
	src/cmd-list-panes.c \
	src/cmd-list-sessions.c \
	src/cmd-list-windows.c \
	src/cmd-list.c \
	src/cmd-load-buffer.c \
	src/cmd-lock-server.c \
	src/cmd-move-window.c \
	src/cmd-new-session.c \
	src/cmd-new-window.c \
	src/cmd-paste-buffer.c \
	src/cmd-pipe-pane.c \
	src/cmd-queue.c \
	src/cmd-refresh-client.c \
	src/cmd-rename-session.c \
	src/cmd-rename-window.c \
	src/cmd-resize-pane.c \
	src/cmd-respawn-pane.c \
	src/cmd-respawn-window.c \
	src/cmd-rotate-window.c \
	src/cmd-run-shell.c \
	src/cmd-save-buffer.c \
	src/cmd-select-layout.c \
	src/cmd-select-pane.c \
	src/cmd-select-window.c \
	src/cmd-send-keys.c \
	src/cmd-set-buffer.c \
	src/cmd-set-environment.c \
	src/cmd-set-hook.c \
	src/cmd-set-option.c \
	src/cmd-show-environment.c \
	src/cmd-show-messages.c \
	src/cmd-show-options.c \
	src/cmd-source-file.c \
	src/cmd-split-window.c \
	src/cmd-string.c \
	src/cmd-swap-pane.c \
	src/cmd-swap-window.c \
	src/cmd-switch-client.c \
	src/cmd-unbind-key.c \
	src/cmd-wait-for.c \
	src/cmd.c \
	src/colour.c \
	src/control.c \
	src/control-notify.c \
	src/environ.c \
	src/format.c \
	src/grid-view.c \
	src/grid.c \
	src/hooks.c \
	src/input-keys.c \
	src/input.c \
	src/job.c \
	src/key-bindings.c \
	src/key-string.c \
	src/layout-custom.c \
	src/layout-set.c \
	src/layout.c \
	src/log.c \
	src/mode-key.c \
	src/names.c \
	src/notify.c \
	src/options-table.c \
	src/options.c \
	src/paste.c \
	src/proc.c \
	src/resize.c \
	src/screen-redraw.c \
	src/screen-write.c \
	src/screen.c \
	src/server-client.c \
	src/server-fn.c \
	src/server.c \
	src/session.c \
	src/signal.c \
	src/status.c \
	src/style.c \
	src/qmate-auth-keys.c \
	src/qmate-daemon-decoder.c \
	src/qmate-daemon-encoder.c \
	src/qmate-daemon-legacy.c \
	src/qmate-debug.c \
	src/qmate-main.c \
	src/qmate-msgpack.c \
	src/qmate-rand.c \
	src/qmate-ssh-client-pty.c \
	src/qmate-ssh-daemon.c \
	src/qmate-ssh-exec.c \
	src/qmate-file.c \
	src/qmate-ssh-latency.c \
	src/qmate-ssh-server.c \
	src/qmate-websocket.c \
	src/tmux.c \
	src/tty-acs.c \
	src/tty-keys.c \
	src/tty-term.c \
	src/tty.c \
	src/utf8.c \
	src/window-choose.c \
	src/window-clock.c \
	src/window-copy.c \
	src/window.c \
	src/xmalloc.c \
	src/xterm-keys.c
nodist_qmate_ssh_server_SOURCES = src/osdep-@PLATFORM@.c

# Pile in all the compat/ stuff that is needed.
if NO_FORKPTY
nodist_qmate_ssh_server_SOURCES += compat/forkpty-@PLATFORM@.c
endif
if NO_IMSG
nodist_qmate_ssh_server_SOURCES += compat/imsg.c compat/imsg-buffer.c
endif
if NO_CLOSEFROM
nodist_qmate_ssh_server_SOURCES += compat/closefrom.c
endif
if NO_DAEMON
nodist_qmate_ssh_server_SOURCES += compat/daemon.c
endif
if NO_SETENV
nodist_qmate_ssh_server_SOURCES += compat/setenv.c
endif
if NO_STRLCAT
nodist_qmate_ssh_server_SOURCES += compat/strlcat.c
endif
if NO_STRLCPY
nodist_qmate_ssh_server_SOURCES += compat/strlcpy.c
endif
if NO_ASPRINTF
nodist_qmate_ssh_server_SOURCES += compat/asprintf.c
endif
if NO_FGETLN
nodist_qmate_ssh_server_SOURCES += compat/fgetln.c
endif
if NO_FPARSELN
nodist_qmate_ssh_server_SOURCES += compat/fparseln.c
endif
if NO_GETOPT
nodist_qmate_ssh_server_SOURCES += compat/getopt.c
endif
if NO_STRCASESTR
nodist_qmate_ssh_server_SOURCES += compat/strcasestr.c
endif
if NO_STRSEP
nodist_qmate_ssh_server_SOURCES += compat/strsep.c
endif
if NO_VIS
nodist_qmate_ssh_server_SOURCES += compat/vis.c compat/unvis.c
endif
if NO_STRTONUM
nodist_qmate_ssh_server_SOURCES += compat/strtonum.c
endif
if NO_B64_NTOP
nodist_qmate_ssh_server_SOURCES += compat/b64_ntop.c
endif
if NO_CFMAKERAW
nodist_qmate_ssh_server_SOURCES += compat/cfmakeraw.c
endif
if NO_OPENAT
nodist_qmate_ssh_server_SOURCES += compat/openat.c
endif
if NO_REALLOCARRAY
nodist_qmate_ssh_server_SOURCES += compat/reallocarray.c
endif
