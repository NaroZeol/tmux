/*
 * Copyright (c) 2026 tmux contributors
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

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "tmux.h"

#define WINDOW_COPY_EM_DEFAULT_KEYS	"asdghklqwertyuiopzxcvbnmfj;"
#define WINDOW_COPY_EM_MAX_QUERY	64
#define WINDOW_COPY_EM_MAX_DEPTH	16

enum window_copy_em_motion {
	WINDOW_COPY_EM_FLASH,
	WINDOW_COPY_EM_W,
	WINDOW_COPY_EM_W_BIG,
	WINDOW_COPY_EM_B,
	WINDOW_COPY_EM_B_BIG,
	WINDOW_COPY_EM_E,
	WINDOW_COPY_EM_E_BIG,
	WINDOW_COPY_EM_GE,
	WINDOW_COPY_EM_GE_BIG,
	WINDOW_COPY_EM_J,
	WINDOW_COPY_EM_J_BIG,
	WINDOW_COPY_EM_K,
	WINDOW_COPY_EM_K_BIG,
	WINDOW_COPY_EM_F,
	WINDOW_COPY_EM_F_BIG,
	WINDOW_COPY_EM_T,
	WINDOW_COPY_EM_T_BIG,
	WINDOW_COPY_EM_F2,
	WINDOW_COPY_EM_F2_BIG,
	WINDOW_COPY_EM_BD_W,
	WINDOW_COPY_EM_BD_W_BIG,
	WINDOW_COPY_EM_BD_E,
	WINDOW_COPY_EM_BD_E_BIG,
	WINDOW_COPY_EM_BD_J,
	WINDOW_COPY_EM_BD_J_BIG,
	WINDOW_COPY_EM_BD_F,
	WINDOW_COPY_EM_BD_F2,
	WINDOW_COPY_EM_BD_T,
	WINDOW_COPY_EM_BD_T_BIG,
	WINDOW_COPY_EM_C,
};

enum window_copy_em_state {
	WINDOW_COPY_EM_STATE_MENU,
	WINDOW_COPY_EM_STATE_INPUT,
	WINDOW_COPY_EM_STATE_FLASH,
	WINDOW_COPY_EM_STATE_LABELS,
};

struct window_copy_em_target {
	u_int	x;
	u_int	y;
	u_int	match_len;
};

struct window_copy_em_slice {
	u_int	start;
	u_int	len;
};

struct window_copy_em_list {
	struct window_copy_em_target	*fwd;
	u_int				 nfwd;
	u_int				 cfwd;
	struct window_copy_em_target	*bwd;
	u_int				 nbwd;
	u_int				 cbwd;
	u_int				 cx;
	u_int				 cy;
	int				 want_fwd;
	int				 want_bwd;
};

struct window_copy_em {
	enum window_copy_em_state	 state;
	enum window_copy_em_motion	 motion;
	int				 auto_select;
	int				 cancel_on_abort;
	int				 status_shown;
	int				 g_prefix;

	u_int				 needed_chars;
	struct utf8_data		 query[WINDOW_COPY_EM_MAX_QUERY];
	u_int				 query_len;

	struct utf8_data		*all_keys;
	u_int				 all_nkeys;
	struct utf8_data		*active_keys;
	u_int				 active_nkeys;
	u_int				*slot_sizes;
	u_int				 nslots;

	struct window_copy_em_target	*targets;
	u_int				 ntargets;
	u_int				 slice_start;
	u_int				 slice_len;
	struct window_copy_em_slice	 stack[WINDOW_COPY_EM_MAX_DEPTH];
	u_int				 depth;

	struct window_copy_em_cell	*cells;
	u_int				 cells_sx;
	u_int				 cells_sy;
};

static const struct {
	const char			*name;
	enum window_copy_em_motion	 motion;
	u_int				 needed;
	int				 want_fwd;
	int				 want_bwd;
} em_motion_table[] = {
	{ "flash",  WINDOW_COPY_EM_FLASH,    0, 1, 1 },
	{ "jump",   WINDOW_COPY_EM_FLASH,    0, 1, 1 },
	{ "search", WINDOW_COPY_EM_FLASH,    0, 1, 1 },
	{ "w",      WINDOW_COPY_EM_W,        0, 1, 0 },
	{ "W",      WINDOW_COPY_EM_W_BIG,    0, 1, 0 },
	{ "b",      WINDOW_COPY_EM_B,        0, 0, 1 },
	{ "B",      WINDOW_COPY_EM_B_BIG,    0, 0, 1 },
	{ "e",      WINDOW_COPY_EM_E,        0, 1, 0 },
	{ "E",      WINDOW_COPY_EM_E_BIG,    0, 1, 0 },
	{ "ge",     WINDOW_COPY_EM_GE,       0, 0, 1 },
	{ "gE",     WINDOW_COPY_EM_GE_BIG,   0, 0, 1 },
	{ "j",      WINDOW_COPY_EM_J,        0, 1, 0 },
	{ "J",      WINDOW_COPY_EM_J_BIG,    0, 1, 0 },
	{ "k",      WINDOW_COPY_EM_K,        0, 0, 1 },
	{ "K",      WINDOW_COPY_EM_K_BIG,    0, 0, 1 },
	{ "f",      WINDOW_COPY_EM_F,        1, 1, 0 },
	{ "F",      WINDOW_COPY_EM_F_BIG,    1, 0, 1 },
	{ "t",      WINDOW_COPY_EM_T,        1, 1, 0 },
	{ "T",      WINDOW_COPY_EM_T_BIG,    1, 0, 1 },
	{ "f2",     WINDOW_COPY_EM_F2,       2, 1, 0 },
	{ "F2",     WINDOW_COPY_EM_F2_BIG,   2, 0, 1 },
	{ "bd-w",   WINDOW_COPY_EM_BD_W,     0, 1, 1 },
	{ "bd-W",   WINDOW_COPY_EM_BD_W_BIG, 0, 1, 1 },
	{ "bd-e",   WINDOW_COPY_EM_BD_E,     0, 1, 1 },
	{ "bd-E",   WINDOW_COPY_EM_BD_E_BIG, 0, 1, 1 },
	{ "bd-j",   WINDOW_COPY_EM_BD_J,     0, 1, 1 },
	{ "bd-J",   WINDOW_COPY_EM_BD_J_BIG, 0, 1, 1 },
	{ "bd-f",   WINDOW_COPY_EM_BD_F,     1, 1, 1 },
	{ "bd-f2",  WINDOW_COPY_EM_BD_F2,    2, 1, 1 },
	{ "bd-t",   WINDOW_COPY_EM_BD_T,     1, 1, 1 },
	{ "bd-T",   WINDOW_COPY_EM_BD_T_BIG, 1, 1, 1 },
	{ "c",      WINDOW_COPY_EM_C,        0, 1, 1 },
};

static struct window_copy_em_result
em_result(enum window_copy_em_action action)
{
	struct window_copy_em_result	r;

	memset(&r, 0, sizeof r);
	r.action = action;
	return (r);
}

void
window_copy_em_free(struct window_copy_em *em)
{
	if (em == NULL)
		return;
	free(em->all_keys);
	free(em->active_keys);
	free(em->slot_sizes);
	free(em->targets);
	free(em->cells);
	free(em);
}

void
window_copy_em_clear(struct window_copy_em **emp, struct client *c)
{
	struct window_copy_em	*em = *emp;

	if (em == NULL)
		return;
	if (c != NULL && em->status_shown)
		status_message_clear(c);
	window_copy_em_free(em);
	*emp = NULL;
}

int
window_copy_em_is_active(const struct window_copy_em *em)
{
	return (em != NULL);
}

int
window_copy_em_has_overlay(const struct window_copy_em *em)
{
	return (em != NULL && em->state != WINDOW_COPY_EM_STATE_MENU);
}

u_int
window_copy_em_target_count(const struct window_copy_em *em)
{
	if (em == NULL)
		return (0);
	return (em->slice_len);
}

const struct window_copy_em_cell *
window_copy_em_cell_at(const struct window_copy_em *em, u_int fx, u_int py)
{
	if (em == NULL || em->cells == NULL ||
	    py >= em->cells_sy || fx >= em->cells_sx)
		return (NULL);
	return (&em->cells[(size_t)py * em->cells_sx + fx]);
}

void
window_copy_em_load_styles(struct window_copy_em_styles *ems,
    struct options *oo, struct format_tree *ft)
{
	style_apply(&ems->dim, oo, "copy-mode-easy-motion-dim-style", ft);
	ems->dim.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&ems->direct, oo, "copy-mode-easy-motion-style", ft);
	ems->direct.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&ems->first, oo, "copy-mode-easy-motion-first-style", ft);
	ems->first.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&ems->second, oo, "copy-mode-easy-motion-second-style", ft);
	ems->second.flags |= GRID_FLAG_NOPALETTE;
	style_apply(&ems->match, oo, "copy-mode-easy-motion-match-style", ft);
	ems->match.flags |= GRID_FLAG_NOPALETTE;
}

static int
em_utf8_eq(const struct utf8_data *a, const struct utf8_data *b, int cis)
{
	if (cis && a->size == 1 && b->size == 1 &&
	    a->data[0] < 0x80 && b->data[0] < 0x80)
		return (tolower(a->data[0]) == tolower(b->data[0]));
	return (a->size == b->size && memcmp(a->data, b->data, a->size) == 0);
}

static int
em_query_is_cis(const struct window_copy_em *em)
{
	u_int	i;

	for (i = 0; i < em->query_len; i++) {
		if (em->query[i].size == 1 &&
		    em->query[i].data[0] >= 'A' &&
		    em->query[i].data[0] <= 'Z')
			return (0);
	}
	return (1);
}

static int
em_parse_keys_str(const char *str, struct utf8_data **out, u_int *nout)
{
	struct utf8_data	*parsed, *keys = NULL;
	u_int			 i, j, count = 0;
	int			 dup;

	if (str == NULL || *str == '\0')
		return (0);
	parsed = utf8_fromcstr(str);
	for (i = 0; parsed[i].size != 0; i++) {
		if (parsed[i].width != 1)
			continue;
		if (parsed[i].size == 1 &&
		    (parsed[i].data[0] <= 0x20 || parsed[i].data[0] >= 0x7f))
			continue;
		if (utf8_has_whitespace(&parsed[i]))
			continue;
		dup = 0;
		for (j = 0; j < count; j++) {
			if (em_utf8_eq(&keys[j], &parsed[i], 0)) {
				dup = 1;
				break;
			}
		}
		if (dup)
			continue;
		keys = xreallocarray(keys, count + 1, sizeof *keys);
		utf8_copy(&keys[count++], &parsed[i]);
	}
	free(parsed);

	if (count < 2) {
		free(keys);
		return (0);
	}
	*out = keys;
	*nout = count;
	return (1);
}

static void
em_load_keys(struct window_copy_em *em, struct options *oo)
{
	const char	*opt;

	free(em->all_keys);
	em->all_keys = NULL;
	em->all_nkeys = 0;

	opt = options_get_string(oo, "copy-mode-easy-motion-keys");
	if (!em_parse_keys_str(opt, &em->all_keys, &em->all_nkeys))
		em_parse_keys_str(WINDOW_COPY_EM_DEFAULT_KEYS,
		    &em->all_keys, &em->all_nkeys);
}

static int
em_cell_is_space(const struct grid_cell *gc)
{
	if (gc->flags & GRID_FLAG_TAB)
		return (1);
	if (gc->data.size == 0)
		return (1);
	if (gc->data.size == 1 &&
	    (gc->data.data[0] == ' ' || gc->data.data[0] == '\t'))
		return (1);
	return (utf8_has_whitespace(&gc->data));
}

static int
em_is_han(int wc)
{
	return ((wc >= 0x3400 && wc <= 0x4DBF) ||
	    (wc >= 0x4E00 && wc <= 0x9FFF) ||
	    (wc >= 0xF900 && wc <= 0xFAFF) ||
	    (wc >= 0x20000 && wc <= 0x2CEAF) ||
	    (wc >= 0x2CEB0 && wc <= 0x2EBEF) ||
	    (wc >= 0x30000 && wc <= 0x3134F));
}

static int
em_word_class(const struct grid_cell *gc)
{
	int	wc;

	if ((gc->flags & GRID_FLAG_PADDING) || em_cell_is_space(gc))
		return (0);
	if (gc->data.size == 1 && gc->data.data[0] < 0x80) {
		if (isalnum(gc->data.data[0]) || gc->data.data[0] == '_')
			return (1);
		return (0);
	}
	if (utf8_towc(&gc->data, &wc) != UTF8_DONE)
		return (1);
	if ((wc >= 0x2000 && wc <= 0x206F) ||
	    (wc >= 0x2500 && wc <= 0x257F) ||
	    (wc >= 0x3000 && wc <= 0x303F) ||
	    (wc >= 0xFF01 && wc <= 0xFF0F) ||
	    (wc >= 0xFF1A && wc <= 0xFF20) ||
	    (wc >= 0xFF3B && wc <= 0xFF40) ||
	    (wc >= 0xFF5B && wc <= 0xFF65))
		return (0);
	return (em_is_han(wc) ? 2 : 1);
}

static u_int
em_cell_step(const struct grid_cell *gc)
{
	return (gc->data.width > 0 ? gc->data.width : 1);
}

static u_int
em_prev_cell(struct grid *gd, u_int fy, u_int fx)
{
	struct grid_cell	gc;
	u_int			px = fx;

	while (px > 0) {
		px--;
		grid_get_cell(gd, px, fy, &gc);
		if (~gc.flags & GRID_FLAG_PADDING)
			return (px);
	}
	return (0);
}

static void
em_list_push(struct window_copy_em_target **arr, u_int *count, u_int *cap,
    u_int x, u_int y, u_int match_len)
{
	if (*count == *cap) {
		*cap = (*cap == 0) ? 64 : (*cap * 2);
		*arr = xreallocarray(*arr, *cap, sizeof **arr);
	}
	(*arr)[*count].x = x;
	(*arr)[*count].y = y;
	(*arr)[*count].match_len = match_len;
	(*count)++;
}

static void
em_list_add(struct window_copy_em_list *list, u_int x, u_int y, u_int match_len)
{
	int	cmp;

	if (y != list->cy)
		cmp = (y < list->cy) ? -1 : 1;
	else if (x != list->cx)
		cmp = (x < list->cx) ? -1 : 1;
	else
		cmp = 0;

	if (cmp > 0 && list->want_fwd)
		em_list_push(&list->fwd, &list->nfwd, &list->cfwd, x, y,
		    match_len);
	else if (cmp < 0 && list->want_bwd)
		em_list_push(&list->bwd, &list->nbwd, &list->cbwd, x, y,
		    match_len);
}

static void
em_list_finish(struct window_copy_em *em, struct window_copy_em_list *list)
{
	struct window_copy_em_target	tmp;
	u_int				i, fi = 0, bi = 0, out = 0, total;

	for (i = 0; i < list->nbwd / 2; i++) {
		tmp = list->bwd[i];
		list->bwd[i] = list->bwd[list->nbwd - 1 - i];
		list->bwd[list->nbwd - 1 - i] = tmp;
	}

	free(em->targets);
	em->targets = NULL;
	em->ntargets = 0;

	total = list->nfwd + list->nbwd;
	if (total > 0) {
		em->targets = xreallocarray(NULL, total, sizeof *em->targets);
		while (fi < list->nfwd || bi < list->nbwd) {
			if (fi < list->nfwd)
				em->targets[out++] = list->fwd[fi++];
			if (bi < list->nbwd)
				em->targets[out++] = list->bwd[bi++];
		}
		em->ntargets = out;
	}

	free(list->fwd);
	free(list->bwd);
	em->slice_start = 0;
	em->slice_len = em->ntargets;
	em->depth = 0;
}

static int
em_match_seq(struct grid *gd, u_int fy, u_int line_len, u_int fx,
    const struct utf8_data *seq, u_int seq_len, int cis, u_int *span_out)
{
	struct grid_cell	gc;
	u_int			i, cur = fx, step;

	if (seq_len == 0)
		return (0);
	for (i = 0; i < seq_len; i++) {
		while (cur < line_len) {
			grid_get_cell(gd, cur, fy, &gc);
			if (~gc.flags & GRID_FLAG_PADDING)
				break;
			cur++;
		}
		if (cur >= line_len || (gc.flags & GRID_FLAG_TAB))
			return (0);
		if (!em_utf8_eq(&gc.data, &seq[i], cis))
			return (0);
		step = em_cell_step(&gc);
		cur = (cur + step > gd->sx) ? gd->sx : (cur + step);
	}
	if (span_out != NULL)
		*span_out = cur - fx;
	return (1);
}

static void
em_scan_linewise(struct grid *gd, u_int fy, u_int py, u_int line_len,
    struct window_copy_em_list *list, int from_end)
{
	struct grid_cell	gc;
	u_int			fx;

	if (py == list->cy || (py > list->cy && !list->want_fwd) ||
	    (py < list->cy && !list->want_bwd))
		return;

	if (!from_end) {
		for (fx = 0; fx < line_len; fx++) {
			grid_get_cell(gd, fx, fy, &gc);
			if ((gc.flags & GRID_FLAG_PADDING) ||
			    em_cell_is_space(&gc))
				continue;
			em_list_add(list, fx, py, 0);
			return;
		}
	} else {
		for (fx = line_len; fx > 0; fx--) {
			grid_get_cell(gd, fx - 1, fy, &gc);
			if ((gc.flags & GRID_FLAG_PADDING) ||
			    em_cell_is_space(&gc))
				continue;
			em_list_add(list, fx - 1, py, 0);
			return;
		}
	}
}

static void
em_scan_words(struct grid *gd, u_int fy, u_int py, u_int line_len,
    struct window_copy_em_list *list, int big, int end)
{
	struct grid_cell	gc, next_gc;
	u_int			fx, nx;
	int			prev_cls = 0, cur_cls, next_cls;

	for (fx = 0; fx < line_len; fx++) {
		grid_get_cell(gd, fx, fy, &gc);
		if (gc.flags & GRID_FLAG_PADDING)
			continue;
		cur_cls = big ? !em_cell_is_space(&gc) : em_word_class(&gc);
		if (!end) {
			if (cur_cls != 0 && cur_cls != prev_cls)
				em_list_add(list, fx, py, 0);
			prev_cls = cur_cls;
			continue;
		}
		if (cur_cls == 0)
			continue;
		nx = fx + em_cell_step(&gc);
		next_cls = 0;
		while (nx < line_len) {
			grid_get_cell(gd, nx, fy, &next_gc);
			if (~next_gc.flags & GRID_FLAG_PADDING) {
				next_cls = big ? !em_cell_is_space(&next_gc) :
				    em_word_class(&next_gc);
				break;
			}
			nx++;
		}
		if (cur_cls != next_cls)
			em_list_add(list, fx, py, 0);
	}
}

static void
em_scan_camel(struct grid *gd, u_int fy, u_int py, u_int line_len,
    struct window_copy_em_list *list)
{
	struct grid_cell	gc, prev_gc;
	u_int			fx;

	memset(&prev_gc, 0, sizeof prev_gc);
	for (fx = 0; fx < line_len; fx++) {
		grid_get_cell(gd, fx, fy, &gc);
		if (gc.flags & GRID_FLAG_PADDING)
			continue;
		if (prev_gc.data.size == 1 && prev_gc.data.data[0] == '_' &&
		    em_word_class(&gc) != 0)
			em_list_add(list, fx, py, 0);
		else if (prev_gc.data.size == 1 &&
		    prev_gc.data.data[0] >= 'a' &&
		    prev_gc.data.data[0] <= 'z' &&
		    gc.data.size == 1 &&
		    gc.data.data[0] >= 'A' &&
		    gc.data.data[0] <= 'Z')
			em_list_add(list, fx, py, 0);
		prev_gc = gc;
	}
}

static void
em_scan_query(struct grid *gd, u_int fy, u_int py, u_int line_len,
    struct window_copy_em *em, struct window_copy_em_list *list, int cis,
    int mode)
{
	struct grid_cell	gc, next_gc;
	u_int			fx, nx, span, start_fx = (mode == 1) ? 1 : 0;

	if (em->query_len == 0)
		return;
	for (fx = start_fx; fx < line_len; fx++) {
		grid_get_cell(gd, fx, fy, &gc);
		if (gc.flags & GRID_FLAG_PADDING)
			continue;
		if (!em_match_seq(gd, fy, line_len, fx, em->query,
		    em->query_len, cis, &span))
			continue;
		if (mode == 0) {
			em_list_add(list, fx, py,
			    em->motion == WINDOW_COPY_EM_FLASH ? span : 0);
		} else if (mode == 1) {
			em_list_add(list, em_prev_cell(gd, fy, fx), py, 0);
		} else {
			nx = fx + span;
			while (nx < line_len) {
				grid_get_cell(gd, nx, fy, &next_gc);
				if (~next_gc.flags & GRID_FLAG_PADDING)
					break;
				nx++;
			}
			if (nx < line_len)
				em_list_add(list, nx, py, 0);
		}
	}
}

static void
em_motion_directions(enum window_copy_em_motion motion, int *want_fwd,
    int *want_bwd)
{
	u_int	i;

	for (i = 0; i < nitems(em_motion_table); i++) {
		if (em_motion_table[i].motion == motion) {
			*want_fwd = em_motion_table[i].want_fwd;
			*want_bwd = em_motion_table[i].want_bwd;
			return;
		}
	}
	*want_fwd = 1;
	*want_bwd = 1;
}

static void
em_collect_targets(struct window_copy_em *em,
    const struct window_copy_em_view *view)
{
	struct window_copy_em_list	list;
	struct grid			*gd = view->gd;
	u_int				 py, fy, line_len;
	int				 cis = 0;

	memset(&list, 0, sizeof list);
	list.cx = view->cx;
	list.cy = view->cy;
	em_motion_directions(em->motion, &list.want_fwd, &list.want_bwd);

	if (em->motion == WINDOW_COPY_EM_FLASH)
		cis = em_query_is_cis(em);

	for (py = 0; py < view->sy; py++) {
		fy = view->base_y + py;
		if (fy >= gd->hsize + gd->sy)
			break;
		line_len = grid_line_length(gd, fy);
		if (line_len > gd->sx)
			line_len = gd->sx;
		if (line_len == 0)
			continue;

		switch (em->motion) {
		case WINDOW_COPY_EM_J:
		case WINDOW_COPY_EM_K:
		case WINDOW_COPY_EM_BD_J:
			em_scan_linewise(gd, fy, py, line_len, &list, 0);
			break;
		case WINDOW_COPY_EM_J_BIG:
		case WINDOW_COPY_EM_K_BIG:
		case WINDOW_COPY_EM_BD_J_BIG:
			em_scan_linewise(gd, fy, py, line_len, &list, 1);
			break;
		case WINDOW_COPY_EM_W:
		case WINDOW_COPY_EM_B:
		case WINDOW_COPY_EM_BD_W:
			em_scan_words(gd, fy, py, line_len, &list, 0, 0);
			break;
		case WINDOW_COPY_EM_E:
		case WINDOW_COPY_EM_GE:
		case WINDOW_COPY_EM_BD_E:
			em_scan_words(gd, fy, py, line_len, &list, 0, 1);
			break;
		case WINDOW_COPY_EM_W_BIG:
		case WINDOW_COPY_EM_B_BIG:
		case WINDOW_COPY_EM_BD_W_BIG:
			em_scan_words(gd, fy, py, line_len, &list, 1, 0);
			break;
		case WINDOW_COPY_EM_E_BIG:
		case WINDOW_COPY_EM_GE_BIG:
		case WINDOW_COPY_EM_BD_E_BIG:
			em_scan_words(gd, fy, py, line_len, &list, 1, 1);
			break;
		case WINDOW_COPY_EM_C:
			em_scan_camel(gd, fy, py, line_len, &list);
			break;
		case WINDOW_COPY_EM_F:
		case WINDOW_COPY_EM_F_BIG:
		case WINDOW_COPY_EM_BD_F:
		case WINDOW_COPY_EM_F2:
		case WINDOW_COPY_EM_F2_BIG:
		case WINDOW_COPY_EM_BD_F2:
		case WINDOW_COPY_EM_FLASH:
			em_scan_query(gd, fy, py, line_len, em, &list, cis, 0);
			break;
		case WINDOW_COPY_EM_T:
		case WINDOW_COPY_EM_BD_T:
			em_scan_query(gd, fy, py, line_len, em, &list, 0, 1);
			break;
		case WINDOW_COPY_EM_T_BIG:
		case WINDOW_COPY_EM_BD_T_BIG:
			em_scan_query(gd, fy, py, line_len, em, &list, 0, 2);
			break;
		}
	}

	em_list_finish(em, &list);
}

static void
em_compute_slots(u_int nindices, u_int nkeys, u_int **out, u_int *nslots_out)
{
	u_int	*slots, i, next, prev;
	size_t	 sum, old, grown;

	if (nindices == 0 || nkeys == 0) {
		*out = NULL;
		*nslots_out = 0;
		return;
	}
	if (nindices <= nkeys) {
		slots = xcalloc(nindices, sizeof *slots);
		for (i = 0; i < nindices; i++)
			slots[i] = 1;
		*out = slots;
		*nslots_out = nindices;
		return;
	}

	slots = xcalloc(nkeys, sizeof *slots);
	for (i = 0; i < nkeys; i++)
		slots[i] = 1;
	sum = nkeys;
	next = nkeys - 1;

	while (sum < nindices) {
		old = slots[next];
		grown = (old > (size_t)nindices) ? (size_t)nindices :
		    old * nkeys;
		sum += grown - old;
		slots[next] = (u_int)grown;
		prev = next;
		next = (next + nkeys - 1) % nkeys;
		if (sum > nindices) {
			slots[prev] -= (u_int)(sum - nindices);
			sum = nindices;
		}
	}

	*out = slots;
	*nslots_out = nkeys;
}

static void
em_build_active_keys(struct window_copy_em *em,
    const struct window_copy_em_view *view)
{
	struct grid				*gd = view->gd;
	struct grid_cell			 gc;
	struct utf8_data			*blocked = NULL;
	const struct window_copy_em_target	*t;
	u_int					 nblocked = 0, cblocked = 0;
	u_int					 i, j, fy, nx, line_len;
	int					 cis, is_blocked;

	free(em->active_keys);
	em->active_keys = NULL;
	em->active_nkeys = 0;

	if (em->motion != WINDOW_COPY_EM_FLASH || em->depth > 0) {
		if (em->all_nkeys == 0)
			return;
		em->active_keys = xreallocarray(NULL, em->all_nkeys,
		    sizeof *em->active_keys);
		memcpy(em->active_keys, em->all_keys,
		    em->all_nkeys * sizeof *em->active_keys);
		em->active_nkeys = em->all_nkeys;
		return;
	}

	cis = em_query_is_cis(em);
	for (i = 0; i < em->slice_len; i++) {
		t = &em->targets[em->slice_start + i];
		fy = view->base_y + t->y;
		if (fy >= gd->hsize + gd->sy)
			continue;
		line_len = grid_line_length(gd, fy);
		if (line_len > gd->sx)
			line_len = gd->sx;
		nx = t->x + t->match_len;
		while (nx < line_len) {
			grid_get_cell(gd, nx, fy, &gc);
			if (~gc.flags & GRID_FLAG_PADDING)
				break;
			nx++;
		}
		if (nx >= line_len || (gc.flags & GRID_FLAG_TAB))
			continue;
		if (nblocked == cblocked) {
			cblocked = (cblocked == 0) ? 32 : (cblocked * 2);
			blocked = xreallocarray(blocked, cblocked,
			    sizeof *blocked);
		}
		utf8_copy(&blocked[nblocked++], &gc.data);
	}

	em->active_keys = xreallocarray(NULL, em->all_nkeys,
	    sizeof *em->active_keys);
	for (i = 0; i < em->all_nkeys; i++) {
		is_blocked = 0;
		for (j = 0; j < nblocked; j++) {
			if (em_utf8_eq(&em->all_keys[i], &blocked[j], cis)) {
				is_blocked = 1;
				break;
			}
		}
		if (!is_blocked)
			utf8_copy(&em->active_keys[em->active_nkeys++],
			    &em->all_keys[i]);
	}
	free(blocked);

	if (em->slice_len > 1 && em->active_nkeys < 2) {
		free(em->active_keys);
		em->active_keys = NULL;
		em->active_nkeys = 0;
	}
}

static void
em_rebuild_overlay(struct window_copy_em *em,
    const struct window_copy_em_view *view)
{
	u_int					 sx = view->gd->sx;
	u_int					 sy = view->sy;
	u_int					 i, j, k, pos, sub_pos, sz;
	u_int					*sub_slots, nsub_slots;
	struct window_copy_em_cell		*ec;
	const struct window_copy_em_target	*t;

	free(em->cells);
	em->cells = NULL;
	em->cells_sx = 0;
	em->cells_sy = 0;

	free(em->slot_sizes);
	em->slot_sizes = NULL;
	em->nslots = 0;

	if (sx == 0 || sy == 0)
		return;
	em->cells = xcalloc((size_t)sx * sy, sizeof *em->cells);
	em->cells_sx = sx;
	em->cells_sy = sy;

	if (em->slice_len == 0)
		return;

	if (em->motion == WINDOW_COPY_EM_FLASH) {
		for (i = 0; i < em->slice_len; i++) {
			t = &em->targets[em->slice_start + i];
			if (t->y >= sy)
				continue;
			for (j = 0; j < t->match_len && t->x + j < sx; j++) {
				ec = &em->cells[(size_t)t->y * sx + t->x + j];
				ec->kind = WINDOW_COPY_EM_CELL_MATCH;
			}
		}
	}

	em_build_active_keys(em, view);
	if (em->active_nkeys == 0)
		return;

	em_compute_slots(em->slice_len, em->active_nkeys, &em->slot_sizes,
	    &em->nslots);

	/* Draw second-key previews first so primary labels win on collisions. */
	pos = em->slice_start;
	for (i = 0; i < em->nslots; i++) {
		sz = em->slot_sizes[i];
		if (sz > 1) {
			em_compute_slots(sz, em->all_nkeys, &sub_slots,
			    &nsub_slots);
			sub_pos = pos;
			for (j = 0; j < nsub_slots; j++) {
				for (k = 0; k < sub_slots[j]; k++) {
					t = &em->targets[sub_pos + k];
					if (t->y < sy && t->x + 1 < sx) {
						ec = &em->cells[(size_t)t->y *
						    sx + t->x + 1];
						ec->kind =
						    WINDOW_COPY_EM_CELL_SECOND;
						utf8_copy(&ec->label,
						    &em->all_keys[j]);
					}
				}
				sub_pos += sub_slots[j];
			}
			free(sub_slots);
		}
		pos += sz;
	}

	pos = em->slice_start;
	for (i = 0; i < em->nslots; i++) {
		sz = em->slot_sizes[i];
		for (k = 0; k < sz; k++) {
			t = &em->targets[pos + k];
			if (t->y < sy && t->x < sx) {
				ec = &em->cells[(size_t)t->y * sx + t->x];
				ec->kind = (sz == 1) ?
				    WINDOW_COPY_EM_CELL_DIRECT :
				    WINDOW_COPY_EM_CELL_FIRST;
				utf8_copy(&ec->label, &em->active_keys[i]);
			}
		}
		pos += sz;
	}
}

