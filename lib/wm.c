// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

#include "wm.h"
#include <aqua/kos.h>

#define __AQUA_LIB_COMPONENT__
#include "component.h"
#include "wm_internal.h"

#include <umber.h>

#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define SPEC "aquabsd.black.wm"

struct wm_ctx_t {
	uint64_t hid;
	uint64_t vid;

	kos_cookie_t last_cookie;

	bool is_conn;
	uint64_t conn_id;

	struct {
		uint32_t INTR_REDRAW;
		uint32_t INTR_NEW_WIN;
		uint32_t INTR_DESTROY_WIN;
		uint32_t INTR_REDRAW_WIN;
		uint32_t INTR_DESTROY_IMAGE;
		uint32_t INTR_MOUSE_MOTION;
		uint32_t INTR_MOUSE_BUTTON;
		uint32_t INTR_MOUSE_AXIS;
		uint32_t INTR_GESTURE;
		uint32_t INTR_KEY;
		uint32_t INTR_REDRAW_HW_CURSOR;
		// clang-format off
// CONST_FIELDS:BEGIN
		uint32_t MOD_SHIFT;
		uint32_t MOD_CAPS;
		uint32_t MOD_CTRL;
		uint32_t MOD_ALT;
		uint32_t MOD_MOD2;
		uint32_t MOD_MOD3;
		uint32_t MOD_META;
		uint32_t MOD_MOD5;
		uint32_t BACKEND_DRM;
		uint32_t BACKEND_WAYLAND;
		uint32_t BACKEND_X11;
		uint32_t BACKEND_HEADLESS;
// CONST_FIELDS:END
		// clang-format on
	} consts;

	struct {
		uint32_t create;
		uint32_t destroy;
		uint32_t register_interrupt;
		uint32_t loop;
		uint32_t win_notify_mouse_motion;
		uint32_t win_notify_mouse_button;
		uint32_t win_set_size;
		uint32_t win_set_resizing;
		uint32_t win_notify_mouse_axis;
		uint32_t win_notify_gesture;
		uint32_t win_notify_key;
		uint32_t get_backend;
		uint32_t schedule_frame;
		uint32_t win_close;
		uint32_t get_hw_cursor_max_x_res;
		uint32_t get_hw_cursor_max_y_res;
		uint32_t schedule_hw_cursor_redraw;
		uint32_t set_hw_cursor_pos;
		uint32_t win_hint_visible;
	} fns;

	bool last_success;
	kos_val_t last_ret;
};

static umber_class_t const* cls = NULL;
static component_t comp;

static __attribute__((constructor)) void init(void) {
	cls = umber_class_new("aqua.lib.wm", UMBER_LVL_INFO, "AQUA standard library: WM library.");
}

aqua_component_t wm_init(aqua_ctx_t ctx) {
	aqua_register_component(ctx, &comp);
	kos_req_vdev(SPEC);

	return &comp;
}

static bool probe(kos_vdev_descr_t const* vdev) {
	return strcmp((char*) vdev->spec, SPEC) == 0;
}

wm_ctx_t wm_conn(kos_vdev_descr_t const* vdev) {
	wm_ctx_t const ctx = calloc(1, sizeof *ctx);

	if (ctx == NULL) {
		LOG_E(cls, "Failed to allocate context.");
		return NULL;
	}

	ctx->hid = vdev->host_id;
	ctx->vid = vdev->vdev_id;

	ctx->is_conn = false;
	ctx->last_cookie = kos_vdev_conn(ctx->hid, ctx->vid);

	cookie_notif_conn_tuple_t tuple = {
		.cookie = ctx->last_cookie,
		.comp = &comp,
		.data = ctx,
	};

	aqua_add_pending_conn(comp.ctx, &tuple);

	kos_flush(true);

	return ctx;
}

void wm_disconn(wm_ctx_t ctx) {
	if (ctx == NULL) {
		LOG_E(cls, "Context is NULL.");
		return;
	}

	if (!ctx->is_conn) {
		LOG_W(cls, "No connection made; just freeing context memory.");
		free(ctx);
		return;
	}

	kos_vdev_disconn(ctx->conn_id);
	free(ctx);
}

