// This Source Form is subject to the terms of the AQUA Software License, v. 1.0.
// Copyright (c) 2025 Aymeric Wibo

package main

/*
#cgo LDFLAGS: -laqua -lvdriver -lumber

#include "glue.h"

#include <aqua/vdriver.h>
*/
import "C"
import (
	"runtime/cgo"
	"unsafe"
)

type Backend interface {
	// Returns how much space an element will take up.
	// The backend will try to fit it within the maximum width and height supplied, but it may not be able to.
	// For example, the element in question could be text, in which case if it must wrap to fit within max_w, it might very well have to extend beyond max_h.
	calculate_size(elem IElem, max_w, max_h uint32) (w, h uint32)

	// Backend-specific attribute setting function.
	set_attr(elem *Elem, key string, val any)

	// Release the backend data of an element.
	// This is regenerate dthe next time the element is rendered.
	free_elem(elem IElem)
}

// Release the backend data of an element and all its children.
func (ui *Ui) free_elem_tree(elem IElem) {
	if div, ok := elem.(*Div); ok {
		for _, child := range div.children {
			ui.free_elem_tree(child)
		}
	}

	ui.backend.free_elem(elem)
}

type Ui struct {
	backend Backend
	root    Div

	// Set if anything which will affect the flow of the UI is changed (see Ui.invalidate_layout).
	// This will trigger a reflow upon the next render (see the Ui.reflow function).
	layout_dirty bool

	// Set if anything started this frame that needs at least another.
	needs_frame bool

	// Interrupts.

	has_ino bool
	ino     uint32

	// Set when the last render told the app it didn't need another frame.
	// The next change must then send an interrupt to get it rendering again.
	idle bool
}

// Signal that something changed which needs a new frame to be rendered.
// If the app may have stopped rendering, this sends it an interrupt.
func (ui *Ui) request_frame() {
	if !ui.idle || !ui.has_ino {
		return
	}

	ui.idle = false
	C.send_intr_needs_frame(C.uint32_t(ui.ino))
}

// Signal that something changed which affects the layout of the UI.
func (ui *Ui) invalidate_layout() {
	ui.layout_dirty = true
	ui.request_frame()
}

//export GoUiRegisterInterrupt
func GoUiRegisterInterrupt(ui_raw C.uintptr_t, ino C.uint32_t) {
	ui := cgo.Handle(ui_raw).Value().(*Ui)

	ui.has_ino = true
	ui.ino = uint32(ino)
}

//export GoUiCreate
func GoUiCreate() C.uintptr_t {
	ui := &Ui{}

	ui.root = *Div{}.construct(ui, nil, "root")

	handle := cgo.NewHandle(ui)
	return C.uintptr_t(handle)
}

//export GoUiDestroy
func GoUiDestroy(ui_raw C.uintptr_t) {
	handle := cgo.Handle(ui_raw)
	handle.Delete()
}

//export GoUiGetRoot
func GoUiGetRoot(ui_raw C.uintptr_t) C.uintptr_t {
	ui_handle := cgo.Handle(ui_raw)
	ui := ui_handle.Value().(*Ui)

	root_handle := cgo.NewHandle(&ui.root)
	return C.uintptr_t(root_handle)
}

// TODO A lot of the code in GoUiAddDiv and GoUiAddText can be factored out.

//export GoUiAddDiv
func GoUiAddDiv(
	parent_raw C.uintptr_t,
	semantics *C.char,
	semantics_len C.size_t,
) C.uintptr_t {
	parent := elem_from_raw(parent_raw).(*Div)
	ui := parent.ui

	if parent.kind != ElemKindDiv {
		panic("GoUiAddDiv: parent is not a div")
	}

	elem := Div{}.construct(ui, parent, C.GoString(semantics))

	parent.children = append(parent.children, elem)
	ui.invalidate_layout()

	handle := cgo.NewHandle(elem)
	return C.uintptr_t(handle)
}

