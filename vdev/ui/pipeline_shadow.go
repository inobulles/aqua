// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2026 Aymeric Wibo

package main

import wgpu "github.com/inobulles/aqua/external/go-webgpu"

type ShadowPipeline struct {
	Pipeline
}

func (b *WgpuBackend) NewShadowPipeline() (*ShadowPipeline, error) {
	pipeline, err := b.NewPipeline("Shadow", elem_shader_src, "frag_shadow_main",
		[]wgpu.BindGroupLayoutEntry{
			{ // Model-view-projection matrix.
				Binding:    0,
				Visibility: wgpu.ShaderStageVertex,
				Buffer: wgpu.BufferBindingLayout{
					Type: wgpu.BufferBindingTypeUniform,
				},
			},
			{ // Shadow parameters.
				Binding:    8,
				Visibility: wgpu.ShaderStageFragment,
				Buffer: wgpu.BufferBindingLayout{
					Type: wgpu.BufferBindingTypeUniform,
				},
			},
		},
		&wgpu.BlendStatePremultipliedAlphaBlending,
	)

	if err != nil {
		return nil, err
	}

	return &ShadowPipeline{
		Pipeline: *pipeline,
	}, nil
}

func (pipeline *ShadowPipeline) Release() {
	pipeline.Pipeline.Release()
}