static char *
em_query_str(const struct window_copy_em *em)
{
	char	*buf;
	size_t	 total = 0, off = 0;
	u_int	 i;

	for (i = 0; i < em->query_len; i++)
		total += em->query[i].size;
	buf = xmalloc(total + 1);
	for (i = 0; i < em->query_len; i++) {
		memcpy(buf + off, em->query[i].data, em->query[i].size);
		off += em->query[i].size;
	}
	buf[off] = '\0';
	return (buf);
}

static const char *
em_motion_name(enum window_copy_em_motion motion)
{
	u_int	i;

	for (i = 0; i < nitems(em_motion_table); i++) {
		if (em_motion_table[i].motion == motion)
			return (em_motion_table[i].name);
	}
	return ("easy-motion");
}

static int
em_parse_motion(const char *name, enum window_copy_em_motion *motion_out,
    u_int *needed_out)
{
	u_int	i;

	if (name == NULL || *name == '\0')
		return (0);
	for (i = 0; i < nitems(em_motion_table); i++) {
		if (strcmp(name, em_motion_table[i].name) == 0) {
			*motion_out = em_motion_table[i].motion;
			*needed_out = em_motion_table[i].needed;
			return (1);
		}
	}
	return (0);
}

static const char *
em_menu_motion(u_char c, int g_prefix)
{
	if (g_prefix) {
		if (c == 'e')
			return ("ge");
		if (c == 'E')
			return ("gE");
		return (NULL);
	}
	switch (c) {
	case 'w': return ("w");
	case 'W': return ("W");
	case 'b': return ("b");
	case 'B': return ("B");
	case 'e': return ("e");
	case 'E': return ("E");
	case 'j': return ("j");
	case 'J': return ("J");
	case 'k': return ("k");
	case 'K': return ("K");
	case 'f': return ("f");
	case 'F': return ("F");
	case 't': return ("t");
	case 'T': return ("T");
	case 's': return ("bd-f");
	case 'S': return ("bd-f2");
	case 'c': return ("c");
	case '/': return ("flash");
	default: return (NULL);
	}
}