//export GoUiAddText
func GoUiAddText(
	parent_raw C.uintptr_t,
	semantics *C.char,
	semantics_len C.size_t,
	text *C.char,
	text_len C.size_t,
) C.uintptr_t {
	parent := elem_from_raw(parent_raw).(*Div)
	ui := parent.ui

	if parent.kind != ElemKindDiv {
		panic("GoUiAddText: parent is not a div")
	}

	elem := Text{}.construct(ui, parent, C.GoString(text), C.GoString(semantics))

	parent.children = append(parent.children, elem)
	ui.invalidate_layout()

	handle := cgo.NewHandle(elem)
	return C.uintptr_t(handle)
}

//export GoUiRemElem
func GoUiRemElem(elem_raw C.uintptr_t) {
	elem := elem_from_raw(elem_raw).(IElem)
	ui := elem.ElemBase().ui
	parent := elem.ElemBase().parent

	if parent.ElemBase().kind != ElemKindDiv {
		panic("GoUiRemElem: parent is not a div")
	}

	div := parent.(*Div)

	for i, child := range div.children {
		if child == elem {
			div.children = append(div.children[:i], div.children[i+1:]...)
			ui.free_elem_tree(elem)
			ui.invalidate_layout()
			return
		}
	}

	panic("GoUiRemElem: element not in parent's children")
}

//export GoUiMoveElem
func GoUiMoveElem(elem_raw C.uintptr_t, new_parent_raw C.uintptr_t, beginning C.bool) {
	elem := elem_from_raw(elem_raw).(IElem)

	// First, we remove the element from the previous parent.

	parent := elem.ElemBase().parent

	if parent.ElemBase().kind != ElemKindDiv {
		panic("GoUiMoveElem: previous parent is not a div")
	}

	div := parent.(*Div)

	for i, child := range div.children {
		if child == elem {
			div.children = append(div.children[:i], div.children[i+1:]...)
			break
		}
	}

	// Then, we add the element to the beginning or end of the new parent.

	var new_parent IElem

	if new_parent_raw == 0 {
		new_parent = elem.ElemBase().parent
	} else {
		new_parent = elem_from_raw(new_parent_raw).(IElem)
	}

	if new_parent.ElemBase().kind != ElemKindDiv {
		panic("GoUiMoveElem: new parent is not a div")
	}

	div = new_parent.(*Div)
	elem.ElemBase().parent = new_parent

	if beginning {
		div.children = append([]IElem{elem}, div.children...)
	} else {
		div.children = append(div.children, elem)
	}

	elem.ElemBase().ui.invalidate_layout()
}

// TODO We should return true if attribute actually exists.
// TODO Maybe we should just rely on CALL_RET_FAIL or whatever instead.

//export GoUiSetAttrStr
func GoUiSetAttrStr(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	val_raw *C.char,
	val_len C.size_t,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), C.GoString(val_raw))
	return false
}

//export GoUiSetAttrBool
func GoUiSetAttrBool(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	val C.bool,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), bool(val))
	return false
}

//export GoUiSetAttrU32
func GoUiSetAttrU32(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	val C.uint32_t,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), uint32(val))
	return false
}

//export GoUiSetAttrF32
func GoUiSetAttrF32(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	val C.float,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), float32(val))
	return false
}

//export GoUiSetAttrOpaquePtr
func GoUiSetAttrOpaquePtr(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	val unsafe.Pointer,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), val)
	return false
}

//export GoUiSetAttrDim
func GoUiSetAttrDim(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	units C.uint32_t,
	val C.float,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	elem.set_attr(C.GoString(key_raw), Dimension{
		units: DimensionUnits(units),
		val:   float32(val),
	})
	return false
}

//export GoUiSetAttrRaster
func GoUiSetAttrRaster(
	elem_raw C.uintptr_t,
	key_raw *C.char,
	key_len C.size_t,
	x_res C.uint32_t,
	y_res C.uint32_t,
	data unsafe.Pointer,
) bool {
	elem := elem_from_raw(elem_raw).(IElem).ElemBase()
	size := x_res * y_res * 4

	elem.set_attr(C.GoString(key_raw), Raster{
		x_res: uint32(x_res),
		y_res: uint32(y_res),
		data:  unsafe.Slice((*byte)(data), size),
	})
	return false
}

func main() {}
