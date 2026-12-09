// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

package main

import "math"

func mul_mat(a [4][4]float32, b [4][4]float32) [4][4]float32 {
	var res [4][4]float32

	for i := range 4 {
		for j := range 4 {
			res[i][j] = 0

			for k := range 4 {
				res[i][j] += a[k][j] * b[i][k]
			}
		}
	}

	return res
}

// Whether the unit quad is entirely outside of clip space once transformed by m.

func quad_offscreen(m [4][4]float32) bool {
	left, right, below, above := true, true, true, true

	for _, c := range [4][2]float32{{-.5, -.5}, {.5, -.5}, {-.5, .5}, {.5, .5}} {
		x := m[0][0]*c[0] + m[1][0]*c[1] + m[3][0]
		y := m[0][1]*c[0] + m[1][1]*c[1] + m[3][1]

		left = left && x < -1
		right = right && x > 1
		below = below && y < -1
		above = above && y > 1
	}

	return left || right || below || above
}

func identity_mat() [4][4]float32 {
	return [4][4]float32{
		{1, 0, 0, 0},
		{0, 1, 0, 0},
		{0, 0, 1, 0},
		{0, 0, 0, 1},
	}
}

func translate_mat(x, y float32) [4][4]float32 {
	return [4][4]float32{
		{1, 0, 0, 0},
		{0, 1, 0, 0},
		{0, 0, 1, 0},
		{x, y, 0, 1},
	}
}

func rot_mat(angle float32) [4][4]float32 {
	c := float32(math.Cos(float64(angle)))
	s := float32(math.Sin(float64(angle)))

	return [4][4]float32{
		{c, s, 0, 0},
		{-s, c, 0, 0},
		{0, 0, 1, 0},
		{0, 0, 0, 1},
	}
}

func scale_mat(scale float32) [4][4]float32 {
	return [4][4]float32{
		{scale, 0, 0, 0},
		{0, scale, 0, 0},
		{0, 0, 1, 0},
		{0, 0, 0, 1},
	}
}

func scale_xy_mat(x, y float32) [4][4]float32 {
	return [4][4]float32{
		{x, 0, 0, 0},
		{0, y, 0, 0},
		{0, 0, 1, 0},
		{0, 0, 0, 1},
	}
}
