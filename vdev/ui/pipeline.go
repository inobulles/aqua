// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

package main

import (
	_ "embed"
	"fmt"

	wgpu "github.com/inobulles/aqua/external/go-webgpu"
)

//go:embed shaders/elem.wgsl
var elem_shader_src string

// TODO Should really make this an interface to make my life easier.

type Pipeline struct {
	shader            *wgpu.ShaderModule
	bind_group_layout *wgpu.BindGroupLayout
	pipeline_layout   *wgpu.PipelineLayout
	pipeline          *wgpu.RenderPipeline
}

func (b *WgpuBackend) NewPipeline(
	label string,
	src string,
	frag_entry string,
	bind_group_layout_entries []wgpu.BindGroupLayoutEntry,
	blend *wgpu.BlendState,
) (*Pipeline, error) {
	pipeline := &Pipeline{}
	var err error

	if pipeline.shader, err = b.dev.CreateShaderModule(&wgpu.ShaderModuleDescriptor{
		Label: fmt.Sprintf("Shader module (%s)", label),
		WGSLSource: &wgpu.ShaderSourceWGSL{
			Code: src,
		},
	}); err != nil {
		fmt.Println(err)
		return nil, err
	}

	if pipeline.bind_group_layout, err = b.dev.CreateBindGroupLayout(&wgpu.BindGroupLayoutDescriptor{
		Label:   fmt.Sprintf("Bind group layout (%s)", label),
		Entries: bind_group_layout_entries,
	}); err != nil {
		fmt.Println(err)
		pipeline.shader.Release()
		return nil, err
	}

	if pipeline.pipeline_layout, err = b.dev.CreatePipelineLayout(&wgpu.PipelineLayoutDescriptor{
		Label: fmt.Sprintf("Pipeline layout (%s)", label),
		BindGroupLayouts: []*wgpu.BindGroupLayout{
			pipeline.bind_group_layout,
		},
	}); err != nil {
		fmt.Println(err)
		pipeline.shader.Release()
		pipeline.bind_group_layout.Release()
		return nil, err
	}

	if pipeline.pipeline, err = b.dev.CreateRenderPipeline(&wgpu.RenderPipelineDescriptor{
		Label:  fmt.Sprintf("Render pipeline (%s)", label),
		Layout: pipeline.pipeline_layout,
		Primitive: wgpu.PrimitiveState{
			Topology:         wgpu.PrimitiveTopologyTriangleList,
			StripIndexFormat: wgpu.IndexFormatUndefined, // Because we're using triangle list topology instead of strip.
			FrontFace:        wgpu.FrontFaceCCW,
			CullMode:         wgpu.CullModeNone,
		},
		Vertex: wgpu.VertexState{
			Module:     pipeline.shader,
			EntryPoint: "vert_main",
		},
		Fragment: &wgpu.FragmentState{
			Module:     pipeline.shader,
			EntryPoint: frag_entry,
			Targets: []wgpu.ColorTargetState{
				{
					Format:    b.format,
					Blend:     blend,
					WriteMask: wgpu.ColorWriteMaskAll,
				},
			},
		},
		Multisample: wgpu.MultisampleState{
			// TODO Once we get around to multisampling, I'm gonna wanna render to a texture and then blit that texture to the screen.
			// See this example: https://github.com/samdauwe/webgpu-native-examples/blob/master/src/examples/msaa_line.c
			Count:                  1,
			Mask:                   0xFFFFFFFF,
			AlphaToCoverageEnabled: false,
		},
	}); err != nil {
		fmt.Println(err)
		pipeline.shader.Release()
		pipeline.bind_group_layout.Release()
		pipeline.pipeline_layout.Release()
		return nil, err
	}

	return pipeline, nil
}

func (pipeline *Pipeline) Set(render_pass *wgpu.RenderPassEncoder, bind_group *wgpu.BindGroup) {
	render_pass.SetPipeline(pipeline.pipeline)
	render_pass.SetBindGroup(0, bind_group, nil)
}

func (pipeline *Pipeline) Release() {
	pipeline.shader.Release()
	pipeline.bind_group_layout.Release()
	pipeline.pipeline_layout.Release()
	pipeline.pipeline.Release()
}