static void notif_conn(kos_notif_t const* notif, void* data) {
	wm_ctx_t const ctx = data;

	if (ctx == NULL || notif->cookie != ctx->last_cookie) {
		LOG_E(cls, "No context or bad cookie.");
		return;
	}

	ctx->conn_id = notif->conn_id;
	ctx->is_conn = true;

	// Read constants.

	memset(&ctx->consts, 0xFF, sizeof ctx->consts);

	for (size_t i = 0; i < notif->conn.const_count; i++) {
		kos_const_t const* const c = &notif->conn.consts[i];
		char const* const name = (void*) c->name;

		if (strcmp(name, "INTR_REDRAW") == 0) {
			ctx->consts.INTR_REDRAW = c->val.u8;
		}

		if (strcmp(name, "INTR_NEW_WIN") == 0) {
			ctx->consts.INTR_NEW_WIN = c->val.u8;
		}

		if (strcmp(name, "INTR_DESTROY_WIN") == 0) {
			ctx->consts.INTR_DESTROY_WIN = c->val.u8;
		}

		if (strcmp(name, "INTR_REDRAW_WIN") == 0) {
			ctx->consts.INTR_REDRAW_WIN = c->val.u8;
		}

		if (strcmp(name, "INTR_DESTROY_IMAGE") == 0) {
			ctx->consts.INTR_DESTROY_IMAGE = c->val.u8;
		}

		if (strcmp(name, "INTR_MOUSE_MOTION") == 0) {
			ctx->consts.INTR_MOUSE_MOTION = c->val.u8;
		}

		if (strcmp(name, "INTR_MOUSE_BUTTON") == 0) {
			ctx->consts.INTR_MOUSE_BUTTON = c->val.u8;
		}

		if (strcmp(name, "INTR_MOUSE_AXIS") == 0) {
			ctx->consts.INTR_MOUSE_AXIS = c->val.u8;
		}

		if (strcmp(name, "INTR_GESTURE") == 0) {
			ctx->consts.INTR_GESTURE = c->val.u8;
		}

		if (strcmp(name, "INTR_KEY") == 0) {
			ctx->consts.INTR_KEY = c->val.u8;
		}

		if (strcmp(name, "INTR_REDRAW_HW_CURSOR") == 0) {
			ctx->consts.INTR_REDRAW_HW_CURSOR = c->val.u8;
		}

		// clang-format off
// CONST_READS:BEGIN
		if (strcmp(name, "MOD_SHIFT") == 0) {
			ctx->consts.MOD_SHIFT = c->val.u32;
		}

		if (strcmp(name, "MOD_CAPS") == 0) {
			ctx->consts.MOD_CAPS = c->val.u32;
		}

		if (strcmp(name, "MOD_CTRL") == 0) {
			ctx->consts.MOD_CTRL = c->val.u32;
		}

		if (strcmp(name, "MOD_ALT") == 0) {
			ctx->consts.MOD_ALT = c->val.u32;
		}

		if (strcmp(name, "MOD_MOD2") == 0) {
			ctx->consts.MOD_MOD2 = c->val.u32;
		}

		if (strcmp(name, "MOD_MOD3") == 0) {
			ctx->consts.MOD_MOD3 = c->val.u32;
		}

		if (strcmp(name, "MOD_META") == 0) {
			ctx->consts.MOD_META = c->val.u32;
		}

		if (strcmp(name, "MOD_MOD5") == 0) {
			ctx->consts.MOD_MOD5 = c->val.u32;
		}

		if (strcmp(name, "BACKEND_DRM") == 0) {
			ctx->consts.BACKEND_DRM = c->val.u8;
		}

		if (strcmp(name, "BACKEND_WAYLAND") == 0) {
			ctx->consts.BACKEND_WAYLAND = c->val.u8;
		}

		if (strcmp(name, "BACKEND_X11") == 0) {
			ctx->consts.BACKEND_X11 = c->val.u8;
		}

		if (strcmp(name, "BACKEND_HEADLESS") == 0) {
			ctx->consts.BACKEND_HEADLESS = c->val.u8;
		}
// CONST_READS:END
		// clang-format on
	}

	for (size_t i = 0; i < sizeof ctx->consts / sizeof(uint32_t); i++) {
		if (((uint32_t*) &ctx->consts)[i] != -1u) {
			continue;
		}

		LOG_E(cls, "Missing constant %d; disabling connection.", i);
		ctx->is_conn = false;
		break;
	}

	// Read functions.

	memset(&ctx->fns, 0xFF, sizeof ctx->fns);

	for (size_t i = 0; i < notif->conn.fn_count; i++) {
		kos_fn_t const* fn = &notif->conn.fns[i];
		char const* name = (void*) fn->name;

		if (
			strcmp(name, "create") == 0 &&
			fn->ret_type == KOS_TYPE_OPAQUE_PTR &&
			fn->param_count == 0
		) {
			ctx->fns.create = i;
		}

		if (
			strcmp(name, "destroy") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.destroy = i;
		}

		if (
			strcmp(name, "register_interrupt") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 2 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "ino") == 0
		) {
			ctx->fns.register_interrupt = i;
		}

		if (
			strcmp(name, "loop") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.loop = i;
		}

		if (
			strcmp(name, "win_notify_mouse_motion") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 4 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "time") == 0 &&
			fn->params[2].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[2].name, "x") == 0 &&
			fn->params[3].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[3].name, "y") == 0
		) {
			ctx->fns.win_notify_mouse_motion = i;
		}

		if (
			strcmp(name, "win_notify_mouse_button") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 4 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "time") == 0 &&
			fn->params[2].type == KOS_TYPE_BOOL &&
			strcmp((char*) fn->params[2].name, "pressed") == 0 &&
			fn->params[3].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[3].name, "button") == 0
		) {
			ctx->fns.win_notify_mouse_button = i;
		}

		if (
			strcmp(name, "win_set_size") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 3 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "x_res") == 0 &&
			fn->params[2].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[2].name, "y_res") == 0
		) {
			ctx->fns.win_set_size = i;
		}

		if (
			strcmp(name, "win_set_resizing") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 2 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_BOOL &&
			strcmp((char*) fn->params[1].name, "resizing") == 0
		) {
			ctx->fns.win_set_resizing = i;
		}

		if (
			strcmp(name, "win_notify_mouse_axis") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 7 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "time") == 0 &&
			fn->params[2].type == KOS_TYPE_U8 &&
			strcmp((char*) fn->params[2].name, "source") == 0 &&
			fn->params[3].type == KOS_TYPE_U8 &&
			strcmp((char*) fn->params[3].name, "orientation") == 0 &&
			fn->params[4].type == KOS_TYPE_U8 &&
			strcmp((char*) fn->params[4].name, "direction") == 0 &&
			fn->params[5].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[5].name, "delta") == 0 &&
			fn->params[6].type == KOS_TYPE_I32 &&
			strcmp((char*) fn->params[6].name, "delta_discrete") == 0
		) {
			ctx->fns.win_notify_mouse_axis = i;
		}

		if (
			strcmp(name, "win_notify_gesture") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 10 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "time") == 0 &&
			fn->params[2].type == KOS_TYPE_U8 &&
			strcmp((char*) fn->params[2].name, "kind") == 0 &&
			fn->params[3].type == KOS_TYPE_U8 &&
			strcmp((char*) fn->params[3].name, "phase") == 0 &&
			fn->params[4].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[4].name, "fingers") == 0 &&
			fn->params[5].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[5].name, "dx") == 0 &&
			fn->params[6].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[6].name, "dy") == 0 &&
			fn->params[7].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[7].name, "scale") == 0 &&
			fn->params[8].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[8].name, "rotation") == 0 &&
			fn->params[9].type == KOS_TYPE_BOOL &&
			strcmp((char*) fn->params[9].name, "cancelled") == 0
		) {
			ctx->fns.win_notify_gesture = i;
		}

		if (
			strcmp(name, "win_notify_key") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 4 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "time") == 0 &&
			fn->params[2].type == KOS_TYPE_BOOL &&
			strcmp((char*) fn->params[2].name, "pressed") == 0 &&
			fn->params[3].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[3].name, "keycode") == 0
		) {
			ctx->fns.win_notify_key = i;
		}

		if (
			strcmp(name, "get_backend") == 0 &&
			fn->ret_type == KOS_TYPE_U8 &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.get_backend = i;
		}

		if (
			strcmp(name, "schedule_frame") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.schedule_frame = i;
		}

		if (
			strcmp(name, "win_close") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0
		) {
			ctx->fns.win_close = i;
		}

		if (
			strcmp(name, "get_hw_cursor_max_x_res") == 0 &&
			fn->ret_type == KOS_TYPE_U32 &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.get_hw_cursor_max_x_res = i;
		}

		if (
			strcmp(name, "get_hw_cursor_max_y_res") == 0 &&
			fn->ret_type == KOS_TYPE_U32 &&
			fn->param_count == 1 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0
		) {
			ctx->fns.get_hw_cursor_max_y_res = i;
		}

		if (
			strcmp(name, "schedule_hw_cursor_redraw") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 5 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0 &&
			fn->params[1].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[1].name, "x_res") == 0 &&
			fn->params[2].type == KOS_TYPE_U32 &&
			strcmp((char*) fn->params[2].name, "y_res") == 0 &&
			fn->params[3].type == KOS_TYPE_I32 &&
			strcmp((char*) fn->params[3].name, "hotspot_x") == 0 &&
			fn->params[4].type == KOS_TYPE_I32 &&
			strcmp((char*) fn->params[4].name, "hotspot_y") == 0
		) {
			ctx->fns.schedule_hw_cursor_redraw = i;
		}

		if (
			strcmp(name, "set_hw_cursor_pos") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 3 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "wm") == 0 &&
			fn->params[1].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[1].name, "x") == 0 &&
			fn->params[2].type == KOS_TYPE_F64 &&
			strcmp((char*) fn->params[2].name, "y") == 0
		) {
			ctx->fns.set_hw_cursor_pos = i;
		}

		if (
			strcmp(name, "win_hint_visible") == 0 &&
			fn->ret_type == KOS_TYPE_VOID &&
			fn->param_count == 2 &&
			fn->params[0].type == KOS_TYPE_OPAQUE_PTR &&
			strcmp((char*) fn->params[0].name, "win") == 0 &&
			fn->params[1].type == KOS_TYPE_BOOL &&
			strcmp((char*) fn->params[1].name, "visible") == 0
		) {
			ctx->fns.win_hint_visible = i;
		}
	}

	for (size_t i = 0; i < sizeof ctx->fns / sizeof(uint32_t); i++) {
		if (((uint32_t*) &ctx->fns)[i] != -1u) {
			continue;
		}

		LOG_E(cls, "Missing function %d; disabling connection.", i);
		ctx->is_conn = false;
		break;
	}
}