static void
em_update_status(struct window_copy_em *em, struct client *c)
{
	char	*qstr;

	if (c == NULL)
		return;

	if (em->state == WINDOW_COPY_EM_STATE_MENU) {
		status_message_set(c, 0, 1, 0, 1, "%s",
		    em->g_prefix ? "(easy-motion g)" : "(easy-motion)");
		em->status_shown = 1;
	} else if (em->state == WINDOW_COPY_EM_STATE_INPUT) {
		qstr = em_query_str(em);
		status_message_set(c, 0, 1, 0, 1, "(easy-motion %s) %s",
		    em_motion_name(em->motion), qstr);
		free(qstr);
		em->status_shown = 1;
	} else if (em->state == WINDOW_COPY_EM_STATE_FLASH) {
		qstr = em_query_str(em);
		if (em->query_len == 0)
			status_message_set(c, 0, 1, 0, 1, "(flash) ");
		else if (em->slice_len == 0)
			status_message_set(c, 0, 1, 0, 1,
			    "(flash) %s [no matches]", qstr);
		else if (em->active_nkeys == 0)
			status_message_set(c, 0, 1, 0, 1,
			    "(flash) %s [%u matches - type more]", qstr,
			    em->slice_len);
		else
			status_message_set(c, 0, 1, 0, 1, "(flash) %s [%u]",
			    qstr, em->slice_len);
		free(qstr);
		em->status_shown = 1;
	} else if (em->status_shown) {
		status_message_clear(c);
		em->status_shown = 0;
	}
}

