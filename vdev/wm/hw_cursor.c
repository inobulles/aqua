// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2026 Aymeric Wibo

#include "buf_fmt.h"
#include "wm.h"

#include <wlr/interfaces/wlr_output.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/swapchain.h>

#include <drm_fourcc.h>

#include <assert.h>

static umber_class_t const* cls = NULL;

void wm_vdev_hw_cursor_init(umber_class_t const* _cls) {
	cls = _cls;
}

void wm_vdev_destroy_hw_cursor(wm_t* wm) {
	wlr_swapchain_destroy(wm->hw_cursor.swapchain);
	wm->hw_cursor.swapchain = NULL;
}

static void output_move_hw_cursor(output_t* output, double x, double y) {
	struct wlr_box box;
	wlr_output_layout_get_box(output->wm->output_layout, output->output, &box);

	wlr_output_cursor_move(output->hw_cursor, x - box.x, y - box.y);
}

void wm_vdev_output_init_hw_cursor(output_t* output) {
	wm_t* const wm = output->wm;
	assert(wm->hw_cursor.enabled);

	output->hw_cursor = wlr_output_cursor_create(output->output);

	if (output->hw_cursor == NULL) {
		LOG_W(cls, "Failed to create HW cursor for output %s.", output->output->name);
		return;
	}

	// This function is called when a new output is attached, which includes when we wake from resume or do a VT switch.
	// New outputs start with an empty cursor plane at (0, 0), so we must redraw it and move it to the position it was at when the output was destroyed (if we suspended or VT switched).

	wm->hw_cursor.needs_redraw = true;
	output_move_hw_cursor(output, wm->hw_cursor.x, wm->hw_cursor.y);
}

// Size to use when outputs don't report any size constraints (e.g. when nested).

#define HW_CURSOR_UNCONSTRAINED_SIZE 256

static void output_get_hw_cursor_max_size(struct wlr_output* output, uint32_t* x_res, uint32_t* y_res) {
	*x_res = *y_res = 0;

	if (output->impl->set_cursor == NULL || output->software_cursor_locks > 0) {
		return;
	}

	if (output->impl->get_cursor_sizes == NULL) {
		*x_res = *y_res = HW_CURSOR_UNCONSTRAINED_SIZE;
		return;
	}

	// Choose largest size cursor plane accepts by area.

	size_t len = 0;
	struct wlr_output_cursor_size const* const sizes = output->impl->get_cursor_sizes(output, &len);

	if (sizes == NULL) {
		return;
	}

	for (size_t i = 0; i < len; i++) {
		uint64_t const area = (uint64_t) sizes[i].width * sizes[i].height;

		if (area > (uint64_t) *x_res * *y_res) {
			*x_res = sizes[i].width;
			*y_res = sizes[i].height;
		}
	}
}

void wm_vdev_get_hw_cursor_max_size(wm_t* wm, uint32_t* x_res, uint32_t* y_res) {
	// Go through outputs and find the smallest size supported by all of em.
	// XXX I guess it's technically possible for a max size on output A to be smaller than a max size on output B but that that size is not in output->impl->get_cursor_sizes() but eh.

	*x_res = *y_res = UINT32_MAX;
	output_t* output;

	wl_list_for_each(output, &wm->outputs, link) {
		uint32_t output_x_res, output_y_res;
		output_get_hw_cursor_max_size(output->output, &output_x_res, &output_y_res);

		*x_res = output_x_res < *x_res ? output_x_res : *x_res;
		*y_res = output_y_res < *y_res ? output_y_res : *y_res;
	}

	if (*x_res == UINT32_MAX || *x_res == 0 || *y_res == 0) {
		*x_res = *y_res = 0;
	}
}

int wm_vdev_schedule_hw_cursor_redraw(wm_t* wm, uint32_t x_res, uint32_t y_res, int32_t hotspot_x, int32_t hotspot_y) {
	uint32_t max_x_res, max_y_res;
	wm_vdev_get_hw_cursor_max_size(wm, &max_x_res, &max_y_res);

	if (x_res == 0 || y_res == 0 || x_res > max_x_res || y_res > max_y_res) {
		LOG_E(cls, "Hardware cursor size %ux%u is not supported (maximum is %ux%u).", x_res, y_res, max_x_res, max_y_res);
		return -1;
	}

	wm->hw_cursor.enabled = true;
	wm->hw_cursor.x_res = x_res;
	wm->hw_cursor.y_res = y_res;
	wm->hw_cursor.hotspot_x = hotspot_x;
	wm->hw_cursor.hotspot_y = hotspot_y;

	wm->hw_cursor.needs_redraw = true;

	output_t* output;

	wl_list_for_each(output, &wm->outputs, link) {
		// Outputs created before the HW cursor was enabled don't have one yet.

		if (output->hw_cursor == NULL) {
			wm_vdev_output_init_hw_cursor(output);
		}

		wlr_output_schedule_frame(output->output);
	}

	return 0;
}