static void notif_conn_fail(kos_notif_t const* notif, void* data) {
	(void) notif;
	(void) data;

	LOG_E(cls, "TODO Connection failed, but how do we handle this?");
}

static void notif_call_ret(kos_notif_t const* notif, void* data) {
	wm_ctx_t const ctx = data;

	if (ctx == NULL || !ctx->is_conn || notif->cookie != ctx->last_cookie) {
		LOG_E(cls, "No context, not connected, or bad cookie.");
		return;
	}

	ctx->last_success = true;
	ctx->last_ret = notif->call_ret.ret;
}

static void notif_call_fail(kos_notif_t const* notif, void* data) {
	wm_ctx_t const ctx = data;
	ctx->last_success = false;

	(void) notif;

	LOG_E(cls, "TODO Call failed, but how do we handle this?");
}

// Actual function implementations.

wm_t wm_create(wm_ctx_t ctx) {
	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return NULL;
	}

	wm_t const wm = calloc(1, sizeof *wm);

	if (wm == NULL) {
		LOG_E(cls, "Failed to allocate WM.");
		return NULL;
	}

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.create, NULL);
	kos_flush(true);

	wm->ctx = ctx;
	wm->opaque_ptr = ctx->last_ret.opaque_ptr;
	wm->ino = kos_gen_ino();

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
		{.u32 = 0},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.register_interrupt, args);
	ctx->last_success = false;
	kos_flush(true);

	// If the interrupt registration was successful, add it to our interrupt vector.

	if (!ctx->last_success) {
		return wm;
	}

	aqua_add_interrupt(comp.ctx, wm->ino, &comp, wm);

	return wm;
}