static struct window_copy_em_result
em_finish_jump(struct window_copy_em **emp, struct client *c, u_int tx,
    u_int ty)
{
	struct window_copy_em_result	r;

	r = em_result(WINDOW_COPY_EM_JUMP);
	r.tx = tx;
	r.ty = ty;
	r.auto_select = (*emp)->auto_select;
	window_copy_em_clear(emp, c);
	return (r);
}

static struct window_copy_em_result
em_finish_abort(struct window_copy_em **emp, struct client *c)
{
	int	cancel_mode = (*emp)->cancel_on_abort;
	int	had_overlay = ((*emp)->state != WINDOW_COPY_EM_STATE_MENU);

	window_copy_em_clear(emp, c);
	if (cancel_mode)
		return (em_result(WINDOW_COPY_EM_CANCEL));
	return (em_result(had_overlay ? WINDOW_COPY_EM_REDRAW :
	    WINDOW_COPY_EM_NONE));
}

static struct window_copy_em_result
em_activate_targets(struct window_copy_em **emp,
    const struct window_copy_em_view *view, struct client *c)
{
	struct window_copy_em	*em = *emp;
	int			 cancel_mode = em->cancel_on_abort;

	em_collect_targets(em, view);

	if (em->ntargets == 0) {
		window_copy_em_clear(emp, c);
		if (c != NULL)
			status_message_set(c, -1, 1, 0, 1,
			    "easy-motion: no targets");
		return (em_result(cancel_mode ? WINDOW_COPY_EM_CANCEL :
		    WINDOW_COPY_EM_REDRAW));
	}

	if (em->ntargets == 1)
		return (em_finish_jump(emp, c, em->targets[0].x,
		    em->targets[0].y));

	em->state = WINDOW_COPY_EM_STATE_LABELS;
	em_rebuild_overlay(em, view);
	em_update_status(em, c);
	return (em_result(WINDOW_COPY_EM_REDRAW));
}

