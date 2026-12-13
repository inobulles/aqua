// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

package main

import (
	"math"
	"unsafe"

	wgpu "github.com/inobulles/aqua/external/go-webgpu"
)

type WgpuBackendDivData struct {
	IWgpuBackendData

	mvp_buf      *wgpu.Buffer
	colour_buf   *wgpu.Buffer
	rounding_buf *wgpu.Buffer

	tex *WgpuTexture

	pipeline   *Pipeline
	bind_group *wgpu.BindGroup

	frost *WgpuBackendDivDataFrost

	// Shadow quad, drawn behind the div.
	// These are nil until the div's shadow is first visible.

	shadow_mvp_buf    *wgpu.Buffer
	shadow_param_buf  *wgpu.Buffer
	shadow_bind_group *wgpu.BindGroup

	w, h uint32
}

// Shadow parameters, in pixels.
// The shadow extends SHADOW_EXTENT on either side, SHADOW_EXTENT-SHADOW_OFFSET above, and SHADOW_EXTENT+SHADOW_OFFSET below the div.

const SHADOW_EXTENT = 130
const SHADOW_OFFSET = 64
const SHADOW_OPACITY = 0.5

func (d *WgpuBackendDivData) release() {
	if d.mvp_buf != nil {
		d.mvp_buf.Release()
	}
	if d.colour_buf != nil {
		d.colour_buf.Release()
	}
	if d.rounding_buf != nil {
		d.rounding_buf.Release()
	}
	if d.tex != nil {
		d.tex.Release()
	}
	if d.bind_group != nil {
		d.bind_group.Release()
	}
	if d.frost != nil {
		d.frost.Release()
	}

	d.release_shadow()
}

func (d *WgpuBackendDivData) release_shadow() {
	if d.shadow_mvp_buf != nil {
		d.shadow_mvp_buf.Release()
	}
	if d.shadow_param_buf != nil {
		d.shadow_param_buf.Release()
	}
	if d.shadow_bind_group != nil {
		d.shadow_bind_group.Release()
	}

	d.shadow_mvp_buf = nil
	d.shadow_param_buf = nil
	d.shadow_bind_group = nil
}

func (d *WgpuBackendDivData) create_shadow(b *WgpuBackend) error {
	var err error

	if d.shadow_mvp_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		Size:  64,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create shadow MVP matrix buffer.")
		return err
	}

	if d.shadow_param_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		// Note that the size of the Shadow struct is 32 bytes because of padding, not 28.
		Size:  32,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create shadow parameter buffer.")
		return err
	}

	if d.shadow_bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
		Layout: b.shadow_pipeline.bind_group_layout,
		Entries: []wgpu.BindGroupEntry{
			{
				Binding: 0,
				Buffer:  d.shadow_mvp_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 8,
				Buffer:  d.shadow_param_buf,
				Size:    wgpu.WholeSize,
			},
		},
	}); err != nil {
		println("Can't create shadow bind group.")
	}

	return err
}

func (d *WgpuBackendDivData) create_solid_bind_group(b *WgpuBackend) error {
	var err error
	d.pipeline = &b.solid_pipeline.Pipeline

	if d.bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
		Layout: d.pipeline.bind_group_layout,
		Entries: []wgpu.BindGroupEntry{
			{
				Binding: 0,
				Buffer:  d.mvp_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 1,
				Buffer:  d.colour_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 2,
				Buffer:  d.rounding_buf,
				Size:    wgpu.WholeSize,
			},
		},
	}); err != nil {
		println("Can't create solid bind group.")
	}

	return err
}

func (d *WgpuBackendDivData) create_texture_bind_group(b *WgpuBackend, e *Div) error {
	var err error
	d.pipeline = &b.texture_pipeline.Pipeline

	// Opaque textures have their alpha channel ignored.

	if e.is_opaque() {
		d.pipeline = &b.texture_opaque_pipeline.Pipeline
	}

	if d.bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
		Layout: d.pipeline.bind_group_layout,
		Entries: []wgpu.BindGroupEntry{
			{
				Binding: 0,
				Buffer:  d.mvp_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 1,
				Buffer:  d.colour_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 2,
				Buffer:  d.rounding_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding:     3,
				TextureView: d.tex.view,
			},
			{
				Binding: 4,
				Sampler: d.tex.sampler,
			},
		},
	}); err != nil {
		println("Can't create texture bind group.")
	}

	return err
}

