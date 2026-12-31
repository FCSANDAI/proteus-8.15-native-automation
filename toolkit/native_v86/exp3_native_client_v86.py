#!/usr/bin/env python3
"""Host-side driver for the experimental in-process PDS native controller.

This tool only talks to a PDS.EXE process which the caller already launched.
It does not start, stop, click, or otherwise operate PDS itself.

Commands:
  state             Read the real APPLNPROCESS/PDSPROJECT objects and vtables.
  create-schematic  On the PDS GUI thread call PDSPROJECT::createdesignproject
                    with (schematic=1, layout=0, firmware=0), then save the
                    result to a new absolute .pdsprj path.
  inspect-placement Read-only check of the active ISISAPP object, its embedded
                    ISISAUTODRAW factory pointer, pending-object slot and
                    bounded native object-list count. Calls no target methods
                    beyond the read-only app getter used by state.
  create-one        One guarded call of the verified ISISAUTODRAW +0xc creation
                    slot with the real library device "RES"; reads back the
                    pending object and box. Only if a new native COMPONENT is
                    verified does it try the already-proven native save to a
                    new, non-existing output .pdsprj. No retry path exists.
  hide-value        On the one COMPONENT in the current reopened document,
                    check R1 visible / 10k VALUE visible / RES hidden, then
                    call the exported PRIMS.DLL LABEL::setvisible(VALUE,0)
                    once. Reads back flags/text and invalidates the view;
                    does not save by itself.
  save-copy         Verify VALUE is hidden, then call the native project save
                    to a new absolute non-existing .pdsprj. No overwrite.
  map-one           On the one reopened scratch COMPONENT, call its verified
                    native coordinate-map method once with a pure translation
                    (--dx/--dy internal units) and read back the transform,
                    label origins/flags and bounds. It does not save.
  create-r2         On the verified one-shifted-R1 document call the native
                    ISISAUTODRAW creation slot once for device RES with
                    explicit reference R2; read back the new object and list.
  hide-r2-value     Require exactly the native R1 and R2 components, R2 VALUE
                    visible and R1 VALUE hidden; call exported PRIMS
                    LABEL::setvisible on R2 VALUE once and verify both.
  save-two-copy     Require exactly R1/R2 both reference-only with 10k data,
                    then call native save to a new absolute .pdsprj path.
  read-res-pins     Read-only v14 probe: verify the current draw-wire slot,
                    R2/R1 hidden-value state and enumerate both native pins
                    (count, label text, coordinates, endpoint-record address)
                    through the COMPONENT getters. Never calls draw or saves.
  draw-wire-once    v14 one-shot write: require the native pin readback and
                    empty native wire list, then call the verified
                    ISISAUTODRAW +0x20 two-coordinate method exactly once.
                    Reads back the new WIRE and endpoint backlinks; never
                    retries and never saves by itself.
  create-target-once v15 isolated write: require a freshly blank schematic,
                    then call ISISAUTODRAW +0xc exactly once for the installed
                    digital device 74LS00 with explicit reference U1. Only
                    after a linked native 74LS00 object/label/device readback
                    passes does it save to a new, non-existing scratch file.
  inspect-target    v15 pure readback: require exactly one linked native
                    object, 74LS00 U1, and read its class/DEVICE/label/CTS/box
                    fields without calling a target method or saving.
  read-target-pins  v18 pure readback: require exactly the reopened 74LS00
                    U1:A gate, then call its COMPONENT pin count/point/label
                    getters and return count, coordinates, labels, records.
  hide-target-value v18 guarded write: require U1:A reference visible, VALUE
                    74LS00 visible and subckt hidden; call exported
                    PRIMS.DLL LABEL::setvisible on VALUE once, verify text is
                    preserved and hidden; no save and no retry.
  save-target-copy  v18 guarded save: require the same target readback with
                    reference visible and VALUE hidden, then native save to a
                    new absolute non-existing .pdsprj path.
  multi-inspect     v19 read-only: inspect exactly two linked native gates,
                    their references/labels/geometry and all native pin data.
  add-next-gate-auto-once
                    v19 guarded write: on one verified reference-only U1:A,
                    call the native creator once with reference NULL so Proteus
                    auto-annotates the next gate; read back two gates; no save.
  hide-new-gate-value
                    v19 guarded write: require U1:A hidden and U1:B visible,
                    call native LABEL::setvisible on U1:B VALUE once; no save.
  save-two-gates-copy
                    v19 guarded save: require both 74LS00 gates reference-only,
                    then native save to a brand-new absolute .pdsprj path.
  move-second-gate-once
                    v21 guarded geometry write: on the reopened coincident
                    reference-only 74LS00 U1:A/U1:B, call only U1:B's proven
                    native COMPONENT::map slot once with a bounded horizontal
                    translation (--dx, --dy 0), keeping U1:B separated and
                    visible; read both back; no save.
  move-single-gate-once
                    v23 guarded geometry write: on the original sole hidden-value
                    U1:A, require empty WIRE list and pin slots, then call its
                    native COMPONENT::map once to move it right (dx 3M..9M,
                    dy=0) before a new gate is added. Verify wires/slots stay
                    empty; no save.
  add-next-gate-initial-xy-once
                    v24 guarded native creation: leave the original U1:A
                    untouched at the origin; pass the planned absolute X from
                    --dx (Y from --dy) as the new gate's initial geometry
                    arguments to the native creator. No post-create move.
                    Verify old CTS unchanged, new CTS equals the requested
                    position, WIRE list empty and all pin slots zero; no save.
  add-layout-gate-initial-once
                    v28 guarded creator for the exact six-gate plan (two
                    columns at x=0/3,000,000 by three rows, fitting the
                    maximized viewport with right-edge pin-label margin). Existing
                    gates must form the verified plan prefix, be reference-only
                    and have zero native WIRE/pin links; --dx/--dy must equal
                    the next planned absolute initial coordinate. The explicit
                    planned reference (U1:C, U1:D, U2:A, U2:B, ...) is passed
                    to the native creator; NULL auto-reference was only proven
                    for the first addition and is not reused here. One call,
                    no post-create move, readback every old/new gate and WIRE
                    /pin slots. The new VALUE remains visible until command 26.
  hide-sole-visible-value-once
                    v25 guarded visibility: require the exact plan prefix,
                    exactly one non-original gate VALUE visible and no wires;
                    call native LABEL::setvisible(VALUE,0) once on that gate;
                    verify all gates reference-only and links still zero.
  inspect-layout-readonly
                    v25 pure read-only validation of the exact 1..6 gate plan
                    prefix, all reference-only, using native getters for pins
                    and bounds plus raw native WIRE/pin-link-zero checks.
  save-layout-copy  v25 guarded save: only the complete six-gate plan
                    (U1:A-D, U2:A-B), all reference-only and zero WIRE/links,
                    to a new absolute non-existing .pdsprj path.
  add-single-res-initial-once
                    v29 guarded creator for exactly one additional library-
                    default RES at the preplanned blank coordinate
                    (-3000000,1000000), after the unchanged v28 six-gate
                    layout. Explicit reference R1, VALUE argument NULL,
                    device RES, initial geometry via the native creator only.
                    No move, wiring, model, ERC, simulation or report edit.
  hide-new-res-value-once
                    v29 guarded visibility: hide only the new R1 VALUE with
                    one native LABEL::setvisible call; verify old gates and
                    WIRE/pin slots remain unchanged/empty.
  inspect-res-layout-readonly
                    v29 pure read-only validation of the six unchanged gates
                    plus hidden R1/RES at the fixed plan coordinate.
  save-res-layout-copy
                    v29 guarded native save of that verified seven-component
                    state to a new absolute non-existing .pdsprj path.
  draw-first-gate-wire-once
                    v30/v31 one native drawWire call on the exact v29 seven-
                    component zero-wire state. Connects the previously readback
                    native U1:A output Y (sheet pin 3) at (1270000,0) to
                    U1:B input B (sheet pin 5) at (1730000,-254000), straight
                    through the clear gap. Verifies sole WIRE, ownership,
                    endpoint backlinks, native-normalized three-point L route
                    via (1730000,0), and other slots empty.
                    No retry and no save.
  inspect-first-wire-readonly
                    v30 pure read-only verification of the exact seven
                    components plus the sole intended U1:A.Y->U1:B.B WIRE.
  save-first-wire-copy
                    v30 guarded native save of that verified wired state to a
                    new absolute non-existing .pdsprj path.

The DLL is not loaded until this script is explicitly run.  No command is
performed by merely importing this module.
"""

import argparse
import ctypes
import ctypes.wintypes as wt
import hashlib
import json
import os
import random
import re
import struct
import subprocess
import sys
import time
from pathlib import Path