void wm_destroy(wm_t wm) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_W(cls, "No connection made; just freeing font memory.");
		free(wm);
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.destroy, args);
	free(wm);
}

void wm_register_redraw_cb(wm_t wm, wm_redraw_cb_t cb, void* data) {
	wm->redraw = cb;
	wm->redraw_data = data;
}

void wm_register_destroy_image_cb(wm_t wm, wm_destroy_image_cb_t cb, void* data) {
	wm->destroy_image = cb;
	wm->destroy_image_data = data;
}

void wm_register_redraw_hw_cursor_cb(wm_t wm, wm_redraw_hw_cursor_cb_t cb, void* data) {
	wm->redraw_hw_cursor = cb;
	wm->redraw_hw_cursor_data = data;
}

void wm_register_new_win_cb(wm_t wm, wm_new_win_cb_t cb, void* data) {
	wm->new_win = cb;
	wm->new_win_data = data;
}

void wm_register_destroy_win_cb(wm_t wm, wm_destroy_win_cb_t cb, void* data) {
	wm->destroy_win = cb;
	wm->destroy_win_data = data;
}

void wm_register_redraw_win_cb(wm_t wm, wm_redraw_win_cb_t cb, void* data) {
	wm->redraw_win = cb;
	wm->redraw_win_data = data;
}