struct window_copy_em_result
window_copy_em_start(struct window_copy_em **emp,
    const struct window_copy_em_view *view, struct client *c,
    const char *mname, const char *arg, int auto_select, int cancel_on_abort)
{
	struct window_copy_em		*em;
	enum window_copy_em_motion	 motion;
	struct utf8_data		*parsed;
	u_int				 needed, i;

	window_copy_em_clear(emp, c);

	if (mname == NULL || *mname == '\0' || strcmp(mname, "menu") == 0) {
		em = xcalloc(1, sizeof *em);
		em->state = WINDOW_COPY_EM_STATE_MENU;
		em->auto_select = auto_select;
		em->cancel_on_abort = cancel_on_abort;
		em_load_keys(em, view->oo);
		*emp = em;
		em_update_status(em, c);
		return (em_result(WINDOW_COPY_EM_NONE));
	}

	if (!em_parse_motion(mname, &motion, &needed)) {
		if (c != NULL)
			status_message_set(c, -1, 1, 0, 1,
			    "easy-motion: unknown motion %s", mname);
		return (em_result(WINDOW_COPY_EM_NONE));
	}

	em = xcalloc(1, sizeof *em);
	em->motion = motion;
	em->needed_chars = needed;
	em->auto_select = auto_select;
	em->cancel_on_abort = cancel_on_abort;
	em_load_keys(em, view->oo);
	*emp = em;

	if (arg != NULL && *arg != '\0') {
		parsed = utf8_fromcstr(arg);
		for (i = 0; parsed[i].size != 0 &&
		    em->query_len < WINDOW_COPY_EM_MAX_QUERY; i++)
			utf8_copy(&em->query[em->query_len++], &parsed[i]);
		free(parsed);
	}

	if (motion == WINDOW_COPY_EM_FLASH) {
		em->state = WINDOW_COPY_EM_STATE_FLASH;
		if (em->query_len > 0) {
			em_collect_targets(em, view);
			if (em->ntargets == 1)
				return (em_finish_jump(emp, c, em->targets[0].x,
				    em->targets[0].y));
		}
		em_rebuild_overlay(em, view);
		em_update_status(em, c);
		return (em_result(WINDOW_COPY_EM_REDRAW));
	}

	if (needed > 0 && em->query_len < needed) {
		em->state = WINDOW_COPY_EM_STATE_INPUT;
		em_rebuild_overlay(em, view);
		em_update_status(em, c);
		return (em_result(WINDOW_COPY_EM_REDRAW));
	}

	if (needed > 0 && em->query_len > needed)
		em->query_len = needed;

	return (em_activate_targets(emp, view, c));
}

