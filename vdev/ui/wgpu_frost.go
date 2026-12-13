// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2026 Aymeric Wibo

// Thanks to https://blog.frost.kiwi/dual-kawase/#dual-kawase-blur!

package main

import (
	_ "embed"
	"slices"

	wgpu "github.com/inobulles/aqua/external/go-webgpu"
)

const WGPU_FROST_DOWNSAMPLE_STEPS = 3
const WGPU_FROST_SAMPLE_OFF = 5

var WGPU_FROST_DOWNSAMPLE_FACTORS = [WGPU_FROST_DOWNSAMPLE_STEPS]uint32{4, 3, 2}

type WgpuBackendFrost struct {
	kawase_down_pipeline *Pipeline
	kawase_up_pipeline   *Pipeline
	blit_pipeline        *Pipeline
}

type WgpuBackendDivDataFrost struct {
	render_bufs [WGPU_FROST_DOWNSAMPLE_STEPS]*WgpuTexture
	last        *WgpuTexture // Reference to one of the textures in 'render_bufs'.

	frost_param_bufs      [WGPU_FROST_DOWNSAMPLE_STEPS]*wgpu.Buffer
	final_frost_param_buf *wgpu.Buffer // Reference to one of the buffers in 'frost_param_bufs'.
	res_x, res_y          [WGPU_FROST_DOWNSAMPLE_STEPS]uint32
}

//go:embed shaders/kawase.wgsl
var kawase_shader_src string

//go:embed shaders/blit.wgsl
var blit_shader_src string

func (b *WgpuBackend) create_frost_pipelines() error {
	f := &b.frost
	var err error

	// XXX There are a lot of things that can be shared between these pipelines, notably the bind group layout, the pipeline layout, and the shader module itself.
	// But for now this is perfectly fine.

	bind_group_layout := []wgpu.BindGroupLayoutEntry{
		{ // Background texture.
			Binding:    0,
			Visibility: wgpu.ShaderStageFragment,
			Texture: wgpu.TextureBindingLayout{
				Multisampled:  false,
				ViewDimension: wgpu.TextureViewDimension2D,
				SampleType:    wgpu.TextureSampleTypeFloat,
			},
		},
		{ // Background texture sampler.
			Binding:    1,
			Visibility: wgpu.ShaderStageFragment,
			Sampler: wgpu.SamplerBindingLayout{
				Type: wgpu.SamplerBindingTypeFiltering,
			},
		},
		{ // Background sampling position and size (crop).
			Binding:    2,
			Visibility: wgpu.ShaderStageFragment,
			Buffer: wgpu.BufferBindingLayout{
				Type: wgpu.BufferBindingTypeUniform,
			},
		},
	}

	// Create dual Kawase downsampling pipeline.

	if f.kawase_down_pipeline, err = b.NewPipeline("Frost (dual Kawase downsampling)", kawase_shader_src, "frag_down_main",
		bind_group_layout, &wgpu.BlendStatePremultipliedAlphaBlending); err != nil {
		return err
	}

	// Create dual Kawase upsampling pipeline.

	if f.kawase_up_pipeline, err = b.NewPipeline("Frost (dual Kawase upsampling)", kawase_shader_src, "frag_up_main",
		bind_group_layout, &wgpu.BlendStatePremultipliedAlphaBlending); err != nil {
		return err
	}

	// Create blit pipeline.
	// This is used to copy the previous render buffer to the swapchain texture, which can't be a CopyTextureToTexture destination.

	blit_bind_group_layout := []wgpu.BindGroupLayoutEntry{
		{ // Source texture.
			Binding:    0,
			Visibility: wgpu.ShaderStageFragment,
			Texture: wgpu.TextureBindingLayout{
				Multisampled:  false,
				ViewDimension: wgpu.TextureViewDimension2D,
				SampleType:    wgpu.TextureSampleTypeFloat,
			},
		},
		{ // Source texture sampler.
			Binding:    1,
			Visibility: wgpu.ShaderStageFragment,
			Sampler: wgpu.SamplerBindingLayout{
				Type: wgpu.SamplerBindingTypeFiltering,
			},
		},
	}

	if f.blit_pipeline, err = b.NewPipeline("Frost (blit)", blit_shader_src, "frag_main",
		blit_bind_group_layout, nil); err != nil {
		return err
	}

	return nil
}