void wm_register_mouse_motion_cb(wm_t wm, wm_mouse_motion_cb_t cb, void* data) {
	wm->mouse_motion = cb;
	wm->mouse_motion_data = data;
}

void wm_register_mouse_button_cb(wm_t wm, wm_mouse_button_cb_t cb, void* data) {
	wm->mouse_button = cb;
	wm->mouse_button_data = data;
}

void wm_register_mouse_axis_cb(wm_t wm, wm_mouse_axis_cb_t cb, void* data) {
	wm->mouse_axis = cb;
	wm->mouse_axis_data = data;
}

void wm_register_gesture_cb(wm_t wm, wm_gesture_cb_t cb, void* data) {
	wm->gesture = cb;
	wm->gesture_data = data;
}

void wm_register_key_cb(wm_t wm, wm_key_cb_t cb, void* data) {
	wm->key = cb;
	wm->key_data = data;
}

void wm_loop(wm_t wm) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.loop, args);
	kos_flush(true);
}

void wm_win_notify_mouse_motion(wm_t wm, wm_win_t win, uint32_t time, uint32_t x, uint32_t y) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = time},
		{.u32 = x},
		{.u32 = y},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_notify_mouse_motion, args);
	kos_flush(true);
}

void wm_win_notify_mouse_button(wm_t wm, wm_win_t win, uint32_t time, bool pressed, uint32_t button) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = time},
		{.b = pressed},
		{.u32 = button},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_notify_mouse_button, args);
	kos_flush(true);
}

void wm_win_notify_key(wm_t wm, wm_win_t win, uint32_t time, bool pressed, uint32_t keycode) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = time},
		{.b = pressed},
		{.u32 = keycode},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_notify_key, args);
	kos_flush(true);
}

void wm_win_notify_mouse_axis(
	wm_t wm,
	wm_win_t win,
	uint32_t time,
	wm_axis_source_t source,
	wm_axis_orientation_t orientation,
	wm_axis_direction_t direction,
	double delta,
	int32_t delta_discrete
) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = time},
		{.u8 = source},
		{.u8 = orientation},
		{.u8 = direction},
		{.f64 = delta},
		{.i32 = delta_discrete},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_notify_mouse_axis, args);
	kos_flush(true);
}

void wm_win_notify_gesture(
	wm_t wm,
	wm_win_t win,
	uint32_t time,
	wm_gesture_kind_t kind,
	wm_gesture_phase_t phase,
	uint32_t fingers,
	double dx,
	double dy,
	double scale,
	double rotation,
	bool cancelled
) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = time},
		{.u8 = kind},
		{.u8 = phase},
		{.u32 = fingers},
		{.f64 = dx},
		{.f64 = dy},
		{.f64 = scale},
		{.f64 = rotation},
		{.b = cancelled},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_notify_gesture, args);
	kos_flush(true);
}

void wm_win_set_size(wm_t wm, wm_win_t win, uint32_t x_res, uint32_t y_res) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.u32 = x_res},
		{.u32 = y_res},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_set_size, args);
	kos_flush(true);
}

void wm_win_set_resizing(wm_t wm, wm_win_t win, bool resizing) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.b = resizing},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_set_resizing, args);
	kos_flush(true);
}

void wm_win_close(wm_t wm, wm_win_t win) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_close, args);
	kos_flush(true);
}