// TODO Worth making errors communicate to WM that we want software cursor?

void wm_vdev_render_hw_cursor(wm_t* wm) {
	if (!wm->hw_cursor.needs_redraw) {
		return;
	}

	wm->hw_cursor.needs_redraw = false;

	// Make sure we have a correctly-sized swapchain.
	// TODO Would the requested HW cursor size ever change? Is there a point in this vs just making the buffer once?

	struct wlr_swapchain* const swapchain = wm->hw_cursor.swapchain;

	if (
		swapchain != NULL &&
		(uint32_t) swapchain->width == wm->hw_cursor.x_res &&
		(uint32_t) swapchain->height == wm->hw_cursor.y_res
	) {
		goto swapchain_sorted;
	}

	wm_vdev_destroy_hw_cursor(wm);

	struct wlr_drm_format format = {
		.format = DRM_FORMAT_ARGB8888, // This is what wlroots expects all cursor plane buffer things to be in.
		.len = 1,
		.capacity = 1,
		.modifiers = (uint64_t[]) {DRM_FORMAT_MOD_LINEAR},
	};

	wm->hw_cursor.swapchain = wlr_swapchain_create(wm->allocator, wm->hw_cursor.x_res, wm->hw_cursor.y_res, &format);

	if (wm->hw_cursor.swapchain == NULL) {
		LOG_E(cls, "Failed to create HW cursor swapchain.");
		return;
	}

swapchain_sorted:;

	struct wlr_buffer* const buf = wlr_swapchain_acquire(wm->hw_cursor.swapchain);

	if (buf == NULL) {
		LOG_E(cls, "Failed to acquire HW cursor buffer.");
		return;
	}

	struct wlr_vk_image_attribs attribs;

	if (!wlr_vk_buffer_begin_external(wm->wlr_renderer, buf, &attribs)) {
		LOG_E(cls, "Failed to hand HW cursor buffer over to custom renderer.");
		wlr_buffer_unlock(buf);
		return;
	}

	wm_vdev_track_image(wm, buf, attribs.image);

	redraw_hw_cursor_intr_t const intr = {
		.intr = INTR_REDRAW_HW_CURSOR,
		.raw_vk_image = (uintptr_t) attribs.image,
		.x_res = wm->hw_cursor.x_res,
		.y_res = wm->hw_cursor.y_res,
		.format = wm_vdev_buf_fmt_vk_to_wgpu(attribs.format),
	};

	wm_vdev_interrupt(wm, sizeof intr, &intr);

	// Without a timeline, this sets the buffer's implicit fence (or blocks until drawing is done if that isn't supported).
	// That's what wlroots waits on before copying the buffer for the cursor plane.

	if (!wlr_vk_renderer_end_external(wm->wlr_renderer, NULL, 0)) {
		LOG_E(cls, "Failed to take HW cursor buffer back from custom renderer.");
		wlr_buffer_unlock(buf);
		return;
	}

	output_t* output;

	wl_list_for_each(output, &wm->outputs, link) {
		if (output->hw_cursor == NULL) {
			continue;
		}

		if (!wlr_output_cursor_set_buffer(output->hw_cursor, buf, wm->hw_cursor.hotspot_x, wm->hw_cursor.hotspot_y)) {
			LOG_W(cls, "Failed to set HW cursor buffer on output %s.", output->output->name);
		}
	}

	wlr_buffer_unlock(buf);
}

void wm_vdev_set_hw_cursor_pos(wm_t* wm, double x, double y) {
	wm->hw_cursor.x = x;
	wm->hw_cursor.y = y;

	output_t* output;

	wl_list_for_each(output, &wm->outputs, link) {
		if (output->hw_cursor != NULL) {
			output_move_hw_cursor(output, x, y);
		}
	}
}