BASE = Path(__file__).resolve().parent
# v10 added read-only native pin enumeration and one guarded call of the
# analyzed two-coordinate draw-wire entry, but its first read-only guard
# treated the list pointer variable as the list itself and stopped before any
# getter. v11 corrects only that read-only guard and bumps ABI/filename so the
# already-loaded v10 cannot be mistaken for new code. v11 passed the list
# guard, read R2's native count and coordinate, then stopped because a guard
# treated the empty first DWORD of an endpoint record as a pointer; v12 fixes
# only that read-only guard. v12 read all pins successfully. v13 refreshes
# those getters inside the draw request itself rather than depending on a
# separate invocation's now-freed request buffer. v14 fixes the post-draw
# validator only: native WIRE normalizes a straight wire to a two-point route
# (last index 1); v14 accepts that real form. v13 already performed the one
# authorized draw successfully; v14 must not be used to run a second draw.
# v15 kept every v14 layout byte in place, appended target-device readback
# fields and added only the isolated 74LS00 creation/read-only inspection.
# Its first read-only inspection confirmed the old counter includes the list
# header (fresh blank reports object_count=1). v16 changes only the new
# target guards to account for that header; no v15 target creation was called.
# v16 then created/saved the 74LS00 exactly once. Its reopened read-only check
# expected pre-reload reference "U1" and reported status 30 even though the
# native object read back as the same 74LS00 with label "U1:A". v17 changes
# only that read-only acceptance; it must never be used to create a second IC.
# v18 appends target pin data and adds guarded pin readback, target VALUE hide,
# and target reference-only save. It must never be run with create commands on
# an already-populated document.
DLL = BASE / "exp3_native_ctl_v86.dll"
ADDR_HELPER = BASE / "exp3_addr32.exe"
PDS_EXE = Path(
    r"C:\Program Files (x86)\Labcenter Electronics\Proteus 8 Professional\BIN\PDS.EXE"
)
PDS_SHA256 = "6f0753782f9ee29b38f456e78e24ecc413f3d57d2ceece7456e5ad115a0f5b17"
ABI = 0x3343587a
CMD_STATE = 1
CMD_CREATE_SCHEMATIC = 2
CMD_INSPECT_PLACEMENT = 3
CMD_CREATE_ONE = 4
CMD_HIDE_VALUE = 5
CMD_SAVE_COPY = 6
CMD_MAP_ONE = 7
CMD_CREATE_R2 = 8
CMD_HIDE_R2_VALUE = 9
CMD_SAVE_TWO_COPY = 10
CMD_READ_RES_PINS = 11
CMD_DRAW_WIRE_ONCE = 12
CMD_CREATE_TARGET_ONCE = 13
CMD_INSPECT_TARGET = 14
CMD_READ_TARGET_PINS = 15
CMD_HIDE_TARGET_VALUE = 16
CMD_SAVE_TARGET_COPY = 17
CMD_MULTI_INSPECT = 18
CMD_ADD_NEXT_GATE_AUTO_ONCE = 19
CMD_HIDE_NEW_GATE_VALUE = 20
CMD_SAVE_TWO_GATES_COPY = 21
CMD_MOVE_SECOND_GATE_ONCE = 22
CMD_MOVE_SINGLE_GATE_ONCE = 23
CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE = 24
CMD_ADD_LAYOUT_GATE_INITIAL_ONCE = 25
CMD_HIDE_SOLE_VISIBLE_VALUE_ONCE = 26
CMD_INSPECT_LAYOUT_READONLY = 27
CMD_SAVE_LAYOUT_COPY = 28
CMD_ADD_RES_INITIAL_ONCE = 29
CMD_HIDE_NEW_RES_VALUE_ONCE = 30
CMD_INSPECT_RES_LAYOUT_READONLY = 31
CMD_SAVE_RES_LAYOUT_COPY = 32
CMD_DRAW_FIRST_GATE_WIRE_ONCE = 33
CMD_INSPECT_FIRST_WIRE_READONLY = 34
CMD_SAVE_FIRST_WIRE_COPY = 35
CMD_G_INSPECT = 36
CMD_G_CREATE_ONE = 37
CMD_G_HIDE_LABEL_ONCE = 38
CMD_G_DRAW_ONCE = 39
CMD_G_SAVE_COPY = 40
CMD_T_CREATE_ONCE = 41
CMD_T_CREATE_GROUND_ONCE = CMD_T_CREATE_ONCE
CMD_T_INSPECT_READONLY = 42
CMD_T_GEOMETRY_READONLY = 43
CMD_T_CREATE_TYPED_ONCE = 44
CMD_T_INVENTORY_READONLY = 45
CMD_GG_CREATE_DCLOCK_ONCE = 70
CMD_GG_SAVE_COPY = 71
CMD_GG_ASSIGN_NAME_ONCE = 72
CMD_GP_PROPERTY_TOOL_ONCE = 80
CMD_GI_INSPECT_DCLOCK_READONLY = 81
CMD_G_TRANSLATE_ONCE = 82
CMD_GI_SET_DCLOCK_TEXT_ONCE = 83
CMD_G_REMOVE_ONCE = 84
EXP3_PATH_CHARS = 520

STATUS = {
    0: "OK",
    1: "BUSY",
    2: "NOT_PDS",
    3: "NO_APPFRAME",
    4: "NO_ENTRY",
    5: "NO_APP",
    6: "NO_WINDOW",
    7: "SUBCLASS_FAILED",
    8: "TIMEOUT",
    9: "VERSION_MISMATCH",
    10: "UNKNOWN_COMMAND",
    11: "BAD_PATH",
    12: "TARGET_EXISTS",
    13: "PREEXISTING_DOCUMENTS",
    14: "WRONG_THREAD",
    15: "SAVE_FAILED",
    16: "FILE_MISSING",
    17: "NO_ISIS",
    18: "PLACEMENT_MISMATCH",
    19: "CREATE_NO_OBJECT",
    20: "HIDE_MISMATCH",
    21: "MAP_MISMATCH",
    22: "MAP_NO_CHANGE",
    23: "R2_CREATE_MISMATCH",
    24: "R2_STATE_MISMATCH",
    25: "R2_HIDE_MISMATCH",
    26: "PIN_READ_MISMATCH",
    27: "WIRE_DRAW_MISMATCH",
    28: "WIRE_STATE_MISMATCH",
    29: "TARGET_CREATE_MISMATCH",
    30: "TARGET_INSPECT_MISMATCH",
    31: "TARGET_PIN_MISMATCH",
    32: "TARGET_HIDE_MISMATCH",
    33: "TARGET_SAVE_MISMATCH",
    34: "MULTI_INSPECT_MISMATCH",
    35: "NEXT_GATE_ADD_MISMATCH",
    36: "NEW_GATE_HIDE_MISMATCH",
    37: "TWO_GATES_SAVE_MISMATCH",
    38: "SECOND_GATE_MOVE_MISMATCH",
    39: "SINGLE_GATE_MOVE_MISMATCH",
    40: "INITIAL_GATE_CREATE_MISMATCH",
    41: "LAYOUT_CREATE_MISMATCH",
    42: "LAYOUT_HIDE_MISMATCH",
    43: "LAYOUT_SAVE_MISMATCH",
    44: "LAYOUT_READ_MISMATCH",
    45: "RES_CREATE_MISMATCH",
    46: "RES_HIDE_MISMATCH",
    47: "RES_READ_MISMATCH",
    48: "RES_SAVE_MISMATCH",
    49: "FIRST_WIRE_MISMATCH",
    50: "G_INSPECT_MISMATCH",
    51: "G_CREATE_MISMATCH",
    52: "G_HIDE_MISMATCH",
    53: "G_DRAW_MISMATCH",
    54: "G_SAVE_MISMATCH",
    55: "T_CREATE_MISMATCH",
    56: "T_INSPECT_MISMATCH",
    57: "T_GEOMETRY_MISMATCH",
    58: "TT_INVENTORY_MISMATCH",
    59: "TT_CREATE_MISMATCH",
    60: "GG_CREATE_MISMATCH",
    61: "GG_SAVE_MISMATCH",
    62: "GG_NAME_MISMATCH",
    80: "GP_NOT_READY",
    81: "GP_RESULT_MISMATCH",
    82: "GI_INSPECT_MISMATCH",
    83: "GI_SET_MISMATCH",
    84: "G_REMOVE_MISMATCH",
}


