// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025-2026 Aymeric Wibo

package main

/*
#include <stdint.h>
*/
import "C"
import (
	"fmt"
	"os"
	"runtime/cgo"
	"slices"
	"unsafe"
)

type ElemKind int

const (
	ElemKindDiv ElemKind = iota
	ElemKindText
)

type IElem interface {
	// Recalculate the size and position of the element.
	// If this element is a div, it will recursively do this for all its children too.
	// The element will not exceed the dimensions given by the max_w and max_h arguments.
	reflow(max_w, max_h uint32)

	// Get base element struct.
	ElemBase() *Elem
}

type AbsPos struct {
	// The absolute position in relation to the parent element.

	x, y Dimension

	// As a fraction of the element's width/height, where the anchor is, from top to bottom and left to right.
	// E.g.:
	// - If anchor_x=0, the anchor will be all the way to the left.
	// - If anchor_y=1, the anchor will be all the way at the bottom.
	// - If anchor_x=0, the anchor will be in the middle of the X axis.

	anchor_x, anchor_y float32
}

type Elem struct {
	kind         ElemKind // TODO Necessary?
	semantic_str string

	ui     *Ui
	parent IElem

	// Attributes are for all optional attributes.
	// Obligatory attributes are all fields of their relevant structs instead.
	// TODO Should we even do this? Or just have everything as fields?

	attrs map[string]any

	mt, mb, ml, mr Dimension // Margin.

	// Position & size of the element after reflowing, in screen pixels.
	// This is relative to the parent.

	flow_x, flow_y int32
	flow_w, flow_h uint32

	// Position & size the element is displayed at.
	// This is used for animation.
	// Record if this is the first presentation as we have nowhere to animate it from.

	display_x, display_y Anim
	display_w, display_h Anim
	first_presentation   bool

	display_rect_anim bool

	// Absolute positioning.

	is_abs bool
	abs    AbsPos

	// Transformation.

	scale Anim
	rot   Anim

	// Corner radius, in pixels.
	corner_radius Anim

	// Background colour (RGBA), drawn over frost if enabled.
	bg_colour [4]Anim

	// Opacity of the drop shadow behind the div, from 0 (no shadow) to 1.
	shadow Anim

	backend_data any
}

type OverflowKind int

const (
	// Allow the children elements to overflow and clip the excess.
	OverflowKindClip OverflowKind = iota
	// Allow the children elements to overflow and scroll.
	OverflowKindScroll
)

type Align int

const (
	// Align the element to the "beginning" of the parent on the axis it applies to.
	// On the X axis, we consider the "beginning" to be the left.
	// On the Y axis, we consider the "beginning" to be the top.
	AlignBegin Align = iota

	// Align the element to the centre of the parent on the axis it applies to.
	AlignCentre

	// Align the element to the "end" of the parent on the axis it applies to.
	// On the X axis, we consider the "end" to be the right.
	// On the Y axis, we consider the "end" to be the bottom.
	AlignEnd
)

type Axis int

const (
	// The horizontal axis.
	AxisX Axis = iota
	// The vertical axis.
	AxisY
)

type Div struct {
	Elem
	children []IElem

	pt, pb, pl, pr         Dimension // Padding.
	max_w, max_h           Dimension // Maximum width and height.
	overflow_x, overflow_y OverflowKind

	// Layout fields.

	flow_direction                   Axis
	flow_wrap                        bool
	gap_x, gap_y                     Dimension // Spacing between elements.
	content_align_x, content_align_y Align
}

const DEFAULT_CORNER_RADIUS = 20 // pixels

// In the order of Elem.bg_colour (so we can index it).
var BG_COLOUR_ATTRIBS = [4]string{"bg.r", "bg.g", "bg.b", "bg.a"}

func construct_elem(kind ElemKind, ui *Ui, parent IElem, semantic_str string) Elem {
	return Elem{
		kind:         kind,
		ui:           ui,
		parent:       parent,
		semantic_str: semantic_str,
		attrs:        make(map[string]any),
		is_abs:       false,
		abs: AbsPos{
			x:        Dimension{}.mid(),
			y:        Dimension{}.mid(),
			anchor_x: .5,
			anchor_y: .5,
		},
		scale:         new_anim(1, AnimCurveElastic),
		rot:           new_anim(0, AnimCurveElastic),
		corner_radius: new_anim(DEFAULT_CORNER_RADIUS, AnimCurveElastic),
		display_x:     new_anim(0, AnimCurveElastic),
		display_y:     new_anim(0, AnimCurveElastic),
		display_w:     new_anim(0, AnimCurveElastic),
		display_h:     new_anim(0, AnimCurveElastic),

		bg_colour: [4]Anim{
			new_anim(0, AnimCurveElastic),
			new_anim(0, AnimCurveElastic),
			new_anim(0, AnimCurveElastic),
			new_anim(0, AnimCurveElastic),
		},

		shadow: new_anim(0, AnimCurveElastic),

		display_rect_anim: true,
	}
}

func (d Div) construct(ui *Ui, parent IElem, semantic string) *Div {
	return &Div{
		Elem: construct_elem(ElemKindDiv, ui, parent, semantic),

		pt: Dimension{}.pixels(10),
		pb: Dimension{}.pixels(10),
		pl: Dimension{}.pixels(20),
		pr: Dimension{}.pixels(20),

		// Take up full width and height of the parent by default.
		// TODO We need to see how the shrinking works, but we'll probably want to do something like the min width always being full, but the height being as small as the children (with a max width of the height so overflow is scrolled, on the root div at least).

		max_w: Dimension{}.full(),
		max_h: Dimension{}.full(),

		// Clip X axis overflow by default, but allow scrolling on the Y axis.

		overflow_x: OverflowKindClip,
		overflow_y: OverflowKindScroll,

		// Page-style flow by default.
		// Content starts at the top left and flows downwards.
		// We don't want to wrap by default because that would mean starting a new column up top once we reach the bottom.

		gap_x: Dimension{}.pixels(10),
		gap_y: Dimension{}.pixels(10),

		flow_direction:  AxisY,
		flow_wrap:       false,
		content_align_x: AlignBegin,
		content_align_y: AlignBegin,
	}
}