static int
em_key_to_utf8(key_code key, struct utf8_data *ud)
{
	key_code	k = key & ~KEYC_MASK_FLAGS;

	if (k & KEYC_MASK_MODIFIERS)
		return (0);
	if (k >= 0x20 && k <= 0x7e) {
		utf8_set(ud, (u_char)k);
		return (1);
	}
	if (KEYC_IS_UNICODE(k)) {
		utf8_to_data(k, ud);
		if (ud->size != 0)
			return (1);
	}
	return (0);
}

static int
em_try_label(struct window_copy_em **emp,
    const struct window_copy_em_view *view, struct client *c,
    const struct utf8_data *ch, struct window_copy_em_result *out)
{
	struct window_copy_em	*em = *emp;
	u_int			 i, offset = em->slice_start;

	if (em->nslots == 0 || em->active_nkeys == 0)
		return (0);

	for (i = 0; i < em->nslots; i++) {
		if (em_utf8_eq(&em->active_keys[i], ch, 0)) {
			if (em->slot_sizes[i] == 1) {
				*out = em_finish_jump(emp, c,
				    em->targets[offset].x,
				    em->targets[offset].y);
				return (1);
			}
			if (em->depth < WINDOW_COPY_EM_MAX_DEPTH) {
				em->stack[em->depth].start = em->slice_start;
				em->stack[em->depth].len = em->slice_len;
				em->depth++;
			}
			em->slice_start = offset;
			em->slice_len = em->slot_sizes[i];
			em->state = WINDOW_COPY_EM_STATE_LABELS;
			em_rebuild_overlay(em, view);
			em_update_status(em, c);
			*out = em_result(WINDOW_COPY_EM_REDRAW);
			return (1);
		}
		offset += em->slot_sizes[i];
	}
	return (0);
}