class Exp3CtlRequest(ctypes.Structure):
    _fields_ = [
        ("abi", ctypes.c_uint32),
        ("command", ctypes.c_uint32),
        ("timeout_ms", ctypes.c_uint32),
        ("status", ctypes.c_uint32),
        ("last_error", ctypes.c_uint32),
        ("worker_tid", ctypes.c_uint32),
        ("gui_tid", ctypes.c_uint32),
        ("hwnd", ctypes.c_uint32),
        ("pds_module", ctypes.c_uint32),
        ("appframe_module", ctypes.c_uint32),
        ("app", ctypes.c_uint32),
        ("project", ctypes.c_uint32),
        ("cdb", ctypes.c_uint32),
        ("vtable_main_rva", ctypes.c_uint32),
        ("vtable_applnproject_rva", ctypes.c_uint32),
        ("vtable_sub_rva", ctypes.c_uint32),
        ("design_before", ctypes.c_uint32),
        ("graphsym_before", ctypes.c_uint32),
        ("layout_before", ctypes.c_uint32),
        ("design_after", ctypes.c_uint32),
        ("graphsym_after", ctypes.c_uint32),
        ("layout_after", ctypes.c_uint32),
        ("file_exists_before", ctypes.c_uint32),
        ("save_result", ctypes.c_uint32),
        ("file_exists_after", ctypes.c_uint32),
        ("file_size_low", ctypes.c_uint32),
        ("file_size_high", ctypes.c_uint32),
        ("api_thread_tid", ctypes.c_uint32),
        ("reserved0", ctypes.c_uint32),
        ("path", ctypes.c_char * 520),
        ("title", ctypes.c_char * 128),
        ("note", ctypes.c_char * 256),
        ("isis_module", ctypes.c_uint32),
        ("design_vtable", ctypes.c_uint32),
        ("design_vtable_rva", ctypes.c_uint32),
        ("autodraw_ptr", ctypes.c_uint32),
        ("autodraw_vtable", ctypes.c_uint32),
        ("autodraw_vtable_rva", ctypes.c_uint32),
        ("autodraw_outer", ctypes.c_uint32),
        ("autodraw_outer_vtable_rva", ctypes.c_uint32),
        ("pending_component", ctypes.c_uint32),
        ("object_list_head", ctypes.c_uint32),
        ("object_count", ctypes.c_uint32),
        ("object_walk_result", ctypes.c_uint32),
        ("first_object", ctypes.c_uint32),
        ("checks", ctypes.c_uint32),
        ("isisapp_base", ctypes.c_uint32),
        ("isisapp_primary_vtable", ctypes.c_uint32),
        ("isisapp_primary_vtable_rva", ctypes.c_uint32),
        ("create_requested", ctypes.c_uint32),
        ("create_called", ctypes.c_uint32),
        ("create_function", ctypes.c_uint32),
        ("create_function_rva", ctypes.c_uint32),
        ("create_prologue", ctypes.c_uint32),
        ("create_box0", ctypes.c_uint32),
        ("create_box1", ctypes.c_uint32),
        ("create_box2", ctypes.c_uint32),
        ("create_box3", ctypes.c_uint32),
        ("pending_after_create", ctypes.c_uint32),
        ("pending_after_vtable", ctypes.c_uint32),
        ("pending_after_vtable_rva", ctypes.c_uint32),
        ("pending_after_save", ctypes.c_uint32),
        ("created_device_ptr", ctypes.c_uint32),
        ("created_device_vtable", ctypes.c_uint32),
        ("created_device_vtable_rva", ctypes.c_uint32),
        ("created_object_flags", ctypes.c_uint32),
        ("object_count_before_create", ctypes.c_uint32),
        ("object_count_after_create", ctypes.c_uint32),
        ("object_count_after_save", ctypes.c_uint32),
        ("object_walk_after_create", ctypes.c_uint32),
        ("object_walk_after_save", ctypes.c_uint32),
        ("save_attempted", ctypes.c_uint32),
        ("create_guard_checks", ctypes.c_uint32),
        ("create_extra_args", ctypes.c_uint32),
        ("create_device", ctypes.c_char * 64),
        ("hide_requested", ctypes.c_uint32),
        ("hide_called", ctypes.c_uint32),
        ("prims_module", ctypes.c_uint32),
        ("setvisible_function", ctypes.c_uint32),
        ("setvisible_function_rva", ctypes.c_uint32),
        ("setvisible_prologue", ctypes.c_uint32),
        ("ishidden_function", ctypes.c_uint32),
        ("ishidden_function_rva", ctypes.c_uint32),
        ("component_count_actual", ctypes.c_uint32),
        ("component_ptr", ctypes.c_uint32),
        ("component_vtable_rva", ctypes.c_uint32),
        ("value_label_ptr", ctypes.c_uint32),
        ("reference_hidden_before", ctypes.c_uint32),
        ("value_flags_before", ctypes.c_uint32),
        ("value_hidden_before", ctypes.c_uint32),
        ("subckt_hidden_before", ctypes.c_uint32),
        ("value_flags_after", ctypes.c_uint32),
        ("value_hidden_after", ctypes.c_uint32),
        ("redraw_attempted", ctypes.c_uint32),
        ("redraw_result", ctypes.c_uint32),
        ("save_copy_attempted", ctypes.c_uint32),
        ("saved_path_exists_before", ctypes.c_uint32),
        ("saved_path_exists_after", ctypes.c_uint32),
        ("value_text_before", ctypes.c_char * 32),
        ("value_text_after", ctypes.c_char * 32),
        ("map_requested", ctypes.c_uint32),
        ("map_called", ctypes.c_uint32),
        ("map_slot_offset", ctypes.c_uint32),
        ("map_function", ctypes.c_uint32),
        ("map_function_rva", ctypes.c_uint32),
        ("map_prologue", ctypes.c_uint32),
        ("map_dx", ctypes.c_int32),
        ("map_dy", ctypes.c_int32),
        ("map_getter_function", ctypes.c_uint32),
        ("map_getter_rva", ctypes.c_uint32),
        ("map_getter_prologue", ctypes.c_uint32),
        ("map_getter_called", ctypes.c_uint32),
        ("map_raw_box0_before", ctypes.c_uint32),
        ("map_raw_box1_before", ctypes.c_uint32),
        ("map_raw_box2_before", ctypes.c_uint32),
        ("map_raw_box3_before", ctypes.c_uint32),
        ("map_raw_box0_after", ctypes.c_uint32),
        ("map_raw_box1_after", ctypes.c_uint32),
        ("map_raw_box2_after", ctypes.c_uint32),
        ("map_raw_box3_after", ctypes.c_uint32),
        ("map_getter_box0", ctypes.c_uint32),
        ("map_getter_box1", ctypes.c_uint32),
        ("map_getter_box2", ctypes.c_uint32),
        ("map_getter_box3", ctypes.c_uint32),
        ("map_cts0_before", ctypes.c_uint32),
        ("map_cts1_before", ctypes.c_uint32),
        ("map_cts2_before", ctypes.c_uint32),
        ("map_cts0_after", ctypes.c_uint32),
        ("map_cts1_after", ctypes.c_uint32),
        ("map_cts2_after", ctypes.c_uint32),
        ("map_ref_x_before", ctypes.c_uint32),
        ("map_ref_y_before", ctypes.c_uint32),
        ("map_ref_x_after", ctypes.c_uint32),
        ("map_ref_y_after", ctypes.c_uint32),
        ("map_value_x_before", ctypes.c_uint32),
        ("map_value_y_before", ctypes.c_uint32),
        ("map_value_x_after", ctypes.c_uint32),
        ("map_value_y_after", ctypes.c_uint32),
        ("map_ref_flags_before", ctypes.c_uint32),
        ("map_ref_flags_after", ctypes.c_uint32),
        ("map_value_flags_before", ctypes.c_uint32),
        ("map_value_flags_after", ctypes.c_uint32),
        ("map_sub_flags_before", ctypes.c_uint32),
        ("map_sub_flags_after", ctypes.c_uint32),
        ("map_redraw_attempted", ctypes.c_uint32),
        ("map_redraw_result", ctypes.c_uint32),
        ("map_ref_text_before", ctypes.c_char * 16),
        ("map_ref_text_after", ctypes.c_char * 16),
        ("r2_create_requested", ctypes.c_uint32),
        ("r2_create_called", ctypes.c_uint32),
        ("r2_create_function", ctypes.c_uint32),
        ("r2_create_function_rva", ctypes.c_uint32),
        ("r2_create_prologue", ctypes.c_uint32),
        ("r2_create_guard_checks", ctypes.c_uint32),
        ("r2_list_count_before", ctypes.c_uint32),
        ("r2_list_count_after", ctypes.c_uint32),
        ("r2_old_ptr", ctypes.c_uint32),
        ("r2_new_ptr", ctypes.c_uint32),
        ("r2_pending_ptr", ctypes.c_uint32),
        ("r2_new_vtable_rva", ctypes.c_uint32),
        ("r2_new_device_ptr", ctypes.c_uint32),
        ("r2_new_device_vtable_rva", ctypes.c_uint32),
        ("r2_new_object_flags", ctypes.c_uint32),
        ("r2_factory_box0", ctypes.c_uint32),
        ("r2_factory_box1", ctypes.c_uint32),
        ("r2_factory_box2", ctypes.c_uint32),
        ("r2_factory_box3", ctypes.c_uint32),
        ("r2_new_box0", ctypes.c_uint32),
        ("r2_new_box1", ctypes.c_uint32),
        ("r2_new_box2", ctypes.c_uint32),
        ("r2_new_box3", ctypes.c_uint32),
        ("r2_new_cts0", ctypes.c_uint32),
        ("r2_new_cts1", ctypes.c_uint32),
        ("r2_new_cts2", ctypes.c_uint32),
        ("r2_new_ref_flags", ctypes.c_uint32),
        ("r2_new_value_flags", ctypes.c_uint32),
        ("r2_new_subckt_flags", ctypes.c_uint32),
        ("r2_new_ref_x", ctypes.c_uint32),
        ("r2_new_ref_y", ctypes.c_uint32),
        ("r2_new_value_x", ctypes.c_uint32),
        ("r2_new_value_y", ctypes.c_uint32),
        ("r2_new_subckt_x", ctypes.c_uint32),
        ("r2_new_subckt_y", ctypes.c_uint32),
        ("r2_new_ref_text", ctypes.c_char * 16),
        ("r2_new_value_text", ctypes.c_char * 16),
        ("r2_new_subckt_text", ctypes.c_char * 16),
        ("r2_redraw_attempted", ctypes.c_uint32),
        ("r2_redraw_result", ctypes.c_uint32),
        ("r2_header_first_after", ctypes.c_uint32),
        ("r2_header_last_after", ctypes.c_uint32),
        ("r2_hide_requested", ctypes.c_uint32),
        ("r2_hide_called", ctypes.c_uint32),
        ("r2_hide_r1_ref_flags_before", ctypes.c_uint32),
        ("r2_hide_r1_ref_flags_after", ctypes.c_uint32),
        ("r2_hide_r2_ref_flags_before", ctypes.c_uint32),
        ("r2_hide_r2_ref_flags_after", ctypes.c_uint32),
        ("r2_hide_r2_value_flags_before", ctypes.c_uint32),
        ("r2_hide_r2_value_flags_after", ctypes.c_uint32),
        ("r2_hide_r2_value_hidden_before", ctypes.c_uint32),
        ("r2_hide_r2_value_hidden_after", ctypes.c_uint32),
        ("r2_hide_r2_sub_flags_before", ctypes.c_uint32),
        ("r2_hide_r2_sub_flags_after", ctypes.c_uint32),
        ("r2_hide_r1_value_flags_before", ctypes.c_uint32),
        ("r2_hide_r1_value_flags_after", ctypes.c_uint32),
        ("r2_hide_value_text_before", ctypes.c_char * 32),
        ("r2_hide_value_text_after", ctypes.c_char * 32),
        ("r2_hide_redraw_attempted", ctypes.c_uint32),
        ("r2_hide_redraw_result", ctypes.c_uint32),
        ("save_two_requested", ctypes.c_uint32),
        ("save_two_attempted", ctypes.c_uint32),
        ("save_two_result", ctypes.c_uint32),
        ("save_two_component_count", ctypes.c_uint32),
        ("save_two_r1_value_hidden", ctypes.c_uint32),
        ("save_two_r2_value_hidden", ctypes.c_uint32),
        # v10 read-only pins and the single guarded native draw call.
        ("pin_read_requested", ctypes.c_uint32),
        ("pin_read_called", ctypes.c_uint32),
        ("pin_r2_vtable_rva", ctypes.c_uint32),
        ("pin_r1_vtable_rva", ctypes.c_uint32),
        ("pin_r2_count", ctypes.c_uint32),
        ("pin_r1_count", ctypes.c_uint32),
        ("pin_r2_record", ctypes.c_uint32 * 8),
        ("pin_r1_record", ctypes.c_uint32 * 8),
        ("pin_r2_x", ctypes.c_int32 * 8),
        ("pin_r2_y", ctypes.c_int32 * 8),
        ("pin_r1_x", ctypes.c_int32 * 8),
        ("pin_r1_y", ctypes.c_int32 * 8),
        ("pin_r2_labels", (ctypes.c_char * 32) * 8),
        ("pin_r1_labels", (ctypes.c_char * 32) * 8),
        ("draw_wire_requested", ctypes.c_uint32),
        ("draw_wire_x1", ctypes.c_int32),
        ("draw_wire_y1", ctypes.c_int32),
        ("draw_wire_x2", ctypes.c_int32),
        ("draw_wire_y2", ctypes.c_int32),
        ("draw_wire_called", ctypes.c_uint32),
        ("draw_wire_function", ctypes.c_uint32),
        ("draw_wire_function_rva", ctypes.c_uint32),
        ("draw_wire_prologue", ctypes.c_uint32),
        ("draw_wire_result", ctypes.c_uint32),
        ("wire_list_first_before", ctypes.c_uint32),
        ("wire_list_last_before", ctypes.c_uint32),
        ("wire_list_count_before", ctypes.c_uint32),
        ("wire_list_first_after", ctypes.c_uint32),
        ("wire_list_last_after", ctypes.c_uint32),
        ("wire_list_count_after", ctypes.c_uint32),
        ("wire_ptr", ctypes.c_uint32),
        ("wire_vtable_rva", ctypes.c_uint32),
        ("wire_x1", ctypes.c_int32),
        ("wire_y1", ctypes.c_int32),
        ("wire_x2", ctypes.c_int32),
        ("wire_y2", ctypes.c_int32),
        ("wire_owner1", ctypes.c_uint32),
        ("wire_owner2", ctypes.c_uint32),
        ("wire_ref1", ctypes.c_uint32),
        ("wire_ref2", ctypes.c_uint32),
        ("wire_ref1_first", ctypes.c_uint32),
        ("wire_ref2_first", ctypes.c_uint32),
        ("wire_kind", ctypes.c_uint32),
        ("wire_route_ptr", ctypes.c_uint32),
        ("wire_route_count", ctypes.c_uint32),
        ("wire_flags", ctypes.c_uint32),
        ("wire_raw", ctypes.c_uint32 * 36),
        # v15: target digital-device isolated creation/readback.
        ("tgt_inspect_requested", ctypes.c_uint32),
        ("tgt_component_count", ctypes.c_uint32),
        ("tgt_object_ptr", ctypes.c_uint32),
        ("tgt_vtable_rva", ctypes.c_uint32),
        ("tgt_device_ptr", ctypes.c_uint32),
        ("tgt_device_vtable_rva", ctypes.c_uint32),
        ("tgt_object_flags", ctypes.c_uint32),
        ("tgt_cts0", ctypes.c_uint32),
        ("tgt_cts1", ctypes.c_uint32),
        ("tgt_cts2", ctypes.c_uint32),
        ("tgt_ref_flags", ctypes.c_uint32),
        ("tgt_value_flags", ctypes.c_uint32),
        ("tgt_sub_flags", ctypes.c_uint32),
        ("tgt_ref_x", ctypes.c_int32),
        ("tgt_ref_y", ctypes.c_int32),
        ("tgt_value_x", ctypes.c_int32),
        ("tgt_value_y", ctypes.c_int32),
        ("tgt_sub_x", ctypes.c_int32),
        ("tgt_sub_y", ctypes.c_int32),
        ("tgt_box0", ctypes.c_uint32),
        ("tgt_box1", ctypes.c_uint32),
        ("tgt_box2", ctypes.c_uint32),
        ("tgt_box3", ctypes.c_uint32),
        ("tgt_ref_text", ctypes.c_char * 32),
        ("tgt_value_text", ctypes.c_char * 64),
        ("tgt_sub_text", ctypes.c_char * 64),
        ("tgt_device_name", ctypes.c_char * 64),
        # v18: target pin readback (read-only); hide/save reuse other fields.
        ("tpin_read_requested", ctypes.c_uint32),
        ("tpin_count", ctypes.c_uint32),
        ("tpin_read_calls", ctypes.c_uint32),
        ("tpin_record", ctypes.c_uint32 * 16),
        ("tpin_x", ctypes.c_int32 * 16),
        ("tpin_y", ctypes.c_int32 * 16),
        ("tpin_labels", (ctypes.c_char * 32) * 16),
        # v19: exact bounded multi-gate readback, appended after the v18 layout.
        ("mg_inspect_requested", ctypes.c_uint32),
        ("mg_count", ctypes.c_uint32),
        ("mg_pin_read_calls", ctypes.c_uint32),
        ("mg_add_requested", ctypes.c_uint32),
        ("mg_add_called", ctypes.c_uint32),
        ("mg_add_function", ctypes.c_uint32),
        ("mg_add_function_rva", ctypes.c_uint32),
        ("mg_add_prologue", ctypes.c_uint32),
        ("mg_add_used_null_reference", ctypes.c_uint32),
        ("mg_old_ptr", ctypes.c_uint32),
        ("mg_new_pending", ctypes.c_uint32),
        ("mg_new_vtable_rva", ctypes.c_uint32),
        ("mg_add_box0", ctypes.c_uint32),
        ("mg_add_box1", ctypes.c_uint32),
        ("mg_add_box2", ctypes.c_uint32),
        ("mg_add_box3", ctypes.c_uint32),
        ("mg_save_attempted", ctypes.c_uint32),
        ("mg_hide_requested", ctypes.c_uint32),
        ("mg_hide_called", ctypes.c_uint32),
        ("mg_hide_index", ctypes.c_uint32),
        ("mg_hide_value_flags_before", ctypes.c_uint32),
        ("mg_hide_value_flags_after", ctypes.c_uint32),
        ("mg_hide_value_hidden_before", ctypes.c_uint32),
        ("mg_hide_value_hidden_after", ctypes.c_uint32),
        ("mg_hide_old_value_flags_before", ctypes.c_uint32),
        ("mg_hide_old_value_flags_after", ctypes.c_uint32),
        ("mg_object", ctypes.c_uint32 * 8),
        ("mg_vtable_rva", ctypes.c_uint32 * 8),
        ("mg_device_ptr", ctypes.c_uint32 * 8),
        ("mg_device_vtable_rva", ctypes.c_uint32 * 8),
        ("mg_object_flags", ctypes.c_uint32 * 8),
        ("mg_cts0", ctypes.c_uint32 * 8),
        ("mg_cts1", ctypes.c_uint32 * 8),
        ("mg_cts2", ctypes.c_uint32 * 8),
        ("mg_ref_flags", ctypes.c_uint32 * 8),
        ("mg_value_flags", ctypes.c_uint32 * 8),
        ("mg_sub_flags", ctypes.c_uint32 * 8),
        ("mg_obj_box0", ctypes.c_uint32 * 8),
        ("mg_obj_box1", ctypes.c_uint32 * 8),
        ("mg_obj_box2", ctypes.c_uint32 * 8),
        ("mg_obj_box3", ctypes.c_uint32 * 8),
        ("mg_annotation_ptr", ctypes.c_uint32 * 8),
        ("mg_annotation_word54", ctypes.c_uint32 * 8),
        ("mg_pin_count", ctypes.c_uint32 * 8),
        ("mg_ref_x", ctypes.c_int32 * 8),
        ("mg_ref_y", ctypes.c_int32 * 8),
        ("mg_value_x", ctypes.c_int32 * 8),
        ("mg_value_y", ctypes.c_int32 * 8),
        ("mg_sub_x", ctypes.c_int32 * 8),
        ("mg_sub_y", ctypes.c_int32 * 8),
        ("mg_pin_record", (ctypes.c_uint32 * 8) * 8),
        ("mg_pin_x", (ctypes.c_int32 * 8) * 8),
        ("mg_pin_y", (ctypes.c_int32 * 8) * 8),
        ("mg_ref_text", (ctypes.c_char * 32) * 8),
        ("mg_value_text", (ctypes.c_char * 64) * 8),
        ("mg_device_name", (ctypes.c_char * 64) * 8),
        ("mg_pin_labels", ((ctypes.c_char * 32) * 8) * 8),
        # v24: direct initial placement via the native creator's geometry args.
        ("ig_requested", ctypes.c_uint32),
        ("ig_initial_x", ctypes.c_int32),
        ("ig_initial_y", ctypes.c_int32),
        ("ig_initial_z", ctypes.c_uint32),
        ("ig_old_cts0_before", ctypes.c_uint32),
        ("ig_old_cts1_before", ctypes.c_uint32),
        ("ig_old_cts2_before", ctypes.c_uint32),
        # v29: one guarded library-default RES appended to the six-gate plan.
        ("rg_requested", ctypes.c_uint32),
        ("rg_called", ctypes.c_uint32),
        ("rg_value_param_null", ctypes.c_uint32),
        ("rg_called_index", ctypes.c_uint32),
        # v32 document-driven generic native operations (bounded report).
        ("g_count", ctypes.c_uint32),
        ("g_pin_read_calls", ctypes.c_uint32),
        ("g_inspect_ok", ctypes.c_uint32),
        ("g_object", ctypes.c_uint32 * 64),
        ("g_vtable_rva", ctypes.c_uint32 * 64),
        ("g_device_ptr", ctypes.c_uint32 * 64),
        ("g_object_flags", ctypes.c_uint32 * 64),
        ("g_cts0", ctypes.c_uint32 * 64),
        ("g_cts1", ctypes.c_uint32 * 64),
        ("g_cts2", ctypes.c_uint32 * 64),
        ("g_ref_flags", ctypes.c_uint32 * 64),
        ("g_value_flags", ctypes.c_uint32 * 64),
        ("g_sub_flags", ctypes.c_uint32 * 64),
        ("g_box0", ctypes.c_uint32 * 64),
        ("g_box1", ctypes.c_uint32 * 64),
        ("g_box2", ctypes.c_uint32 * 64),
        ("g_box3", ctypes.c_uint32 * 64),
        ("g_ref_x", ctypes.c_int32 * 64),
        ("g_ref_y", ctypes.c_int32 * 64),
        ("g_value_x", ctypes.c_int32 * 64),
        ("g_value_y", ctypes.c_int32 * 64),
        ("g_sub_x", ctypes.c_int32 * 64),
        ("g_sub_y", ctypes.c_int32 * 64),
        ("g_pin_count", ctypes.c_uint32 * 64),
        ("g_pin_record", (ctypes.c_uint32 * 32) * 64),
        ("g_pin_x", (ctypes.c_int32 * 32) * 64),
        ("g_pin_y", (ctypes.c_int32 * 32) * 64),
        ("g_pin_link", (ctypes.c_uint32 * 32) * 64),
        ("g_ref_text", (ctypes.c_char * 32) * 64),
        ("g_value_text", (ctypes.c_char * 64) * 64),
        ("g_device_name", (ctypes.c_char * 64) * 64),
        ("g_pin_labels", ((ctypes.c_char * 32) * 32) * 64),
        ("g_wire_count", ctypes.c_uint32),
        ("g_wire_ptr", ctypes.c_uint32 * 128),
        ("g_wire_ref1", ctypes.c_uint32 * 128),
        ("g_wire_ref2", ctypes.c_uint32 * 128),
        ("g_wire_owner1", ctypes.c_uint32 * 128),
        ("g_wire_owner2", ctypes.c_uint32 * 128),
        ("g_wire_x1", ctypes.c_int32 * 128),
        ("g_wire_y1", ctypes.c_int32 * 128),
        ("g_wire_x2", ctypes.c_int32 * 128),
        ("g_wire_y2", ctypes.c_int32 * 128),
        ("g_wire_route_ptr", ctypes.c_uint32 * 128),
        ("g_wire_route_last", ctypes.c_uint32 * 128),
        ("g_wire_kind", ctypes.c_uint32 * 128),
        ("g_wire_vtable_rva", ctypes.c_uint32 * 128),
        ("g_op_requested", ctypes.c_uint32),
        ("g_op_called", ctypes.c_uint32),
        ("g_wire_count_before", ctypes.c_int32),
        ("g_wire_count_after", ctypes.c_int32),
        ("g_draw_result", ctypes.c_uint32),
        ("g_create_box0", ctypes.c_uint32),
        ("g_create_box1", ctypes.c_uint32),
        ("g_create_box2", ctypes.c_uint32),
        ("g_create_box3", ctypes.c_uint32),
        ("g_new_pending", ctypes.c_uint32),
        ("g_new_vtable_rva", ctypes.c_uint32),
        ("g_hide_before", ctypes.c_uint32),
        ("g_hide_after", ctypes.c_uint32),
        ("g_hide_was_hidden", ctypes.c_uint32),
        ("g_in_x", ctypes.c_int32),
        ("g_in_y", ctypes.c_int32),
        ("g_in_z", ctypes.c_uint32),
        ("g_in_use_library_value", ctypes.c_uint32),
        ("g_in_label_kind", ctypes.c_uint32),
        ("g_in_x1", ctypes.c_int32),
        ("g_in_y1", ctypes.c_int32),
        ("g_in_x2", ctypes.c_int32),
        ("g_in_y2", ctypes.c_int32),
        ("g_in_route_count", ctypes.c_uint32),
        ("g_in_route_xy", ctypes.c_int32 * 128),
        ("g_in_bus_flag", ctypes.c_uint32),
        ("g_in_ref", ctypes.c_char * 32),
        ("g_in_device", ctypes.c_char * 64),
        ("g_in_value", ctypes.c_char * 64),
        ("g_noncomponent_count", ctypes.c_uint32),
        ("t_requested", ctypes.c_uint32),
        ("t_called", ctypes.c_uint32),
        ("t_function", ctypes.c_uint32),
        ("t_function_rva", ctypes.c_uint32),
        ("t_prologue", ctypes.c_uint32),
        ("t_slot_offset", ctypes.c_uint32),
        ("t_guard_checks", ctypes.c_uint32),
        ("t_box0", ctypes.c_uint32),
        ("t_box1", ctypes.c_uint32),
        ("t_box2", ctypes.c_uint32),
        ("t_box3", ctypes.c_uint32),
        ("t_count_before", ctypes.c_uint32),
        ("t_wire_count_before", ctypes.c_uint32),
        ("t_object_count_before", ctypes.c_uint32),
        ("t_walk_before", ctypes.c_uint32),
        ("t_pending_before", ctypes.c_uint32),
        ("t_count_after", ctypes.c_uint32),
        ("t_noncomponent_after", ctypes.c_uint32),
        ("t_wire_count_after", ctypes.c_uint32),
        ("t_object_count_after", ctypes.c_uint32),
        ("t_walk_after", ctypes.c_uint32),
        ("t_pending_after", ctypes.c_uint32),
        ("t_new_object", ctypes.c_uint32),
        ("t_new_vtable_rva", ctypes.c_uint32),
        ("t_new_flags", ctypes.c_uint32),
        ("t_new_cts0", ctypes.c_uint32),
        ("t_new_cts1", ctypes.c_uint32),
        ("t_new_cts2", ctypes.c_uint32),
        ("t_new_type_id", ctypes.c_uint32),
        ("t_new_symbol_ptr", ctypes.c_uint32),
        ("t_new_marker_ptr", ctypes.c_uint32),
        ("t_new_label_flags", ctypes.c_uint32),
        ("t_new_label_x", ctypes.c_int32),
        ("t_new_label_y", ctypes.c_int32),
        ("t_new_object_in_list", ctypes.c_uint32),
        ("t_inspect_fields_ok", ctypes.c_uint32),
        ("t_new_label", ctypes.c_char * 64),
        ("t_type_name", ctypes.c_char * 64),
        ("tg_requested", ctypes.c_uint32),
        ("tg_box_called", ctypes.c_uint32),
        ("tg_box_function", ctypes.c_uint32),
        ("tg_box_function_rva", ctypes.c_uint32),
        ("tg_box0", ctypes.c_uint32),
        ("tg_box1", ctypes.c_uint32),
        ("tg_box2", ctypes.c_uint32),
        ("tg_box3", ctypes.c_uint32),
        ("tg_count_called", ctypes.c_uint32),
        ("tg_count_function", ctypes.c_uint32),
        ("tg_count_function_rva", ctypes.c_uint32),
        ("tg_pin_count", ctypes.c_int32),
        ("tg_point_called", ctypes.c_uint32),
        ("tg_point_function", ctypes.c_uint32),
        ("tg_point_function_rva", ctypes.c_uint32),
        ("tg_pin_x", ctypes.c_int32),
        ("tg_pin_y", ctypes.c_int32),
        ("tg_guard_checks", ctypes.c_uint32),
        ("tt_requested", ctypes.c_uint32),
        ("tt_ok", ctypes.c_uint32),
        ("tt_terminal_count", ctypes.c_uint32),
        ("tt_dot_count", ctypes.c_uint32),
        ("tt_overflow", ctypes.c_uint32),
        ("tt_box_calls", ctypes.c_uint32),
        ("tt_count_calls", ctypes.c_uint32),
        ("tt_point_calls", ctypes.c_uint32),
        ("tt_all_boxes_ok", ctypes.c_uint32),
        ("tt_all_counts_ok", ctypes.c_uint32),
        ("tt_all_points_ok", ctypes.c_uint32),
        ("tt_guard_checks", ctypes.c_uint32),
        ("tt_object", ctypes.c_uint32 * 32),
        ("tt_vtable_rva", ctypes.c_uint32 * 32),
        ("tt_flags", ctypes.c_uint32 * 32),
        ("tt_cts0", ctypes.c_int32 * 32),
        ("tt_cts1", ctypes.c_int32 * 32),
        ("tt_cts2", ctypes.c_int32 * 32),
        ("tt_type_id", ctypes.c_uint32 * 32),
        ("tt_symbol_ptr", ctypes.c_uint32 * 32),
        ("tt_marker_ptr", ctypes.c_uint32 * 32),
        ("tt_label_flags", ctypes.c_uint32 * 32),
        ("tt_label_x", ctypes.c_int32 * 32),
        ("tt_label_y", ctypes.c_int32 * 32),
        ("tt_box0", ctypes.c_int32 * 32),
        ("tt_box1", ctypes.c_int32 * 32),
        ("tt_box2", ctypes.c_int32 * 32),
        ("tt_box3", ctypes.c_int32 * 32),
        ("tt_pin_count", ctypes.c_int32 * 32),
        ("tt_pin_x", ctypes.c_int32 * 32),
        ("tt_pin_y", ctypes.c_int32 * 32),
        ("tt_label", (ctypes.c_char * 64) * 32),
        ("px_requested", ctypes.c_uint32),
        ("px_add_rva", ctypes.c_uint32),
        ("px_get_rva", ctypes.c_uint32),
        ("px_before_exists", ctypes.c_uint32),
        ("px_after_exists", ctypes.c_uint32),
        ("px_before", ctypes.c_char * 64),
        ("px_after", ctypes.c_char * 64),
        ("gg_requested", ctypes.c_uint32),
        ("gg_ctor_called", ctypes.c_uint32),
        ("gg_object", ctypes.c_uint32),
        ("gg_vtable_rva", ctypes.c_uint32),
        ("gg_type_id", ctypes.c_uint32),
        ("gg_cts_before_x", ctypes.c_int32),
        ("gg_cts_before_y", ctypes.c_int32),
        ("gg_cts_before_z", ctypes.c_uint32),
        ("gg_map_called", ctypes.c_uint32),
        ("gg_cts_after_x", ctypes.c_int32),
        ("gg_cts_after_y", ctypes.c_int32),
        ("gg_cts_after_z", ctypes.c_uint32),
        ("gg_list_add_called", ctypes.c_uint32),
        ("gg_list_count_after", ctypes.c_uint32),
        ("gg_list_first", ctypes.c_uint32),
        ("gg_list_last", ctypes.c_uint32),
        ("gg_list_flags_before", ctypes.c_uint32),
        ("gg_list_flags_after", ctypes.c_uint32),
        ("gp_requested", ctypes.c_uint32),
        ("gp_called", ctypes.c_uint32),
        ("gp_guard_ok", ctypes.c_uint32),
        ("gp_editor_ptr", ctypes.c_uint32),
        ("gp_handler_ptr", ctypes.c_uint32),
        ("gp_handler_prologue", ctypes.c_uint32),
        ("gp_prop_ptr", ctypes.c_uint32),
        ("gp_dclock_count", ctypes.c_uint32),
        ("gp_selected_dclock_count", ctypes.c_uint32),
        ("gp_object", ctypes.c_uint32),
        ("gp_flags_before", ctypes.c_uint32),
        ("gp_valid_before", ctypes.c_uint32),
        ("gp_state_before", ctypes.c_uint32),
        ("gp_prop_d4_before", ctypes.c_uint32),
        ("gp_prop_d8_before", ctypes.c_uint32),
        ("gp_prop_e0_before", ctypes.c_uint32),
        ("gp_flags_after", ctypes.c_uint32),
        ("gp_valid_after", ctypes.c_uint32),
        ("gp_state_after", ctypes.c_uint32),
        ("gp_prop_d4_after", ctypes.c_uint32),
        ("gp_prop_d8_after", ctypes.c_uint32),
        ("gp_prop_e0_after", ctypes.c_uint32),
        ("gp_return", ctypes.c_int32),
        ("gp_label_before", ctypes.c_char * 64),
        ("gp_label_after", ctypes.c_char * 64),
        ("gp_text_before", ctypes.c_char * 256),
        ("gp_text_after", ctypes.c_char * 256),
        ("gi_requested", ctypes.c_uint32),
        ("gi_guard_ok", ctypes.c_uint32),
        ("gi_object", ctypes.c_uint32),
        ("gi_vtable_rva", ctypes.c_uint32),
        ("gi_type_id", ctypes.c_uint32),
        ("gi_flags", ctypes.c_uint32),
        ("gi_valid", ctypes.c_uint32),
        ("gi_state", ctypes.c_uint32),
        ("gi_cts_x", ctypes.c_int32),
        ("gi_cts_y", ctypes.c_int32),
        ("gi_cts_z", ctypes.c_uint32),
        ("gi_pin_slot0", ctypes.c_uint32),
        ("gi_pin_slot1", ctypes.c_uint32),
        ("gi_count_called", ctypes.c_uint32),
        ("gi_pin_count", ctypes.c_int32),
        ("gi_point_calls", ctypes.c_uint32),
        ("gi_point_returns_ok", ctypes.c_uint32),
        ("gi_point0_x", ctypes.c_int32),
        ("gi_point0_y", ctypes.c_int32),
        ("gi_point1_x", ctypes.c_int32),
        ("gi_point1_y", ctypes.c_int32),
        ("gi_label_calls", ctypes.c_uint32),
        ("gi_label0_returned", ctypes.c_uint32),
        ("gi_label1_returned", ctypes.c_uint32),
        ("gi_box_calls", ctypes.c_uint32),
        ("gi_box_returns_ok", ctypes.c_uint32),
        ("gi_box0", ctypes.c_int32 * 4),
        ("gi_box1", ctypes.c_int32 * 4),
        ("gi_box2", ctypes.c_int32 * 4),
        ("gi_label0", ctypes.c_char * 32),
        ("gi_label1", ctypes.c_char * 32),
        ("gi_text", ctypes.c_char * 256),
        ("gs_requested", ctypes.c_uint32),
        ("gs_guard_ok", ctypes.c_uint32),
        ("gs_called", ctypes.c_uint32),
        ("gs_object", ctypes.c_uint32),
        ("gs_flags_before", ctypes.c_uint32),
        ("gs_flags_after", ctypes.c_uint32),
        ("gs_valid_before", ctypes.c_uint32),
        ("gs_valid_after", ctypes.c_uint32),
        ("gs_state_before", ctypes.c_uint32),
        ("gs_state_after", ctypes.c_uint32),
        ("gs_len", ctypes.c_uint32),
        ("gs_text_before", ctypes.c_char * 256),
        ("gs_text_after", ctypes.c_char * 256),
        ("gr_requested", ctypes.c_uint32),
        ("gr_guard_ok", ctypes.c_uint32),
        ("gr_called", ctypes.c_uint32),
        ("gr_kind", ctypes.c_uint32),
        ("gr_target", ctypes.c_uint32),
        ("gr_object_count_before", ctypes.c_uint32),
        ("gr_object_count_after", ctypes.c_uint32),
        ("gr_wire_count_before", ctypes.c_uint32),
        ("gr_wire_count_after", ctypes.c_uint32),
        ("gr_links_cleared", ctypes.c_uint32),
        ("gr_still_listed", ctypes.c_uint32),
        ("gr_in_kind", ctypes.c_uint32),
        ("gr_in_target", ctypes.c_uint32),
    ]


