/* $OpenBSD$ */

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

#include <stdlib.h>
#include <string.h>

#include "tmux.h"
#include "qmate.h"

/* 尺寸是否可用:0 或离谱的值(未初始化/异常)不能用于共享,否则会黑屏。 */
static int
qmate_size_sane(u_int sx, u_int sy)
{
	return sx >= 2 && sy >= 2 && sx <= 4096 && sy <= 2048;
}

/* 尺寸策略:viewer(默认,接入方优先) / initiator / off(不调整 pane,旧行为) */
static int
qmate_resize_mode(void)
{
	static int mode = -1;
	const char *m;

	if (mode < 0) {
		m = getenv("QMATES_RESIZE_MODE");
		if (m != NULL && strcmp(m, "off") == 0)
			mode = 0;
		else if (m != NULL && strcmp(m, "initiator") == 0)
			mode = 1;
		else
			mode = 2;
		qmate_info("resize mode=%s",
		    mode == 0 ? "off" : mode == 1 ? "initiator" : "viewer");
	}
	return mode;
}

/*
 * Recalculate window and session sizes.
 *
 * Every session has the size of the smallest client it is attached to and
 * every window the size of the smallest session it is attached to.
 *
 * So, when a client is resized or a session attached to or detached from a
 * client, the window sizes must be recalculated. For each session, find the
 * smallest client it is attached to, and resize it to that size. Then for
 * every window, find the smallest session it is attached to, resize it to that
 * size and clear and redraw every client with it as the current window.
 *
 * This is quite inefficient - better/additional data structures are needed
 * to make it better.
 *
 * As a side effect, this function updates the SESSION_UNATTACHED flag. This
 * flag is necessary to make sure unattached sessions do not limit the size of
 * windows that are attached both to them and to other (attached) sessions.
 */