void wm_win_hint_visible(wm_t wm, wm_win_t win, bool visible) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = {0, win}},
		{.b = visible},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.win_hint_visible, args);
	kos_flush(true);
}

// Translate the VDEV's backend into a wm_backend_t.

static wm_backend_t conv_backend(wm_ctx_t ctx, uint32_t vdev_backend) {
	// clang-format off
// CONV_BACKEND:BEGIN
	if (vdev_backend == ctx->consts.BACKEND_DRM) {
		return WM_BACKEND_DRM;
	}

	if (vdev_backend == ctx->consts.BACKEND_WAYLAND) {
		return WM_BACKEND_WAYLAND;
	}

	if (vdev_backend == ctx->consts.BACKEND_X11) {
		return WM_BACKEND_X11;
	}

	if (vdev_backend == ctx->consts.BACKEND_HEADLESS) {
		return WM_BACKEND_HEADLESS;
	}
// CONV_BACKEND:END
	// clang-format on

	return WM_BACKEND_UNKNOWN;
}

wm_backend_t wm_get_backend(wm_t wm) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return WM_BACKEND_UNKNOWN;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.get_backend, args);
	ctx->last_success = false;
	kos_flush(true);

	if (!ctx->last_success) {
		return WM_BACKEND_UNKNOWN;
	}

	return conv_backend(ctx, ctx->last_ret.u8);
}

static int call_wm_u32(wm_t wm, uint32_t fn, uint32_t* ret) {
	wm_ctx_t const ctx = wm->ctx;

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, fn, args);
	ctx->last_success = false;
	kos_flush(true);

	if (!ctx->last_success) {
		return -1;
	}

	*ret = ctx->last_ret.u32;
	return 0;
}

int wm_get_hw_cursor_max_size(wm_t wm, uint32_t* x_res, uint32_t* y_res) {
	wm_ctx_t const ctx = wm->ctx;

	*x_res = *y_res = 0;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return -1;
	}

	uint32_t max_x_res, max_y_res;

	if (
		call_wm_u32(wm, ctx->fns.get_hw_cursor_max_x_res, &max_x_res) < 0 ||
		call_wm_u32(wm, ctx->fns.get_hw_cursor_max_y_res, &max_y_res) < 0
	) {
		LOG_E(cls, "Failed to get maximum hardware cursor size.");
		return -1;
	}

	if (max_x_res == 0 || max_y_res == 0) {
		return -1;
	}

	*x_res = max_x_res;
	*y_res = max_y_res;

	return 0;
}

int wm_schedule_hw_cursor_redraw(wm_t wm, uint32_t x_res, uint32_t y_res, int32_t hotspot_x, int32_t hotspot_y) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return -1;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
		{.u32 = x_res},
		{.u32 = y_res},
		{.i32 = hotspot_x},
		{.i32 = hotspot_y},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.schedule_hw_cursor_redraw, args);
	ctx->last_success = false;
	kos_flush(true);

	return ctx->last_success ? 0 : -1;
}

void wm_set_hw_cursor_pos(wm_t wm, double x, double y) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
		{.f64 = x},
		{.f64 = y},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.set_hw_cursor_pos, args);
	kos_flush(true);
}

void wm_schedule_frame(wm_t wm) {
	wm_ctx_t const ctx = wm->ctx;

	if (ctx == NULL || !ctx->is_conn) {
		LOG_E(cls, "No context or not connected.");
		return;
	}

	kos_val_t const args[] = {
		{.opaque_ptr = wm->opaque_ptr},
	};

	ctx->last_cookie = kos_vdev_call(ctx->conn_id, ctx->fns.schedule_frame, args);
	kos_flush(true);
}

typedef struct __attribute__((packed)) {
	uint8_t type;
} intr_generic_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t raw_vk_image;
	uint32_t x_res;
	uint32_t y_res;
} intr_redraw_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t raw_vk_image;
	uint32_t x_res;
	uint32_t y_res;
	uint32_t format;
} intr_redraw_hw_cursor_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t win;
	char const* app_id;
} intr_new_win_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t win;
} intr_destroy_win_t;