assert ctypes.sizeof(Exp3CtlRequest) == 137296, ctypes.sizeof(Exp3CtlRequest)
assert Exp3CtlRequest.path.offset == 116
assert Exp3CtlRequest.title.offset == 636
assert Exp3CtlRequest.note.offset == 764

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
user32 = ctypes.WinDLL("user32", use_last_error=True)


def _setup():
    kernel32.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
    kernel32.OpenProcess.restype = wt.HANDLE
    kernel32.CloseHandle.argtypes = [wt.HANDLE]
    kernel32.CloseHandle.restype = wt.BOOL
    kernel32.VirtualAllocEx.argtypes = [
        wt.HANDLE,
        ctypes.c_void_p,
        ctypes.c_size_t,
        wt.DWORD,
        wt.DWORD,
    ]
    kernel32.VirtualAllocEx.restype = ctypes.c_void_p
    kernel32.VirtualFreeEx.argtypes = [
        wt.HANDLE,
        ctypes.c_void_p,
        ctypes.c_size_t,
        wt.DWORD,
    ]
    kernel32.VirtualFreeEx.restype = wt.BOOL
    kernel32.WriteProcessMemory.argtypes = [
        wt.HANDLE,
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    kernel32.WriteProcessMemory.restype = wt.BOOL
    kernel32.ReadProcessMemory.argtypes = [
        wt.HANDLE,
        ctypes.c_void_p,
        ctypes.c_void_p,
        ctypes.c_size_t,
        ctypes.POINTER(ctypes.c_size_t),
    ]
    kernel32.ReadProcessMemory.restype = wt.BOOL
    kernel32.CreateRemoteThread.argtypes = [
        wt.HANDLE,
        ctypes.c_void_p,
        ctypes.c_size_t,
        ctypes.c_void_p,
        ctypes.c_void_p,
        wt.DWORD,
        ctypes.POINTER(wt.DWORD),
    ]
    kernel32.CreateRemoteThread.restype = wt.HANDLE
    kernel32.WaitForSingleObject.argtypes = [wt.HANDLE, wt.DWORD]
    kernel32.WaitForSingleObject.restype = wt.DWORD
    kernel32.GetExitCodeThread.argtypes = [wt.HANDLE, ctypes.POINTER(wt.DWORD)]
    kernel32.GetExitCodeThread.restype = wt.BOOL
    kernel32.GetExitCodeProcess.argtypes = [wt.HANDLE, ctypes.POINTER(wt.DWORD)]
    kernel32.GetExitCodeProcess.restype = wt.BOOL
    kernel32.QueryFullProcessImageNameW.argtypes = [
        wt.HANDLE,
        wt.DWORD,
        wt.LPWSTR,
        ctypes.POINTER(wt.DWORD),
    ]
    kernel32.QueryFullProcessImageNameW.restype = wt.BOOL
    kernel32.IsWow64Process.argtypes = [wt.HANDLE, ctypes.POINTER(wt.BOOL)]
    kernel32.IsWow64Process.restype = wt.BOOL


_setup()


def exported_rva(pe_path: Path, wanted: str) -> int:
    data = pe_path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    coff = pe + 4
    count_sections = struct.unpack_from("<H", data, coff + 2)[0]
    size_optional = struct.unpack_from("<H", data, coff + 16)[0]
    optional = coff + 20
    export_rva, export_size = struct.unpack_from("<II", data, optional + 96)
    if not export_size:
        raise ValueError("PE has no export directory")
    sections = []
    for index in range(count_sections):
        base = optional + size_optional + index * 40
        virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from(
            "<IIII", data, base + 8
        )
        sections.append((virtual_address, max(virtual_size, raw_size), raw_offset))

    def offset(rva: int) -> int:
        for virtual_address, span, raw_offset in sections:
            if virtual_address <= rva < virtual_address + span:
                return raw_offset + rva - virtual_address
        raise ValueError(f"RVA outside image: {rva:#x}")

    export_offset = offset(export_rva)
    number_names = struct.unpack_from("<I", data, export_offset + 24)[0]
    functions = offset(struct.unpack_from("<I", data, export_offset + 28)[0])
    names = offset(struct.unpack_from("<I", data, export_offset + 32)[0])
    ordinals = offset(struct.unpack_from("<I", data, export_offset + 36)[0])
    for index in range(number_names):
        entry = offset(struct.unpack_from("<I", data, names + index * 4)[0])
        end = data.index(b"\0", entry)
        if data[entry:end].decode("ascii") == wanted:
            ordinal = struct.unpack_from("<H", data, ordinals + index * 2)[0]
            return struct.unpack_from("<I", data, functions + ordinal * 4)[0]
    raise ValueError(f"Missing export {wanted}")


def _last_error() -> OSError:
    return ctypes.WinError(ctypes.get_last_error())


def process_image(process) -> Path:
    size = wt.DWORD(32768)
    buffer = ctypes.create_unicode_buffer(size.value)
    if not kernel32.QueryFullProcessImageNameW(
        process, 0, buffer, ctypes.byref(size)
    ):
        raise _last_error()
    return Path(buffer.value)


def is_32bit_process(process) -> bool:
    wow64 = wt.BOOL()
    if not kernel32.IsWow64Process(process, ctypes.byref(wow64)):
        raise _last_error()
    return bool(wow64.value)


def process_state(process) -> str:
    code = wt.DWORD()
    if not kernel32.GetExitCodeProcess(process, ctypes.byref(code)):
        raise _last_error()
    return "STILL_ACTIVE" if code.value == 259 else f"EXIT_{code.value}"


def remote_call(process, address: int, argument: int, timeout_ms) -> int:
    thread = kernel32.CreateRemoteThread(
        process,
        None,
        0,
        ctypes.c_void_p(address),
        ctypes.c_void_p(argument),
        0,
        None,
    )
    if not thread:
        raise _last_error()
    try:
        wait_ms = 0xFFFFFFFF if timeout_ms is None else timeout_ms
        result = kernel32.WaitForSingleObject(thread, wait_ms)
        if result != 0:
            raise TimeoutError(f"remote thread wait result {result}")
        code = wt.DWORD()
        if not kernel32.GetExitCodeThread(thread, ctypes.byref(code)):
            raise _last_error()
        return int(code.value)
    finally:
        kernel32.CloseHandle(thread)


def loader_addresses() -> dict:
    if not ADDR_HELPER.exists():
        raise FileNotFoundError(
            f"missing 32-bit helper {ADDR_HELPER}; compile exp3_addr32.c first"
        )
    output = subprocess.check_output(
        [str(ADDR_HELPER)], text=True, creationflags=subprocess.CREATE_NO_WINDOW
    )
    values = {}
    for name in ("LoadLibraryA", "LoadLibraryW", "kernel32", "user32"):
        found = re.search(name + r"=([0-9a-fA-F]+)", output)
        if not found:
            raise RuntimeError(f"32-bit address helper omitted {name}: {output!r}")
        values[name] = int(found.group(1), 16)
    return values


def inspect_target(pid: int):
    if pid <= 0 or pid == os.getpid():
        raise ValueError("invalid target pid")
    process = kernel32.OpenProcess(0x001F0FFF, False, pid)
    if not process:
        raise _last_error()
    try:
        image = process_image(process)
        expected = os.path.normcase(os.path.abspath(str(PDS_EXE)))
        actual = os.path.normcase(os.path.abspath(str(image)))
        if actual != expected:
            raise RuntimeError(f"refusing pid {pid}: image is {image}, not PDS.EXE")
        digest = hashlib.sha256(Path(image).read_bytes()).hexdigest()
        if digest != PDS_SHA256:
            raise RuntimeError(
                f"refusing pid {pid}: PDS image SHA256 {digest} differs from analyzed build"
            )
        if not is_32bit_process(process):
            raise RuntimeError(f"refusing pid {pid}: target is not WOW64/32-bit")
        if process_state(process) != "STILL_ACTIVE":
            raise RuntimeError(f"refusing pid {pid}: process is not active")
        return process, image
    except BaseException:
        kernel32.CloseHandle(process)
        raise


def run_request(pid: int, command: int, path: str, timeout_ms: int,
                dx: int = 0, dy: int = 0, x1: int = 0, y1: int = 0,
                x2: int = 0, y2: int = 0, extra_fields: dict | None = None) -> dict:
    if not DLL.exists():
        raise FileNotFoundError(f"missing DLL {DLL}")
    process, image = inspect_target(pid)
    remote_req = None
    remote_dll_path = None
    try:
        request = Exp3CtlRequest()
        request.abi = ABI
        request.command = command
        request.timeout_ms = timeout_ms
        request.map_dx = dx
        request.map_dy = dy
        if command == CMD_DRAW_WIRE_ONCE:
            request.draw_wire_x1 = x1
            request.draw_wire_y1 = y1
            request.draw_wire_x2 = x2
            request.draw_wire_y2 = y2
        if path:
            encoded = path.encode("mbcs")
            # ctypes c_char arrays read back as a bytes value truncated at NUL,
            # so len(request.path) on an empty request is 0, not the capacity.
            if len(encoded) >= EXP3_PATH_CHARS:
                raise ValueError("path is too long for the request structure")
            request.path = encoded
        if extra_fields:
            for field_name, field_value in extra_fields.items():
                descriptor = getattr(Exp3CtlRequest, field_name)
                if isinstance(field_value, str) and hasattr(descriptor, "size"):
                    encoded_value = field_value.encode("mbcs")
                    if len(encoded_value) >= descriptor.size:
                        raise ValueError(f"{field_name} is too long")
                    setattr(request, field_name, encoded_value)
                elif isinstance(field_value, (list, tuple)):
                    target_array = getattr(request, field_name)
                    if len(field_value) != len(target_array):
                        raise ValueError(
                            f"{field_name} needs {len(target_array)} values, got {len(field_value)}"
                        )
                    for i, item in enumerate(field_value):
                        target_array[i] = item
                else:
                    setattr(request, field_name, field_value)
        request_bytes = bytes(request)
        remote_req = kernel32.VirtualAllocEx(
            process, None, ctypes.sizeof(request), 0x3000, 0x04
        )
        if not remote_req:
            raise _last_error()
        written = ctypes.c_size_t()
        if not kernel32.WriteProcessMemory(
            process,
            ctypes.c_void_p(remote_req),
            request_bytes,
            len(request_bytes),
            ctypes.byref(written),
        ) or written.value != len(request_bytes):
            raise _last_error()

        dll_path_bytes = str(DLL).encode("mbcs") + b"\0"
        remote_dll_path = kernel32.VirtualAllocEx(
            process, None, len(dll_path_bytes), 0x3000, 0x04
        )
        if not remote_dll_path:
            raise _last_error()
        if not kernel32.WriteProcessMemory(
            process,
            ctypes.c_void_p(remote_dll_path),
            dll_path_bytes,
            len(dll_path_bytes),
            ctypes.byref(written),
        ):
            raise _last_error()
        addresses = loader_addresses()
        remote_module = remote_call(
            process, addresses["LoadLibraryA"], remote_dll_path, 15000
        )
        if remote_module == 0:
            raise RuntimeError(f"remote LoadLibraryA returned 0; image={image}")
        entry_rva = exported_rva(DLL, "Exp3NativeRun")
        # The DLL marshals the actual work to the GUI thread.  If that thread
        # is executing the request, wait without freeing its request memory.
        # The outer shell/tool timeout remains the final safety net.
        thread_result = remote_call(
            process,
            remote_module + entry_rva,
            remote_req,
            None,
        )
        returned = Exp3CtlRequest()
        count = ctypes.c_size_t()
        if not kernel32.ReadProcessMemory(
            process,
            ctypes.c_void_p(remote_req),
            ctypes.cast(ctypes.byref(returned), ctypes.c_void_p),
            ctypes.sizeof(returned),
            ctypes.byref(count),
        ) or count.value != ctypes.sizeof(returned):
            raise _last_error()
        raw = bytes(returned)
        result = {
            "pid": pid,
            "image": str(image),
            "dll_path": str(DLL),
            "remote_module_base": hex(remote_module),
            "entry_rva": hex(entry_rva),
            "thread_result": thread_result,
            "process_after": process_state(process),
        }
        for component in ("r2", "r1"):
            field_name = f"pin_{component}_labels"
            rows = getattr(returned, field_name)
            result[field_name] = [
                bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
                for row in rows
            ]
        result["tpin_labels"] = [
            bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
            for row in returned.tpin_labels
        ]
        for field_name in ("mg_ref_text", "mg_value_text", "mg_device_name",
                           "g_ref_text", "g_value_text", "g_device_name"):
            result[field_name] = [
                bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
                for row in getattr(returned, field_name)
            ]
        result["mg_pin_labels"] = [
            [
                bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
                for row in component_rows
            ]
            for component_rows in returned.mg_pin_labels
        ]
        result["g_pin_labels"] = [
            [
                bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
                for row in component_rows
            ]
            for component_rows in returned.g_pin_labels
        ]
        result["tt_label"] = [
            bytes(row).split(b"\0", 1)[0].decode("mbcs", errors="replace")
            for row in returned.tt_label
        ]
        for field_name, _ in Exp3CtlRequest._fields_:
            value = getattr(returned, field_name)
            if field_name in ("pin_r2_labels", "pin_r1_labels", "tpin_labels",
                              "mg_ref_text", "mg_value_text", "mg_device_name",
                              "mg_pin_labels", "g_ref_text", "g_value_text",
                              "g_device_name", "g_pin_labels", "g_in_ref",
                              "g_in_device", "g_in_value", "tt_label"):
                continue
            if isinstance(value, bytes):
                result[field_name] = value.decode("mbcs", errors="replace").rstrip("\0")
            elif isinstance(value, ctypes.Array):
                if len(value) and isinstance(value[0], ctypes.Array):
                    result[field_name] = [
                        [int(item) for item in row] for row in value
                    ]
                else:
                    result[field_name] = [int(item) for item in value]
            elif field_name.endswith("_rva") or field_name in {
                "pds_module",
                "appframe_module",
                "app",
                "project",
                "cdb",
                "isis_module",
                "design_vtable",
                "autodraw_ptr",
                "autodraw_vtable",
                "autodraw_outer",
                "pending_component",
                "object_list_head",
                "first_object",
                "isisapp_base",
                "isisapp_primary_vtable",
                "create_function",
                "pending_after_create",
                "pending_after_vtable",
                "pending_after_save",
                "created_device_ptr",
                "created_device_vtable",
                "prims_module",
                "setvisible_function",
                "ishidden_function",
                "component_ptr",
                "value_label_ptr",
                "map_function",
                "map_getter_function",
                "r2_create_function",
                "r2_old_ptr",
                "r2_new_ptr",
                "r2_pending_ptr",
                "r2_new_device_ptr",
                "r2_header_first_after",
                "r2_header_last_after",
                "tgt_object_ptr",
                "tgt_device_ptr",
                "mg_add_function",
                "mg_old_ptr",
                "mg_new_pending",
            }:
                result[field_name] = hex(value)
            else:
                result[field_name] = int(value)
        result["status_name"] = STATUS.get(returned.status, "UNKNOWN")
        if path:
            result["target_exists"] = Path(path).exists()
            if Path(path).exists():
                result["target_bytes"] = Path(path).stat().st_size
                result["target_sha256"] = hashlib.sha256(Path(path).read_bytes()).hexdigest()
        return result
    finally:
        if remote_req:
            kernel32.VirtualFreeEx(process, ctypes.c_void_p(remote_req), 0, 0x8000)
        if remote_dll_path:
            kernel32.VirtualFreeEx(process, ctypes.c_void_p(remote_dll_path), 0, 0x8000)
        kernel32.CloseHandle(process)


def main():
    global DLL
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "command",
        choices=[
            "state",
            "create-schematic",
            "inspect-placement",
            "create-one",
            "hide-value",
            "save-copy",
            "map-one",
            "create-r2",
            "hide-r2-value",
            "save-two-copy",
            "read-res-pins",
            "draw-wire-once",
            "create-target-once",
            "inspect-target",
            "read-target-pins",
            "hide-target-value",
            "save-target-copy",
            "multi-inspect",
            "add-next-gate-auto-once",
            "hide-new-gate-value",
            "save-two-gates-copy",
            "move-second-gate-once",
            "move-single-gate-once",
            "add-next-gate-initial-xy-once",
            "add-layout-gate-initial-once",
            "hide-sole-visible-value-once",
            "inspect-layout-readonly",
            "save-layout-copy",
            "add-single-res-initial-once",
            "hide-new-res-value-once",
            "inspect-res-layout-readonly",
            "save-res-layout-copy",
            "draw-first-gate-wire-once",
            "inspect-first-wire-readonly",
            "save-first-wire-copy",
        ],
    )
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--path", help="required for create-schematic/create-one/save-copy; new absolute .pdsprj")
    parser.add_argument("--timeout-ms", type=int, default=90000)
    parser.add_argument("--dx", type=int, default=0,
                        help="map-one translation X; add-next-gate-initial-xy-once absolute initial X")
    parser.add_argument("--dy", type=int, default=0,
                        help="map-one translation Y; add-next-gate-initial-xy-once absolute initial Y")
    parser.add_argument("--x1", type=int, default=0,
                        help="draw-wire-once first native endpoint x")
    parser.add_argument("--y1", type=int, default=0,
                        help="draw-wire-once first native endpoint y")
    parser.add_argument("--x2", type=int, default=0,
                        help="draw-wire-once second native endpoint x")
    parser.add_argument("--y2", type=int, default=0,
                        help="draw-wire-once second native endpoint y")
    parser.add_argument("--report", help="optional path to save the JSON result")
    parser.add_argument(
        "--dll",
        type=Path,
        help="optional alternate controller DLL path (useful when an older copy is already loaded)",
    )
    args = parser.parse_args()
    if args.dll:
        DLL = args.dll.resolve()
    if args.command in ("create-schematic", "create-one", "save-copy", "save-two-copy", "create-target-once", "save-target-copy", "save-two-gates-copy", "save-layout-copy", "save-res-layout-copy", "save-first-wire-copy") and not args.path:
        parser.error(f"{args.command} requires --path")
    if args.command not in ("create-schematic", "create-one", "save-copy", "save-two-copy", "create-target-once", "save-target-copy", "save-two-gates-copy", "save-layout-copy", "save-res-layout-copy", "save-first-wire-copy") and args.path:
        parser.error(f"{args.command} does not take --path")
    if args.command not in ("map-one", "move-second-gate-once", "move-single-gate-once",
                            "add-next-gate-initial-xy-once", "add-layout-gate-initial-once",
                            "add-single-res-initial-once") and (args.dx != 0 or args.dy != 0):
        parser.error("--dx/--dy are only accepted by map-one/move-second-gate-once/move-single-gate-once/add-next-gate-initial-xy-once/add-layout-gate-initial-once")
    if args.command != "draw-wire-once" and any(
        value != 0 for value in (args.x1, args.y1, args.x2, args.y2)
    ):
        parser.error("--x1/--y1/--x2/--y2 are only accepted by draw-wire-once")
    if args.command == "state":
        command = CMD_STATE
    elif args.command == "create-schematic":
        command = CMD_CREATE_SCHEMATIC
    elif args.command == "create-one":
        command = CMD_CREATE_ONE
    elif args.command == "hide-value":
        command = CMD_HIDE_VALUE
    elif args.command == "save-copy":
        command = CMD_SAVE_COPY
    elif args.command == "map-one":
        command = CMD_MAP_ONE
    elif args.command == "create-r2":
        command = CMD_CREATE_R2
    elif args.command == "hide-r2-value":
        command = CMD_HIDE_R2_VALUE
    elif args.command == "save-two-copy":
        command = CMD_SAVE_TWO_COPY
    elif args.command == "read-res-pins":
        command = CMD_READ_RES_PINS
    elif args.command == "draw-wire-once":
        command = CMD_DRAW_WIRE_ONCE
    elif args.command == "create-target-once":
        command = CMD_CREATE_TARGET_ONCE
    elif args.command == "inspect-target":
        command = CMD_INSPECT_TARGET
    elif args.command == "read-target-pins":
        command = CMD_READ_TARGET_PINS
    elif args.command == "hide-target-value":
        command = CMD_HIDE_TARGET_VALUE
    elif args.command == "save-target-copy":
        command = CMD_SAVE_TARGET_COPY
    elif args.command == "multi-inspect":
        command = CMD_MULTI_INSPECT
    elif args.command == "add-next-gate-auto-once":
        command = CMD_ADD_NEXT_GATE_AUTO_ONCE
    elif args.command == "hide-new-gate-value":
        command = CMD_HIDE_NEW_GATE_VALUE
    elif args.command == "save-two-gates-copy":
        command = CMD_SAVE_TWO_GATES_COPY
    elif args.command == "move-second-gate-once":
        command = CMD_MOVE_SECOND_GATE_ONCE
    elif args.command == "move-single-gate-once":
        command = CMD_MOVE_SINGLE_GATE_ONCE
    elif args.command == "add-next-gate-initial-xy-once":
        command = CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE
    elif args.command == "add-layout-gate-initial-once":
        command = CMD_ADD_LAYOUT_GATE_INITIAL_ONCE
    elif args.command == "hide-sole-visible-value-once":
        command = CMD_HIDE_SOLE_VISIBLE_VALUE_ONCE
    elif args.command == "inspect-layout-readonly":
        command = CMD_INSPECT_LAYOUT_READONLY
    elif args.command == "save-layout-copy":
        command = CMD_SAVE_LAYOUT_COPY
    elif args.command == "add-single-res-initial-once":
        command = CMD_ADD_RES_INITIAL_ONCE
    elif args.command == "hide-new-res-value-once":
        command = CMD_HIDE_NEW_RES_VALUE_ONCE
    elif args.command == "inspect-res-layout-readonly":
        command = CMD_INSPECT_RES_LAYOUT_READONLY
    elif args.command == "save-res-layout-copy":
        command = CMD_SAVE_RES_LAYOUT_COPY
    elif args.command == "draw-first-gate-wire-once":
        command = CMD_DRAW_FIRST_GATE_WIRE_ONCE
    elif args.command == "inspect-first-wire-readonly":
        command = CMD_INSPECT_FIRST_WIRE_READONLY
    elif args.command == "save-first-wire-copy":
        command = CMD_SAVE_FIRST_WIRE_COPY
    else:
        command = CMD_INSPECT_PLACEMENT
    result = run_request(args.pid, command, args.path or "", args.timeout_ms,
                         args.dx if command in (CMD_MAP_ONE, CMD_MOVE_SECOND_GATE_ONCE, CMD_MOVE_SINGLE_GATE_ONCE, CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE, CMD_ADD_LAYOUT_GATE_INITIAL_ONCE, CMD_ADD_RES_INITIAL_ONCE) else 0,
                         args.dy if command in (CMD_MAP_ONE, CMD_MOVE_SECOND_GATE_ONCE, CMD_MOVE_SINGLE_GATE_ONCE, CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE, CMD_ADD_LAYOUT_GATE_INITIAL_ONCE, CMD_ADD_RES_INITIAL_ONCE) else 0,
                         args.x1, args.y1, args.x2, args.y2)
    text = json.dumps(result, ensure_ascii=False, indent=2)
    print(text)
    if args.report:
        Path(args.report).write_text(text + "\n", encoding="utf-8")
    raise SystemExit(0 if result["status"] == 0 else 1)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