struct window_copy_em_result
window_copy_em_handle_key(struct window_copy_em **emp,
    const struct window_copy_em_view *view, struct client *c, key_code key)
{
	struct window_copy_em		*em = *emp;
	struct window_copy_em_result	 out;
	struct utf8_data		 ch;
	key_code			 k = key & ~KEYC_MASK_FLAGS;
	const char			*mname;
	enum window_copy_em_motion	 motion;
	u_int				 needed;

	if (em == NULL)
		return (em_result(WINDOW_COPY_EM_NONE));

	if (KEYC_IS_MOUSE(key) || k == '\033' ||
	    k == ('c' | KEYC_CTRL) || k == ('g' | KEYC_CTRL) ||
	    k == ('[' | KEYC_CTRL))
		return (em_finish_abort(emp, c));

	if (k == KEYC_BSPACE || k == 0x7f || k == ('h' | KEYC_CTRL)) {
		if (em->depth > 0) {
			em->depth--;
			em->slice_start = em->stack[em->depth].start;
			em->slice_len = em->stack[em->depth].len;
			if (em->depth == 0 &&
			    em->motion == WINDOW_COPY_EM_FLASH)
				em->state = WINDOW_COPY_EM_STATE_FLASH;
			em_rebuild_overlay(em, view);
			em_update_status(em, c);
			return (em_result(WINDOW_COPY_EM_REDRAW));
		}
		if (em->state == WINDOW_COPY_EM_STATE_MENU) {
			if (em->g_prefix) {
				em->g_prefix = 0;
				em_update_status(em, c);
				return (em_result(WINDOW_COPY_EM_NONE));
			}
			return (em_finish_abort(emp, c));
		}
		if (em->state == WINDOW_COPY_EM_STATE_INPUT) {
			if (em->query_len > 0) {
				em->query_len--;
				em_update_status(em, c);
				return (em_result(WINDOW_COPY_EM_NONE));
			}
			return (em_finish_abort(emp, c));
		}
		if (em->state == WINDOW_COPY_EM_STATE_FLASH &&
		    em->query_len > 0) {
			em->query_len--;
			if (em->query_len > 0)
				em_collect_targets(em, view);
			else {
				free(em->targets);
				em->targets = NULL;
				em->ntargets = 0;
				em->slice_start = 0;
				em->slice_len = 0;
			}
			em_rebuild_overlay(em, view);
			em_update_status(em, c);
			return (em_result(WINDOW_COPY_EM_REDRAW));
		}
		return (em_finish_abort(emp, c));
	}

	if (k == '\r' || k == '\n' || k == KEYC_KP_ENTER) {
		if (em->slice_len > 0)
			return (em_finish_jump(emp, c,
			    em->targets[em->slice_start].x,
			    em->targets[em->slice_start].y));
		return (em_finish_abort(emp, c));
	}

	if (!em_key_to_utf8(key, &ch))
		return (em_result(WINDOW_COPY_EM_NONE));

	if (em->state == WINDOW_COPY_EM_STATE_MENU) {
		if (ch.size != 1)
			return (em_finish_abort(emp, c));
		if (!em->g_prefix && ch.data[0] == 'g') {
			em->g_prefix = 1;
			em_update_status(em, c);
			return (em_result(WINDOW_COPY_EM_NONE));
		}
		mname = em_menu_motion(ch.data[0], em->g_prefix);
		em->g_prefix = 0;
		if (mname == NULL || !em_parse_motion(mname, &motion, &needed))
			return (em_finish_abort(emp, c));
		em->motion = motion;
		em->needed_chars = needed;
		em->query_len = 0;
		if (motion == WINDOW_COPY_EM_FLASH) {
			em->state = WINDOW_COPY_EM_STATE_FLASH;
			em_rebuild_overlay(em, view);
			em_update_status(em, c);
			return (em_result(WINDOW_COPY_EM_REDRAW));
		}
		if (needed > 0) {
			em->state = WINDOW_COPY_EM_STATE_INPUT;
			em_rebuild_overlay(em, view);
			em_update_status(em, c);
			return (em_result(WINDOW_COPY_EM_REDRAW));
		}
		return (em_activate_targets(emp, view, c));
	}

	if (em->state == WINDOW_COPY_EM_STATE_INPUT) {
		if (em->query_len < WINDOW_COPY_EM_MAX_QUERY)
			utf8_copy(&em->query[em->query_len++], &ch);
		if (em->query_len >= em->needed_chars)
			return (em_activate_targets(emp, view, c));
		em_update_status(em, c);
		return (em_result(WINDOW_COPY_EM_NONE));
	}

	if (em->state == WINDOW_COPY_EM_STATE_FLASH) {
		if (em->query_len > 0 && em_try_label(emp, view, c, &ch, &out))
			return (out);
		if (em->query_len < WINDOW_COPY_EM_MAX_QUERY)
			utf8_copy(&em->query[em->query_len++], &ch);
		em_collect_targets(em, view);
		if (em->ntargets == 1)
			return (em_finish_jump(emp, c, em->targets[0].x,
			    em->targets[0].y));
		em_rebuild_overlay(em, view);
		em_update_status(em, c);
		return (em_result(WINDOW_COPY_EM_REDRAW));
	}

	if (em->state == WINDOW_COPY_EM_STATE_LABELS) {
		if (em_try_label(emp, view, c, &ch, &out))
			return (out);
		return (em_finish_abort(emp, c));
	}

	return (em_result(WINDOW_COPY_EM_NONE));
}