func (f *WgpuBackendDivDataFrost) Release() {
	for _, r := range f.render_bufs {
		r.Release()
	}

	for _, b := range f.frost_param_bufs {
		if b != nil {
			b.Release()
		}
	}
}

func (d *WgpuBackendDivData) create_frost(b *WgpuBackend, w, h uint32) error {
	f := WgpuBackendDivDataFrost{}
	var err error

	// Prepare render buffers.

	cur_w, cur_h := w, h

	for i := range WGPU_FROST_DOWNSAMPLE_STEPS { // XXX This number looks good for the radius we want, but this will have to be configurable in the future.
		cur_w /= WGPU_FROST_DOWNSAMPLE_FACTORS[i]
		cur_h /= WGPU_FROST_DOWNSAMPLE_FACTORS[i]

		if cur_w < 1 {
			cur_w = 1
		}
		if cur_h < 1 {
			cur_h = 1
		}

		f.res_x[i], f.res_y[i] = cur_w, cur_h

		if f.render_bufs[i], err = b.NewRenderBuf("Frost", cur_w, cur_h, b.format); err != nil {
			f.Release()
			return err
		}

		if f.frost_param_bufs[i], err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
			// Note that the size of the FrostParams struct is 32 bytes because of padding, not 28.
			Size:  32,
			Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
		}); err != nil {
			println("Can't create frost params vector buffer.", err)
			f.Release()
			return err
		}
	}

	// Create final frost parameter buffer.
	// This will be used by the final stage of the frost shader when doing the last Kawase upsampling step.

	if f.final_frost_param_buf, err = b.dev.CreateBuffer(&wgpu.BufferDescriptor{
		// Note that the size of the FrostParams struct is 32 bytes because of padding, not 28.
		Size:  32,
		Usage: wgpu.BufferUsageUniform | wgpu.BufferUsageCopyDst,
	}); err != nil {
		println("Can't create final frost params vector buffer.", err)
		f.Release()
		return err
	}

	res_x, res_y := float32(f.res_x[0]), float32(f.res_y[0])
	frost_params := [7]float32{0, 0, 0, 0, res_x, res_y, WGPU_FROST_SAMPLE_OFF}

	b.queue.WriteBuffer(f.final_frost_param_buf, 0, wgpu.ToBytes(frost_params[:]))

	// XXX Set last to something as a hack, but ideally we should've rendered the frost before even tried to access it (in WgpuBackendDivData.create_from_bind_group()).

	f.last = f.render_bufs[1]
	d.frost = &f

	return nil
}

// Find the last frost div to be rendered.
// This is needed so we ping-pong to the final output render buffer instead of one of the intermediate render buffers once the last frost element is encountered.
func (b *WgpuBackend) find_last_frost(d *Div) *Div {
	// Check if any of our children (which are gonna be in front of us so last to be rendered) are frosted.
	// This is a DFS that goes front to back.

	for _, child := range slices.Backward(d.children) {
		if child.ElemBase().kind == ElemKindDiv {
			frost := b.find_last_frost(child.(*Div))

			if frost != nil {
				return frost
			}
		}
	}

	// See if we are frosted ourselves.

	if d.frost_visible() {
		return d
	}

	// Otherwise, we have nothing to do with frost.

	return nil
}