void
recalculate_sizes(void)
{
	struct session		*s;
	struct client		*c;
	struct window		*w;
	struct window_pane	*wp;
	u_int			 ssx, ssy, has, limit;
	int			 flag, has_status, is_zoomed, forced;

	RB_FOREACH(s, sessions, &sessions) {
		has_status = options_get_number(s->options, "status");

		s->attached = 0;
		ssx = ssy = UINT_MAX;
		TAILQ_FOREACH(c, &clients, entry) {
			if (c->flags & CLIENT_SUSPENDED)
				continue;
			/* 刚建立的接入方 pty 可能还没拿到终端尺寸;0/异常尺寸不参与 */
			if (!qmate_size_sane(c->tty.sx, c->tty.sy))
				continue;
			if (c->session == s) {
				if (c->tty.sx < ssx)
					ssx = c->tty.sx;
				if (has_status &&
				    !(c->flags & CLIENT_CONTROL) &&
				    c->tty.sy > 1 && c->tty.sy - 1 < ssy)
					ssy = c->tty.sy - 1;
				else if (c->tty.sy < ssy)
					ssy = c->tty.sy;
				s->attached++;
			}
		}

#ifdef QMATES
		/*
		 * 共享尺寸策略(QMATES_RESIZE_MODE):
		 *   viewer(默认): 取接入方最小尺寸,发起方兜底,不会 0 尺寸;
		 *   initiator:    固定用发起方尺寸;
		 *   off:          完全不调整 pane/PTY(旧行为,用于排查渲染问题)。
		 */
		if (qmate_resize_mode() == 0)
			return;

		if (qmate_resize_mode() == 1) {
			if (qmate_size_sane(qmate_session->init_sx,
			    qmate_session->init_sy)) {
				ssx = qmate_session->init_sx;
				ssy = qmate_session->init_sy;
			} else {
				ssx = 80;
				ssy = 24;
			}
		}

		if (ssx == UINT_MAX || ssy == UINT_MAX ||
		    !qmate_size_sane(ssx, ssy)) {
			/* 接入方尺寸不可用/异常:回退到发起方尺寸 */
			if (qmate_size_sane(qmate_session->init_sx,
			    qmate_session->init_sy)) {
				ssx = qmate_session->init_sx;
				ssy = qmate_session->init_sy;
			} else {
				ssx = 80;
				ssy = 24;
			}
			qmate_info("resize fallback to %ux%u "
			    "(no valid viewer size, viewers=%u init=%ux%u)",
			    ssx, ssy, s->attached, qmate_session->init_sx,
			    qmate_session->init_sy);
		}

		if (ssx != UINT_MAX && ssy != UINT_MAX) {
			if (ssx != qmate_session->synced_sx ||
			    ssy != qmate_session->synced_sy) {
				qmate_session->synced_sx = ssx;
				qmate_session->synced_sy = ssy;
				qmate_info("resize session to %ux%u "
				    "(viewers=%u init=%ux%u)", ssx, ssy,
				    s->attached, qmate_session->init_sx,
				    qmate_session->init_sy);
				qmate_client_resize(ssx, ssy);
			}
		}
		/* 继续走正常流程,让 session/window/pane 尺寸与主控 PTY 一致 */
#endif

		if (ssx == UINT_MAX || ssy == UINT_MAX) {
			s->flags |= SESSION_UNATTACHED;
			continue;
		}
		s->flags &= ~SESSION_UNATTACHED;

		if (has_status && ssy == 0)
			ssy = 1;

		if (s->sx == ssx && s->sy == ssy)
			continue;

		log_debug("session size %u,%u (was %u,%u)", ssx, ssy, s->sx,
		    s->sy);

		s->sx = ssx;
		s->sy = ssy;
	}

	RB_FOREACH(w, windows, &windows) {
		if (w->active == NULL)
			continue;
		flag = options_get_number(w->options, "aggressive-resize");

		ssx = ssy = UINT_MAX;
		RB_FOREACH(s, sessions, &sessions) {
			if (s->flags & SESSION_UNATTACHED)
				continue;
			if (flag)
				has = s->curw->window == w;
			else
				has = session_has(s, w);
			if (has) {
				if (s->sx < ssx)
					ssx = s->sx;
				if (s->sy < ssy)
					ssy = s->sy;
			}
		}
		if (ssx == UINT_MAX || ssy == UINT_MAX)
			continue;

		forced = 0;
		limit = options_get_number(w->options, "force-width");
		if (limit >= PANE_MINIMUM && ssx > limit) {
			ssx = limit;
			forced |= WINDOW_FORCEWIDTH;
		}
		limit = options_get_number(w->options, "force-height");
		if (limit >= PANE_MINIMUM && ssy > limit) {
			ssy = limit;
			forced |= WINDOW_FORCEHEIGHT;
		}

		if (w->sx == ssx && w->sy == ssy)
			continue;
		log_debug("window size %u,%u (was %u,%u)", ssx, ssy, w->sx,
		    w->sy);

		w->flags &= ~(WINDOW_FORCEWIDTH|WINDOW_FORCEHEIGHT);
		w->flags |= forced;

		is_zoomed = w->flags & WINDOW_ZOOMED;
		if (is_zoomed)
			window_unzoom(w);
#ifndef QMATES
		layout_resize(w, ssx, ssy);
#else
		/*
		 * QMATES 的 pane 布局由 daemon 的 SYNC_LAYOUT 管理,不走 layout_resize;
		 * 但必须同步调整 pane 尺寸,否则 window 与 pane 尺寸不一致会导致重绘乱码。
		 */
		if (w->active != NULL)
			window_pane_resize(w->active, ssx, ssy);
#endif
		window_resize(w, ssx, ssy);
		if (is_zoomed && window_pane_visible(w->active))
			window_zoom(w->active);

		/*
		 * If the current pane is now not visible, move to the next
		 * that is.
		 */
		wp = w->active;
		while (!window_pane_visible(w->active)) {
			w->active = TAILQ_PREV(w->active, window_panes, entry);
			if (w->active == NULL)
				w->active = TAILQ_LAST(&w->panes, window_panes);
			if (w->active == wp)
			       break;
		}

		server_redraw_window(w);
		notify_window_layout_changed(w);
	}
}