func (d *WgpuBackendDivData) create_frost_bind_group(b *WgpuBackend) error {
	var err error
	d.pipeline = &b.frost_pipeline.Pipeline

	if d.bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
		Layout: d.pipeline.bind_group_layout,
		Entries: []wgpu.BindGroupEntry{
			{
				Binding: 0,
				Buffer:  d.mvp_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 1,
				Buffer:  d.colour_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding: 2,
				Buffer:  d.rounding_buf,
				Size:    wgpu.WholeSize,
			},
			{
				Binding:     3,
				TextureView: d.tex.view,
			},
			{
				Binding: 4,
				Sampler: d.tex.sampler,
			},
			{
				Binding:     5,
				TextureView: d.frost.last.view,
			},
			{
				Binding: 6,
				Sampler: d.frost.last.sampler,
			},
			{
				Binding: 7,
				Buffer:  d.frost.final_frost_param_buf,
				Size:    wgpu.WholeSize,
			},
		},
	}); err != nil {
		println("Can't create frost bind group.")
	}

	return err
}

func (b *WgpuBackend) gen_div_backend_data(e *Div, w, h uint32) error {
	// If we already have backend data, free everything.

	if e.backend_data != nil {
		b.free_elem(e)
	}

	data := WgpuBackendDivData{w: w, h: h}

	// Create MVP matrix buffer.

	var err error

	if data.mvp_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		Size:  64,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create MVP matrix buffer.")
		data.release()
		return err
	}

	// Create colour vector buffer.

	if data.colour_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		Size:  16,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create colour vector buffer.")
		data.release()
		return err
	}

	// Create rounding parameter buffer.

	if data.rounding_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		// Note that the size of the Rounding struct is 16 bytes because of padding, not 12.
		Size:  16,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create rounding parameter buffer.")
		data.release()
		return err
	}

	// If we have a raster background attribute, create texture.

	switch bg := e.get_attr("bg").(type) {
	case Raster:
		if data.tex, err = b.NewTexture("Div texture", bg.x_res, bg.y_res, bg.data); err != nil {
			panic(err)
		}
	}

	// If we have a WebGPU background attribute, get it.

	if bg := e.get_attr("bg.wgpu_tex_view"); bg != nil {
		// Take own reference to the view, as whoever passed it to us might release theirs while we still need it.

		view := wgpu.TextureViewFromRaw(bg.(unsafe.Pointer))
		view.AddRef()

		data.tex = &WgpuTexture{view: &view}
		data.tex.CreateSampler(b)
	}

	// Bind group shit.

	if data.tex == nil {
		if err = data.create_solid_bind_group(b); err != nil {
			data.release()
			return err
		}
	} else if e.do_frost() {
		if err = data.create_frost(b, w, h); err != nil {
			data.release()
			return err
		}

		if err = data.create_frost_bind_group(b); err != nil {
			data.release()
			return err
		}
	} else {
		if err = data.create_texture_bind_group(b, e); err != nil {
			data.release()
			return err
		}
	}

	e.backend_data = data
	return nil
}

func (e *Div) buffer_size() (uint32, uint32) {
	w, h := e.display_size()
	return uint32(math.Round(float64(w))), uint32(math.Round(float64(h)))
}

func (e *Div) size_changed() bool {
	data := e.backend_data.(WgpuBackendDivData)
	w, h := e.buffer_size()

	return data.w != w || data.h != h
}

func (e *Div) bg_tex_view_changed() bool {
	bg := e.get_attr("bg.wgpu_tex_view")

	if bg == nil {
		return false
	}

	data := e.backend_data.(WgpuBackendDivData)

	if data.tex == nil || data.tex.view == nil {
		return true
	}

	return data.tex.view.ToRaw() != bg.(unsafe.Pointer)
}