func (b *WgpuBackend) encounter_frost(d *Div) {
	f := b.frost

	// We've encountered frost, end the current render pass.

	b.render_pass.End()
	b.render_pass.Release()

	// Then, swap the current and previous render buffers.

	tmp := b.render_buf
	b.render_buf = b.prev_render_buf
	b.prev_render_buf = tmp

	// Then, copy over the contents of the previous render buffer into the new one.
	// For intermediate flips, CopyTextureToTexture is a plain GPU DMA copy with no shader overhead, which I *think* would be quicker, but I have not benchmarked this.
	// For the last flip, the destination is the swapchain texture which doesn't always support TextureUsageCopyDst, so we use a fullscreen quad blit render pass instead.

	if d != b.last_frost {
		b.cmd_enc.CopyTextureToTexture(b.prev_render_buf.tex.AsImageCopy(), b.render_buf.tex.AsImageCopy(), &wgpu.Extent3D{
			Width:              b.x_res,
			Height:             b.y_res,
			DepthOrArrayLayers: 1,
		})
	} else {
		blit_pass := b.cmd_enc.BeginRenderPass(&wgpu.RenderPassDescriptor{
			Label: "Frost blit to swapchain render pass",
			ColorAttachments: []wgpu.RenderPassColorAttachment{
				{
					View:    b.swapchain_view,
					LoadOp:  wgpu.LoadOpClear,
					StoreOp: wgpu.StoreOpStore,
				},
			},
		})

		blit_bind_group, err := b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
			Layout: b.frost.blit_pipeline.bind_group_layout,
			Entries: []wgpu.BindGroupEntry{
				{
					Binding:     0,
					TextureView: b.prev_render_buf.view,
				},
				{
					Binding: 1,
					Sampler: b.prev_render_buf.sampler,
				},
			},
		})
		if err != nil {
			println(err)
		}

		b.frost.blit_pipeline.Set(blit_pass, blit_bind_group)
		blit_pass.Draw(6, 1, 0, 0)
		blit_pass.End()
		blit_pass.Release()
		blit_bind_group.Release()
	}

	// Now, we move on to rendering the frost.
	// The first downsample buffer samples straight from prev_render_buf.

	data := d.backend_data.(WgpuBackendDivData)

	r := b.cmd_enc.BeginRenderPass(&wgpu.RenderPassDescriptor{
		Label: "First frost Kawase downsample render pass",
		ColorAttachments: []wgpu.RenderPassColorAttachment{
			{
				View:    data.frost.render_bufs[0].view,
				LoadOp:  wgpu.LoadOpClear,
				StoreOp: wgpu.StoreOpStore,
			},
		},
	})

	bind_group, err := b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
		Layout: f.kawase_down_pipeline.bind_group_layout,
		Entries: []wgpu.BindGroupEntry{
			{
				Binding:     0,
				TextureView: b.prev_render_buf.view,
			},
			{
				Binding: 1,
				Sampler: b.prev_render_buf.sampler,
			},
			{
				Binding: 2,
				Buffer:  data.frost.frost_param_bufs[0],
				Size:    wgpu.WholeSize,
			},
		},
	})
	if err != nil {
		println(err)
	}

	frost_params := [7]float32{
		1. / float32(b.x_res) * float32(d.display_x.pos),
		1. / float32(b.y_res) * float32(d.display_y.pos),
		float32(WGPU_FROST_DOWNSAMPLE_FACTORS[0]) / float32(b.x_res), float32(WGPU_FROST_DOWNSAMPLE_FACTORS[0]) / float32(b.y_res),
		float32(b.x_res), float32(b.y_res),
		WGPU_FROST_SAMPLE_OFF,
	}

	b.queue.WriteBuffer(data.frost.frost_param_bufs[0], 0, wgpu.ToBytes(frost_params[:]))
	b.frost.kawase_down_pipeline.Set(r, bind_group)
	r.Draw(6, 1, 0, 0)

	r.End()
	r.Release()
	bind_group.Release()

	// Then, the next ones.

	for i := 1; i < WGPU_FROST_DOWNSAMPLE_STEPS; i++ {
		r = b.cmd_enc.BeginRenderPass(&wgpu.RenderPassDescriptor{
			Label: "Intermediate frost Kawase downsample render pass",
			ColorAttachments: []wgpu.RenderPassColorAttachment{
				{
					View:    data.frost.render_bufs[i].view,
					LoadOp:  wgpu.LoadOpClear,
					StoreOp: wgpu.StoreOpStore,
				},
			},
		})

		bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
			Layout: f.kawase_down_pipeline.bind_group_layout,
			Entries: []wgpu.BindGroupEntry{
				{
					Binding:     0,
					TextureView: data.frost.render_bufs[i-1].view,
				},
				{
					Binding: 1,
					Sampler: data.frost.render_bufs[i-1].sampler,
				},
				{
					Binding: 2,
					Buffer:  data.frost.frost_param_bufs[i],
					Size:    wgpu.WholeSize,
				},
			},
		})
		if err != nil {
			println(err)
		}

		res_x, res_y := float32(data.frost.res_x[i]), float32(data.frost.res_y[i])
		frost_params = [7]float32{0, 0, 1. / res_x, 1. / res_y, res_x, res_y, WGPU_FROST_SAMPLE_OFF}

		b.queue.WriteBuffer(data.frost.frost_param_bufs[i], 0, wgpu.ToBytes(frost_params[:]))
		b.frost.kawase_down_pipeline.Set(r, bind_group)
		r.Draw(6, 1, 0, 0)

		r.End()
		r.Release()
		bind_group.Release()
	}

	// Now we move on to the upsample chain.
	// We want to leave one step left to upsample, which is why we stop at i == 1.
	// This is so that our final frost shader pass can also do the last Kawase upsampling step.

	for i := WGPU_FROST_DOWNSAMPLE_STEPS - 2; i >= 1; i-- {
		r = b.cmd_enc.BeginRenderPass(&wgpu.RenderPassDescriptor{
			Label: "Intermediate frost Kawase upsample render pass",
			ColorAttachments: []wgpu.RenderPassColorAttachment{
				{
					View:    data.frost.render_bufs[i].view,
					LoadOp:  wgpu.LoadOpClear,
					StoreOp: wgpu.StoreOpStore,
				},
			},
		})

		bind_group, err = b.dev.CreateBindGroup(&wgpu.BindGroupDescriptor{
			Layout: f.kawase_up_pipeline.bind_group_layout,
			Entries: []wgpu.BindGroupEntry{
				{
					Binding:     0,
					TextureView: data.frost.render_bufs[i+1].view,
				},
				{
					Binding: 1,
					Sampler: data.frost.render_bufs[i+1].sampler,
				},
				{
					Binding: 2,
					Buffer:  data.frost.frost_param_bufs[i],
					Size:    wgpu.WholeSize,
				},
			},
		})
		if err != nil {
			println(err)
		}

		res_x, res_y := float32(data.frost.res_x[i]), float32(data.frost.res_y[i])
		frost_params = [7]float32{0, 0, 1. / res_x, 1. / res_y, res_x, res_y, WGPU_FROST_SAMPLE_OFF}

		b.queue.WriteBuffer(data.frost.frost_param_bufs[i], 0, wgpu.ToBytes(frost_params[:]))
		b.frost.kawase_up_pipeline.Set(r, bind_group)
		r.Draw(6, 1, 0, 0)

		r.End()
		r.Release()
		bind_group.Release()
	}

	// Finally, now that our frost is ready, start a new render pass with our new render buffer for the rest of UI rendering.
	// If we're rendering the last frost element, render straight to the swapchain texture.

	next_view := b.render_buf.view
	if d == b.last_frost {
		next_view = b.swapchain_view
	}

	b.render_pass = b.cmd_enc.BeginRenderPass(&wgpu.RenderPassDescriptor{
		Label: "Intermediate render pass",
		ColorAttachments: []wgpu.RenderPassColorAttachment{
			{
				View:    next_view,
				LoadOp:  wgpu.LoadOpLoad,
				StoreOp: wgpu.StoreOpStore,
			},
		},
	})
}