typedef struct __attribute__((packed)) {
	int32_t x, y;
	uint32_t x_res, y_res;
	uint64_t raw_image;
	uint32_t format;
	uint8_t opaque;
} intr_redraw_win_surf_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t win;
	uint32_t x_res;
	uint32_t y_res;
	uint8_t size_acked;
	uint32_t surf_count;
	intr_redraw_win_surf_t surfs[];
} intr_redraw_win_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint64_t raw_image;
} intr_destroy_image_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint32_t time;
	uint8_t is_abs;

	union {
		double dx, x;
	};

	union {
		double dy, y;
	};

	double unaccel_dx, unaccel_dy;
	uint32_t mods;
} intr_mouse_motion_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint32_t time;
	uint8_t pressed;
	uint32_t button;
	uint32_t mods;
} intr_mouse_button_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint32_t time;
	uint8_t source;
	uint8_t orientation;
	uint8_t direction;
	double delta;
	int32_t delta_discrete;
	uint32_t mods;
} intr_mouse_axis_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint32_t time;
	uint8_t kind;
	uint8_t phase;
	uint32_t fingers;
	double dx, dy;
	double scale;
	double rotation;
	uint8_t cancelled;
	uint32_t mods;
} intr_gesture_t;

typedef struct __attribute__((packed)) {
	intr_generic_t generic;
	uint32_t time;
	uint8_t pressed;
	uint32_t keycode;
	uint32_t keysym;
	uint32_t mods;
} intr_key_t;

// Translate the VDEV's modifier bitmask into a wm_mod_t one.

static uint32_t conv_mods(wm_ctx_t ctx, uint32_t vdev_mods) {
	uint32_t mods = 0;

	// clang-format off
// CONV_MODS:BEGIN
	if (vdev_mods & ctx->consts.MOD_SHIFT) {
		mods |= WM_MOD_SHIFT;
	}

	if (vdev_mods & ctx->consts.MOD_CAPS) {
		mods |= WM_MOD_CAPS;
	}

	if (vdev_mods & ctx->consts.MOD_CTRL) {
		mods |= WM_MOD_CTRL;
	}

	if (vdev_mods & ctx->consts.MOD_ALT) {
		mods |= WM_MOD_ALT;
	}

	if (vdev_mods & ctx->consts.MOD_MOD2) {
		mods |= WM_MOD_MOD2;
	}

	if (vdev_mods & ctx->consts.MOD_MOD3) {
		mods |= WM_MOD_MOD3;
	}

	if (vdev_mods & ctx->consts.MOD_META) {
		mods |= WM_MOD_META;
	}

	if (vdev_mods & ctx->consts.MOD_MOD5) {
		mods |= WM_MOD_MOD5;
	}
// CONV_MODS:END
	// clang-format on

	return mods;
}