type TextSemantic int

const (
	TextSemanticTitle TextSemantic = iota
	TextSemanticParagraph
)

type Text struct {
	Elem
	text     string
	semantic TextSemantic
}

func (t Text) construct(ui *Ui, parent IElem, text string, semantic_str string) *Text {
	var semantic TextSemantic

	switch semantic_str {
	case "text.title":
		semantic = TextSemanticTitle
	case "text.paragraph":
		semantic = TextSemanticParagraph
	default:
		fmt.Fprintf(os.Stderr, "Unknown text semantic '%s'. Defaulting to 'text.paragraph'.\n", semantic_str)
		semantic = TextSemanticParagraph
	}

	return &Text{
		Elem:     construct_elem(ElemKindText, ui, parent, semantic_str),
		text:     text,
		semantic: semantic,
	}
}

func (e *Elem) set_attr(key string, val any) {
	ui := e.ui
	ui.request_frame()

	if ui.backend != nil { // TODO Why is it possible for ui.backend == nil here?
		ui.backend.set_attr(e, key, val)
	}

	if ptr, ok := val.(unsafe.Pointer); ok && ptr == nil {
		e.rem_attr(key)
		return
	}

	if e.scale.process_attrs("scale", key, val) {
		return
	}

	if e.rot.process_attrs("rot", key, val) {
		return
	}

	if e.corner_radius.process_attrs("corner_radius", key, val) {
		return
	}

	for i, channel := range BG_COLOUR_ATTRIBS {
		if e.bg_colour[i].process_attrs(channel, key, val) {
			return
		}
	}

	if e.shadow.process_attrs("shadow", key, val) {
		return
	}

	if e.process_display_rect_attrs(key, val) {
		return
	}

	switch key {
	case "abs":
		e.is_abs = val.(bool)
	case "abs.x":
		e.abs.x = val.(Dimension)
	case "abs.y":
		e.abs.y = val.(Dimension)
	case "abs.anchor_x":
		e.abs.anchor_x = val.(float32)
	case "abs.anchor_y":
		e.abs.anchor_y = val.(float32)
	case "min_w", "min_h":
		if prev, ok := e.attrs[key]; !ok || prev != val {
			ui.invalidate_layout()
		}

		e.attrs[key] = val
	default:
		e.attrs[key] = val
	}
}

func (e *Elem) rem_attr(key string) {
	delete(e.attrs, key)
}

func (e *Elem) get_attr(key string) any {
	switch key {
	case "scale":
		return float32(e.scale.pos)
	case "rot":
		return float32(e.rot.pos)
	case "corner_radius":
		return float32(e.corner_radius.pos)
	case "shadow":
		return min(max(float32(e.shadow.pos), 0), 1)
	}

	if i := slices.Index(BG_COLOUR_ATTRIBS[:], key); i >= 0 {
		return min(max(float32(e.bg_colour[i].pos), 0), 1)
	}

	if v, ok := e.attrs[key]; ok {
		return v
	}

	return nil
}

func (d *Div) is_opaque() bool {
	opaque, _ := d.get_attr("bg.opaque").(bool)
	return opaque
}

func (d *Div) do_frost() bool {
	frost_attr := d.get_attr("frost")

	if frost_attr == nil || !frost_attr.(bool) {
		return false
	}

	if d.is_opaque() {
		return false
	}

	// Frost is only applied behind a textured background.
	// This must match what the backend does, otherwise it will wait for a frost element which never gets rendered as such.
	// TODO I want this to be able to be applied to any background again, as before.

	_, has_raster := d.get_attr("bg").(Raster)
	return has_raster || d.get_attr("bg.wgpu_tex_view") != nil
}

func (d *Div) frost_visible() bool {
	if !d.do_frost() {
		return false
	}

	return d.bg_colour[3].pos < 1-.5/255
}

func (d *Div) has_shadow() bool {
	return d.shadow.pos > .5/255
}

func elem_from_raw(raw C.uintptr_t) any {
	handle := cgo.Handle(raw)
	return handle.Value()
}

func (e *Elem) dimension_to_px_x(d Dimension) int32 {
	switch d.units {
	case DimensionUnitsZero:
		return 0
	case DimensionUnitsPixels:
		return int32(d.val)
	case DimensionUnitsParentFraction:
		if e.parent == nil {
			return int32(float32(e.ui.root.flow_w) * d.val)
		}

		return int32(float32(e.parent.ElemBase().flow_w) * d.val)
	}

	panic("Unknown dimension kind.")
}

func (e *Elem) dimension_to_px_y(d Dimension) int32 {
	switch d.units {
	case DimensionUnitsZero:
		return 0
	case DimensionUnitsPixels:
		return int32(d.val)
	case DimensionUnitsParentFraction:
		if e.parent == nil {
			return int32(float32(e.ui.root.flow_h) * d.val)
		}

		return int32(float32(e.parent.ElemBase().flow_h) * d.val)
	}

	panic("Unknown dimension kind.")
}

func (d *Div) ElemBase() *Elem  { return &d.Elem }
func (t *Text) ElemBase() *Elem { return &t.Elem }