static void interrupt(kos_notif_t const* notif, void* data) {
	assert(notif->kind == KOS_NOTIF_INTERRUPT);

	wm_t const wm = data;
	wm_ctx_t const ctx = wm->ctx;

	if (wm->ino != notif->interrupt.ino) {
		return;
	}

	if (!ctx->is_conn) {
		return;
	}

	intr_generic_t const* const intr = notif->interrupt.data;

	if (notif->interrupt.data_size < sizeof *intr) {
		return;
	}

	if (intr->type == ctx->consts.INTR_REDRAW) {
		intr_redraw_t const* const redraw = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *redraw) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->redraw != NULL) {
			wm->redraw(
				wm,
				(void*) (uintptr_t) redraw->raw_vk_image,
				redraw->x_res,
				redraw->y_res,
				wm->redraw_data
			);
		}
	}

	else if (intr->type == ctx->consts.INTR_NEW_WIN) {
		intr_new_win_t const* const new_win = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *new_win) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->new_win != NULL) {
			wm->new_win(wm, new_win->win, new_win->app_id, wm->new_win_data);
		}
	}

	else if (intr->type == ctx->consts.INTR_DESTROY_WIN) {
		intr_destroy_win_t const* const destroy_win = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *destroy_win) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->destroy_win != NULL) {
			wm->destroy_win(wm, destroy_win->win, wm->destroy_win_data);
		}
	}

	else if (intr->type == ctx->consts.INTR_REDRAW_WIN) {
		intr_redraw_win_t const* const redraw_win = notif->interrupt.data;

		if (
			notif->interrupt.data_size < sizeof *redraw_win ||
			notif->interrupt.data_size < sizeof *redraw_win + redraw_win->surf_count * sizeof *redraw_win->surfs
		) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->redraw_win == NULL) {
			return;
		}

		size_t const surf_count = redraw_win->surf_count;
		wm_surf_t* const surfs = calloc(surf_count, sizeof *surfs);

		if (surfs == NULL) {
			LOG_E(cls, "Failed to allocate surfaces.");
			return;
		}

		for (size_t i = 0; i < surf_count; i++) {
			intr_redraw_win_surf_t const* const surf = &redraw_win->surfs[i];

			surfs[i] = (wm_surf_t) {
				.x = surf->x,
				.y = surf->y,
				.x_res = surf->x_res,
				.y_res = surf->y_res,
				.raw_image = (void*) (uintptr_t) surf->raw_image,
				.format = surf->format,
				.opaque = surf->opaque,
			};
		}

		wm->redraw_win(wm, redraw_win->win, redraw_win->x_res, redraw_win->y_res, redraw_win->size_acked, surf_count, surfs, wm->redraw_win_data);
		free(surfs);
	}

	else if (intr->type == ctx->consts.INTR_DESTROY_IMAGE) {
		intr_destroy_image_t const* const destroy_image = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *destroy_image) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->destroy_image != NULL) {
			wm->destroy_image(wm, (void*) (uintptr_t) destroy_image->raw_image, wm->destroy_image_data);
		}
	}

	else if (intr->type == ctx->consts.INTR_MOUSE_MOTION) {
		intr_mouse_motion_t const* const motion = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *motion) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->mouse_motion != NULL) {
			wm->mouse_motion(
				wm,
				motion->time,
				motion->is_abs,
				motion->dx,
				motion->dy,
				motion->x,
				motion->y,
				motion->unaccel_dx,
				motion->unaccel_dy,
				conv_mods(ctx, motion->mods),
				wm->mouse_motion_data
			);
		}
	}

	else if (intr->type == ctx->consts.INTR_MOUSE_BUTTON) {
		intr_mouse_button_t const* const button = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *button) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->mouse_button != NULL) {
			wm->mouse_button(wm, button->time, button->pressed, button->button, conv_mods(ctx, button->mods), wm->mouse_button_data);
		}
	}

	else if (intr->type == ctx->consts.INTR_MOUSE_AXIS) {
		intr_mouse_axis_t const* const axis = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *axis) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->mouse_axis != NULL) {
			wm->mouse_axis(
				wm,
				axis->time,
				axis->source,
				axis->orientation,
				axis->direction,
				axis->delta,
				axis->delta_discrete,
				conv_mods(ctx, axis->mods),
				wm->mouse_axis_data
			);
		}
	}

	else if (intr->type == ctx->consts.INTR_GESTURE) {
		intr_gesture_t const* const gesture = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *gesture) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->gesture != NULL) {
			wm->gesture(
				wm,
				gesture->time,
				gesture->kind,
				gesture->phase,
				gesture->fingers,
				gesture->dx,
				gesture->dy,
				gesture->scale,
				gesture->rotation,
				gesture->cancelled,
				conv_mods(ctx, gesture->mods),
				wm->gesture_data
			);
		}
	}

	else if (intr->type == ctx->consts.INTR_REDRAW_HW_CURSOR) {
		intr_redraw_hw_cursor_t const* const redraw = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *redraw) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->redraw_hw_cursor != NULL) {
			wm->redraw_hw_cursor(
				wm,
				(void*) (uintptr_t) redraw->raw_vk_image,
				redraw->x_res,
				redraw->y_res,
				redraw->format,
				wm->redraw_hw_cursor_data
			);
		}
	}

	else if (intr->type == ctx->consts.INTR_KEY) {
		intr_key_t const* const key = notif->interrupt.data;

		if (notif->interrupt.data_size < sizeof *key) {
			LOG_E(cls, "TODO Error message.");
			return;
		}

		if (wm->key != NULL) {
			wm->key(wm, key->time, key->pressed, key->keycode, key->keysym, conv_mods(ctx, key->mods), wm->key_data);
		}
	}
}

static component_t comp = {
	.probe = probe,
	.notif_conn = notif_conn,
	.notif_conn_fail = notif_conn_fail,
	.notif_call_ret = notif_call_ret,
	.notif_call_fail = notif_call_fail,
	.interrupt = interrupt,
	.vdev_count = 0,
	.vdevs = NULL,
};
