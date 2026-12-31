/*
 * Experimental native controller for the local Proteus 8 PDS.EXE process.
 *
 * This is reverse-engineering / interface code, not an EDA implementation.
 * It calls only exported functions of the already running PDS.EXE/APPFRAME.DLL.
 * All operations which can touch Qt or create a window are marshalled onto the
 * PDS GUI thread by temporarily subclassing one of that process's own windows.
 *
 * v2 validated create/save.  v3/v4 add only read-only object inspection; they
 * uses a new ABI value and a new output filename so the loaded v2 code is not
 * replaced or reused by mistake.
 */
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* v79: adds a guarded single call of the registered Property Assignment Tool
 * handler on the GUI thread, for a manually selected DCLOCK in a new 8.15
 * project.  Existing commands are not called by the v79 host runner. */
#define EXP3_CTL_ABI 0x3343587au

#define EXP3_CMD_STATE            1u
#define EXP3_CMD_CREATE_SCHEMATIC 2u
#define EXP3_CMD_INSPECT_PLACEMENT 3u
#define EXP3_CMD_CREATE_ONE 4u
#define EXP3_CMD_HIDE_VALUE 5u
#define EXP3_CMD_SAVE_COPY 6u
#define EXP3_CMD_MAP_ONE 7u
#define EXP3_CMD_CREATE_R2 8u
#define EXP3_CMD_HIDE_R2_VALUE 9u
#define EXP3_CMD_SAVE_TWO_COPY 10u
#define EXP3_CMD_READ_RES_PINS 11u
#define EXP3_CMD_DRAW_WIRE_ONCE 12u
#define EXP3_CMD_CREATE_TARGET_ONCE 13u
#define EXP3_CMD_INSPECT_TARGET 14u
#define EXP3_CMD_READ_TARGET_PINS 15u
#define EXP3_CMD_HIDE_TARGET_VALUE 16u
#define EXP3_CMD_SAVE_TARGET_COPY 17u
#define EXP3_CMD_MULTI_INSPECT 18u
#define EXP3_CMD_ADD_NEXT_GATE_AUTO_ONCE 19u
#define EXP3_CMD_HIDE_NEW_GATE_VALUE 20u
#define EXP3_CMD_SAVE_TWO_GATES_COPY 21u
#define EXP3_CMD_MOVE_SECOND_GATE_ONCE 22u
#define EXP3_CMD_MOVE_SINGLE_GATE_ONCE 23u
#define EXP3_CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE 24u
#define EXP3_CMD_ADD_LAYOUT_GATE_INITIAL_ONCE 25u
#define EXP3_CMD_HIDE_SOLE_VISIBLE_VALUE_ONCE 26u
#define EXP3_CMD_INSPECT_LAYOUT_READONLY 27u
#define EXP3_CMD_SAVE_LAYOUT_COPY 28u
#define EXP3_CMD_ADD_RES_INITIAL_ONCE 29u
#define EXP3_CMD_HIDE_NEW_RES_VALUE_ONCE 30u
#define EXP3_CMD_INSPECT_RES_LAYOUT_READONLY 31u
#define EXP3_CMD_SAVE_RES_LAYOUT_COPY 32u
#define EXP3_CMD_DRAW_FIRST_GATE_WIRE_ONCE 33u
#define EXP3_CMD_INSPECT_FIRST_WIRE_READONLY 34u
#define EXP3_CMD_SAVE_FIRST_WIRE_COPY 35u
#define EXP3_CMD_G_INSPECT 36u
#define EXP3_CMD_G_CREATE_ONE 37u
#define EXP3_CMD_G_HIDE_LABEL_ONCE 38u
#define EXP3_CMD_G_DRAW_ONCE 39u
#define EXP3_CMD_G_SAVE_COPY 40u
#define EXP3_CMD_T_CREATE_ONCE 41u
#define EXP3_CMD_T_INSPECT_READONLY 42u
#define EXP3_CMD_T_GEOMETRY_READONLY 43u
#define EXP3_CMD_T_CREATE_TYPED_ONCE 44u
#define EXP3_CMD_T_INVENTORY_READONLY 45u
#define EXP3_CMD_G_ORIENT_ONCE 46u
#define EXP3_CMD_G_SET_READOUT_ONCE 47u
#define EXP3_CMD_G_SET_REF_TEXT_ONCE 48u
#define EXP3_CMD_G_SET_PROP_ONCE 49u
#define EXP3_CMD_G_ADD_DEVICE_PREFIX_ONCE 50u
#define EXP3_CMD_GG_CREATE_DCLOCK_ONCE 70u
#define EXP3_CMD_GG_SAVE_COPY 71u
#define EXP3_CMD_GG_ASSIGN_NAME_ONCE 72u
#define EXP3_CMD_GP_PROPERTY_TOOL_ONCE 80u
#define EXP3_CMD_GI_INSPECT_DCLOCK_READONLY 81u
#define EXP3_CMD_G_TRANSLATE_ONCE 82u
#define EXP3_CMD_GI_SET_DCLOCK_TEXT_ONCE 83u
#define EXP3_CMD_G_REMOVE_ONCE 84u
#define EXP3_PRIMS_RVA_SETTEXT 0x6cc0u

#define EXP3_STATUS_OK                      0u
#define EXP3_STATUS_BUSY                    1u
#define EXP3_STATUS_NOT_PDS                 2u
#define EXP3_STATUS_NO_APPFRAME             3u
#define EXP3_STATUS_NO_ENTRY                4u
#define EXP3_STATUS_NO_APP                  5u
#define EXP3_STATUS_NO_WINDOW               6u
#define EXP3_STATUS_SUBCLASS_FAILED         7u
#define EXP3_STATUS_TIMEOUT                 8u
#define EXP3_STATUS_VERSION_MISMATCH        9u
#define EXP3_STATUS_UNKNOWN_COMMAND         10u
#define EXP3_STATUS_BAD_PATH                11u
#define EXP3_STATUS_TARGET_EXISTS           12u
#define EXP3_STATUS_PREEXISTING_DOCUMENTS   13u
#define EXP3_STATUS_WRONG_THREAD            14u
#define EXP3_STATUS_SAVE_FAILED             15u
#define EXP3_STATUS_FILE_MISSING            16u
#define EXP3_STATUS_NO_ISIS                 17u
#define EXP3_STATUS_PLACEMENT_MISMATCH      18u
#define EXP3_STATUS_CREATE_NO_OBJECT        19u
#define EXP3_STATUS_HIDE_MISMATCH           20u
#define EXP3_STATUS_MAP_MISMATCH            21u
#define EXP3_STATUS_MAP_NO_CHANGE           22u
#define EXP3_STATUS_R2_CREATE_MISMATCH      23u
#define EXP3_STATUS_R2_STATE_MISMATCH       24u
#define EXP3_STATUS_R2_HIDE_MISMATCH        25u
#define EXP3_STATUS_PIN_READ_MISMATCH       26u
#define EXP3_STATUS_WIRE_DRAW_MISMATCH      27u
#define EXP3_STATUS_WIRE_STATE_MISMATCH     28u
#define EXP3_STATUS_TARGET_CREATE_MISMATCH  29u
#define EXP3_STATUS_TARGET_INSPECT_MISMATCH 30u
#define EXP3_STATUS_TARGET_PIN_MISMATCH     31u
#define EXP3_STATUS_TARGET_HIDE_MISMATCH    32u
#define EXP3_STATUS_TARGET_SAVE_MISMATCH    33u
#define EXP3_STATUS_MULTI_INSPECT_MISMATCH  34u
#define EXP3_STATUS_NEXT_GATE_ADD_MISMATCH  35u
#define EXP3_STATUS_NEW_GATE_HIDE_MISMATCH  36u
#define EXP3_STATUS_TWO_GATES_SAVE_MISMATCH 37u
#define EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH 38u
#define EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH 39u
#define EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH 40u
#define EXP3_STATUS_LAYOUT_CREATE_MISMATCH 41u
#define EXP3_STATUS_LAYOUT_HIDE_MISMATCH 42u
#define EXP3_STATUS_LAYOUT_SAVE_MISMATCH 43u
#define EXP3_STATUS_LAYOUT_READ_MISMATCH 44u
#define EXP3_STATUS_RES_CREATE_MISMATCH 45u
#define EXP3_STATUS_RES_HIDE_MISMATCH 46u
#define EXP3_STATUS_RES_READ_MISMATCH 47u
#define EXP3_STATUS_RES_SAVE_MISMATCH 48u
#define EXP3_STATUS_FIRST_WIRE_MISMATCH 49u
#define EXP3_STATUS_G_INSPECT_MISMATCH 50u
#define EXP3_STATUS_G_CREATE_MISMATCH 51u
#define EXP3_STATUS_G_HIDE_MISMATCH 52u
#define EXP3_STATUS_G_DRAW_MISMATCH 53u
#define EXP3_STATUS_G_SAVE_MISMATCH 54u
#define EXP3_STATUS_T_CREATE_MISMATCH 55u
#define EXP3_STATUS_T_INSPECT_MISMATCH 56u
#define EXP3_STATUS_T_GEOMETRY_MISMATCH 57u
#define EXP3_STATUS_TT_INVENTORY_MISMATCH 58u
#define EXP3_STATUS_TT_CREATE_MISMATCH 59u
#define EXP3_STATUS_GG_CREATE_MISMATCH 60u
#define EXP3_STATUS_GG_SAVE_MISMATCH 61u
#define EXP3_STATUS_GG_NAME_MISMATCH 62u
#define EXP3_STATUS_GP_NOT_READY 80u
#define EXP3_STATUS_GP_RESULT_MISMATCH 81u
#define EXP3_STATUS_GI_INSPECT_MISMATCH 82u
#define EXP3_STATUS_GI_SET_MISMATCH 83u
#define EXP3_STATUS_G_REMOVE_MISMATCH 84u

#define EXP3_INSPECT_ISIS_PRESENT      (1u << 0)
#define EXP3_INSPECT_SECONDARY_VTABLE  (1u << 1)
#define EXP3_INSPECT_AUTODRAW_VTABLE   (1u << 2)
#define EXP3_INSPECT_OUTER_IS_ISISAPP  (1u << 3)
#define EXP3_INSPECT_PENDING_EMPTY     (1u << 4)
#define EXP3_INSPECT_OBJECT_LIST       (1u << 5)
#define EXP3_INSPECT_PRIMARY_VTABLE    (1u << 6)
#define EXP3_INSPECT_EXPECTED_CHECKS   0x7fu

/* Analyzed ISIS.DLL preferred-base VAs minus its 0x10000000 image base. */
#define EXP3_ISIS_RVA_ISISAPP_VTABLE      0x9fb40u
#define EXP3_ISIS_RVA_ISISAPP_SECONDARY   0x9fe24u
#define EXP3_ISIS_RVA_AUTODRAW_VTABLE     0x9a478u
#define EXP3_ISIS_RVA_AUTODRAW_CREATE     0xbc00u
#define EXP3_ISIS_RVA_AUTODRAW_CREATE_GROUND 0xc120u
#define EXP3_ISIS_RVA_TERMINAL_VTABLE     0xa11a0u
#define EXP3_ISIS_RVA_TERMINAL_GETBOX     0x64370u
#define EXP3_ISIS_RVA_TERMINAL_PINCOUNT   0x65330u
#define EXP3_ISIS_RVA_TERMINAL_GETPOINT   0x664d0u
#define EXP3_ISIS_RVA_COMPONENT_VTABLE    0xa0e74u
#define EXP3_ISIS_RVA_COMPONENT_MAP       0x65d00u
#define EXP3_ISIS_RVA_COMPONENT_GETBOX    0x63f10u
#define EXP3_ISIS_COMPONENT_MAP_SLOT      0x54u
#define EXP3_ISIS_COMPONENT_GETBOX_SLOT   0x1cu
#define EXP3_ISIS_RVA_ACTIVE_VTABLE       0x99b04u
#define EXP3_ISIS_RVA_DOT_VTABLE          0xa1604u
#define EXP3_ISIS_RVA_DEVICE_VTABLE       0x9b314u
#define EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL  0xd0628u
#define EXP3_PRIMS_RVA_SETVISIBLE         0x59c0u
#define EXP3_PRIMS_RVA_ISHIDDEN           0x5b10u
#define EXP3_ISIS_RVA_WIRE_VTABLE         0xa3bdcu
#define EXP3_ISIS_RVA_AUTODRAW_DRAW_WIRE  0x9bc0u
#define EXP3_ISIS_RVA_COMPONENT_PINCOUNT  0x66190u
#define EXP3_ISIS_RVA_COMPONENT_GETPOINT  0x66480u
#define EXP3_ISIS_RVA_COMPONENT_PINLABEL  0x661b0u
#define EXP3_ISIS_WIRE_LIST_GLOBAL        0xd2320u
#define EXP3_ISIS_AUTODRAW_DRAW_SLOT      0x20u
#define EXP3_COMPONENT_PIN_RECORD_OFFSET  0x29cu
#define EXP3_WIRE_ENDPOINT1_OFFSET        0x2cu
#define EXP3_WIRE_ENDPOINT1_Y_OFFSET      0x30u
#define EXP3_WIRE_OWNER1_OFFSET           0x34u
#define EXP3_WIRE_REF1_OFFSET             0x38u
#define EXP3_WIRE_ENDPOINT2_X_OFFSET      0x40u
#define EXP3_WIRE_ENDPOINT2_Y_OFFSET      0x44u
#define EXP3_WIRE_OWNER2_OFFSET           0x48u
#define EXP3_WIRE_REF2_OFFSET             0x4cu
#define EXP3_WIRE_KIND_OFFSET             0x70u
#define EXP3_WIRE_ROUTE_PTR_OFFSET        0x78u
#define EXP3_WIRE_ROUTE_COUNT_OFFSET      0x80u
#define EXP3_WIRE_FLAGS_OFFSET            0x28u
#define EXP3_PIN_SLOTS_MAX                8u
#define EXP3_PIN_LABEL_CHARS              32u
#define EXP3_TARGET_PIN_SLOTS_MAX         16u
#define EXP3_TT_MAX_TERMINALS             32u
#define EXP3_TT_LABEL_CHARS               64u
#define EXP3_MULTI_COMPONENTS_MAX         8u
#define EXP3_MULTI_PINS_MAX               8u
#define EXP3_MULTI_REF_CHARS              32u
#define EXP3_MULTI_VALUE_CHARS            64u
#define EXP3_MULTI_DEVICE_CHARS           64u
#define EXP3_WIRE_RAW_DWORDS              36u
#define EXP3_G_MAX_COMPONENTS            64u
#define EXP3_G_MAX_PINS                  32u
#define EXP3_G_MAX_WIRES                128u
#define EXP3_G_MAX_ROUTE_POINTS          64u
#define EXP3_G_REF_CHARS                 32u
#define EXP3_G_VALUE_CHARS               64u
#define EXP3_G_DEVICE_CHARS              64u
#define EXP3_ISIS_ISISAPP_AUTODRAW_OFFSET 0x1bc4u
#define EXP3_ISIS_ISISAPP_SECONDARY_OFFSET 0x1b48u
#define EXP3_ISIS_AUTODRAW_OUTER_OFFSET   0x18u
#define EXP3_ISIS_AUTODRAW_PENDING_OFFSET 0x558u
#define EXP3_OBJECT_WALK_LIMIT            128u
#define EXP3_COMPONENT_REF_OFFSET         0x40u
#define EXP3_COMPONENT_VALUE_OFFSET       0xbcu
#define EXP3_COMPONENT_SUBCKT_OFFSET      0x138u
#define EXP3_LABEL_HIDDEN_FLAGS_OFFSET    0x76u

/* Read-only static analysis of this installed ISIS.DLL build; all are RVAs. */
#define EXP3_ISIS_RVA_GENERATOR_VTABLE   0xa2ac0u
#define EXP3_ISIS_RVA_GENERATOR_NEW      0x7a130u
#define EXP3_ISIS_RVA_GENERATOR_MAP      0x7bd70u
#define EXP3_ISIS_RVA_GENERATOR_INSTANCE 0x7d690u
#define EXP3_ISIS_RVA_OBJECT_LIST_ADD    0x5ff40u
#define EXP3_ISIS_RVA_OPERATOR_NEW       0x8daeau
#define EXP3_GENERATOR_SIZE              0x204u
#define EXP3_GENERATOR_TYPE_DCLOCK       0xbbu
#define EXP3_GENERATOR_MAP_SLOT          0x54u

#define EXP3_PATH_CHARS 520
#define EXP3_TITLE_CHARS 128
#define EXP3_NOTE_CHARS 256

/*
 * Keep this layout in sync with Exp3CtlRequest in exp3_native_client.py.
 * All fields are fixed-width; addresses are 32-bit values in the target
 * (32-bit) PDS process, never host pointers.
 */
typedef struct _EXP3_CTL_REQUEST {
    uint32_t abi;
    uint32_t command;
    uint32_t timeout_ms;
    uint32_t status;
    uint32_t last_error;
    uint32_t worker_tid;
    uint32_t gui_tid;
    uint32_t hwnd;
    uint32_t pds_module;
    uint32_t appframe_module;
    uint32_t app;
    uint32_t project;
    uint32_t cdb;
    uint32_t vtable_main_rva;
    uint32_t vtable_applnproject_rva;
    uint32_t vtable_sub_rva;
    uint32_t design_before;
    uint32_t graphsym_before;
    uint32_t layout_before;
    uint32_t design_after;
    uint32_t graphsym_after;
    uint32_t layout_after;
    uint32_t file_exists_before;
    uint32_t save_result;
    uint32_t file_exists_after;
    uint32_t file_size_low;
    uint32_t file_size_high;
    uint32_t api_thread_tid;
    uint32_t reserved0;
    char path[EXP3_PATH_CHARS];
    char title[EXP3_TITLE_CHARS];
    char note[EXP3_NOTE_CHARS];
    /* v3 read-only inspection results; appended after the v2 prefix. */
    uint32_t isis_module;
    uint32_t design_vtable;
    uint32_t design_vtable_rva;
    uint32_t autodraw_ptr;
    uint32_t autodraw_vtable;
    uint32_t autodraw_vtable_rva;
    uint32_t autodraw_outer;
    uint32_t autodraw_outer_vtable_rva;
    uint32_t pending_component;
    uint32_t object_list_head;
    uint32_t object_count;
    uint32_t object_walk_result;
    uint32_t first_object;
    uint32_t checks;
    /* v4: project+0x900 stores the ISISAPP secondary interface at +0x1b48. */
    uint32_t isisapp_base;
    uint32_t isisapp_primary_vtable;
    uint32_t isisapp_primary_vtable_rva;
    /* v5: one guarded ISISAUTODRAW +0xc creation attempt, then optional save. */
    uint32_t create_requested;
    uint32_t create_called;
    uint32_t create_function;
    uint32_t create_function_rva;
    uint32_t create_prologue;
    uint32_t create_box0;
    uint32_t create_box1;
    uint32_t create_box2;
    uint32_t create_box3;
    uint32_t pending_after_create;
    uint32_t pending_after_vtable;
    uint32_t pending_after_vtable_rva;
    uint32_t pending_after_save;
    uint32_t created_device_ptr;
    uint32_t created_device_vtable;
    uint32_t created_device_vtable_rva;
    uint32_t created_object_flags;
    uint32_t object_count_before_create;
    uint32_t object_count_after_create;
    uint32_t object_count_after_save;
    uint32_t object_walk_after_create;
    uint32_t object_walk_after_save;
    uint32_t save_attempted;
    uint32_t create_guard_checks;
    uint32_t create_extra_args;
    char create_device[64];
    /* v7: native LABEL::setvisible on the VALUE label, then optional save-as-new. */
    uint32_t hide_requested;
    uint32_t hide_called;
    uint32_t prims_module;
    uint32_t setvisible_function;
    uint32_t setvisible_function_rva;
    uint32_t setvisible_prologue;
    uint32_t ishidden_function;
    uint32_t ishidden_function_rva;
    uint32_t component_count_actual;
    uint32_t component_ptr;
    uint32_t component_vtable_rva;
    uint32_t value_label_ptr;
    uint32_t reference_hidden_before;
    uint32_t value_flags_before;
    uint32_t value_hidden_before;
    uint32_t subckt_hidden_before;
    uint32_t value_flags_after;
    uint32_t value_hidden_after;
    uint32_t redraw_attempted;
    uint32_t redraw_result;
    uint32_t save_copy_attempted;
    uint32_t saved_path_exists_before;
    uint32_t saved_path_exists_after;
    char value_text_before[32];
    char value_text_after[32];
    /* v8: guarded pure-translation call into the COMPONENT coordinate map. */
    uint32_t map_requested;
    uint32_t map_called;
    uint32_t map_slot_offset;
    uint32_t map_function;
    uint32_t map_function_rva;
    uint32_t map_prologue;
    int32_t map_dx;
    int32_t map_dy;
    uint32_t map_getter_function;
    uint32_t map_getter_rva;
    uint32_t map_getter_prologue;
    uint32_t map_getter_called;
    uint32_t map_raw_box0_before;
    uint32_t map_raw_box1_before;
    uint32_t map_raw_box2_before;
    uint32_t map_raw_box3_before;
    uint32_t map_raw_box0_after;
    uint32_t map_raw_box1_after;
    uint32_t map_raw_box2_after;
    uint32_t map_raw_box3_after;
    uint32_t map_getter_box0;
    uint32_t map_getter_box1;
    uint32_t map_getter_box2;
    uint32_t map_getter_box3;
    uint32_t map_cts0_before;
    uint32_t map_cts1_before;
    uint32_t map_cts2_before;
    uint32_t map_cts0_after;
    uint32_t map_cts1_after;
    uint32_t map_cts2_after;
    uint32_t map_ref_x_before;
    uint32_t map_ref_y_before;
    uint32_t map_ref_x_after;
    uint32_t map_ref_y_after;
    uint32_t map_value_x_before;
    uint32_t map_value_y_before;
    uint32_t map_value_x_after;
    uint32_t map_value_y_after;
    uint32_t map_ref_flags_before;
    uint32_t map_ref_flags_after;
    uint32_t map_value_flags_before;
    uint32_t map_value_flags_after;
    uint32_t map_sub_flags_before;
    uint32_t map_sub_flags_after;
    uint32_t map_redraw_attempted;
    uint32_t map_redraw_result;
    char map_ref_text_before[16];
    char map_ref_text_after[16];
    /*
     * v9: one guarded R2 creation, its native VALUE visibility call, and a
     * separately guarded save of the two-hidden-value state.
     */
    uint32_t r2_create_requested;
    uint32_t r2_create_called;
    uint32_t r2_create_function;
    uint32_t r2_create_function_rva;
    uint32_t r2_create_prologue;
    uint32_t r2_create_guard_checks;
    uint32_t r2_list_count_before;
    uint32_t r2_list_count_after;
    uint32_t r2_old_ptr;
    uint32_t r2_new_ptr;
    uint32_t r2_pending_ptr;
    uint32_t r2_new_vtable_rva;
    uint32_t r2_new_device_ptr;
    uint32_t r2_new_device_vtable_rva;
    uint32_t r2_new_object_flags;
    uint32_t r2_factory_box0;
    uint32_t r2_factory_box1;
    uint32_t r2_factory_box2;
    uint32_t r2_factory_box3;
    uint32_t r2_new_box0;
    uint32_t r2_new_box1;
    uint32_t r2_new_box2;
    uint32_t r2_new_box3;
    uint32_t r2_new_cts0;
    uint32_t r2_new_cts1;
    uint32_t r2_new_cts2;
    uint32_t r2_new_ref_flags;
    uint32_t r2_new_value_flags;
    uint32_t r2_new_subckt_flags;
    uint32_t r2_new_ref_x;
    uint32_t r2_new_ref_y;
    uint32_t r2_new_value_x;
    uint32_t r2_new_value_y;
    uint32_t r2_new_subckt_x;
    uint32_t r2_new_subckt_y;
    char r2_new_ref_text[16];
    char r2_new_value_text[16];
    char r2_new_subckt_text[16];
    uint32_t r2_redraw_attempted;
    uint32_t r2_redraw_result;
    uint32_t r2_header_first_after;
    uint32_t r2_header_last_after;
    uint32_t r2_hide_requested;
    uint32_t r2_hide_called;
    uint32_t r2_hide_r1_ref_flags_before;
    uint32_t r2_hide_r1_ref_flags_after;
    uint32_t r2_hide_r2_ref_flags_before;
    uint32_t r2_hide_r2_ref_flags_after;
    uint32_t r2_hide_r2_value_flags_before;
    uint32_t r2_hide_r2_value_flags_after;
    uint32_t r2_hide_r2_value_hidden_before;
    uint32_t r2_hide_r2_value_hidden_after;
    uint32_t r2_hide_r2_sub_flags_before;
    uint32_t r2_hide_r2_sub_flags_after;
    uint32_t r2_hide_r1_value_flags_before;
    uint32_t r2_hide_r1_value_flags_after;
    char r2_hide_value_text_before[32];
    char r2_hide_value_text_after[32];
    uint32_t r2_hide_redraw_attempted;
    uint32_t r2_hide_redraw_result;
    uint32_t save_two_requested;
    uint32_t save_two_attempted;
    uint32_t save_two_result;
    uint32_t save_two_component_count;
    uint32_t save_two_r1_value_hidden;
    uint32_t save_two_r2_value_hidden;
    /*
     * v10: read-only pin enumeration followed, only under separate explicit
     * command, by one call to ISISAUTODRAW's two-coordinate wire method.
     * No target field is written directly by this code.
     */
    uint32_t pin_read_requested;
    uint32_t pin_read_called;
    uint32_t pin_r2_vtable_rva;
    uint32_t pin_r1_vtable_rva;
    uint32_t pin_r2_count;
    uint32_t pin_r1_count;
    uint32_t pin_r2_record[EXP3_PIN_SLOTS_MAX];
    uint32_t pin_r1_record[EXP3_PIN_SLOTS_MAX];
    int32_t pin_r2_x[EXP3_PIN_SLOTS_MAX];
    int32_t pin_r2_y[EXP3_PIN_SLOTS_MAX];
    int32_t pin_r1_x[EXP3_PIN_SLOTS_MAX];
    int32_t pin_r1_y[EXP3_PIN_SLOTS_MAX];
    char pin_r2_labels[EXP3_PIN_SLOTS_MAX][EXP3_PIN_LABEL_CHARS];
    char pin_r1_labels[EXP3_PIN_SLOTS_MAX][EXP3_PIN_LABEL_CHARS];
    uint32_t draw_wire_requested;
    int32_t draw_wire_x1;
    int32_t draw_wire_y1;
    int32_t draw_wire_x2;
    int32_t draw_wire_y2;
    uint32_t draw_wire_called;
    uint32_t draw_wire_function;
    uint32_t draw_wire_function_rva;
    uint32_t draw_wire_prologue;
    uint32_t draw_wire_result;
    uint32_t wire_list_first_before;
    uint32_t wire_list_last_before;
    uint32_t wire_list_count_before;
    uint32_t wire_list_first_after;
    uint32_t wire_list_last_after;
    uint32_t wire_list_count_after;
    uint32_t wire_ptr;
    uint32_t wire_vtable_rva;
    int32_t wire_x1;
    int32_t wire_y1;
    int32_t wire_x2;
    int32_t wire_y2;
    uint32_t wire_owner1;
    uint32_t wire_owner2;
    uint32_t wire_ref1;
    uint32_t wire_ref2;
    uint32_t wire_ref1_first;
    uint32_t wire_ref2_first;
    uint32_t wire_kind;
    uint32_t wire_route_ptr;
    uint32_t wire_route_count;
    uint32_t wire_flags;
    uint32_t wire_raw[EXP3_WIRE_RAW_DWORDS];
    /*
     * v15: isolated placement test for a real target digital device.
     * These bytes are appended after the complete v14 layout; old commands
     * and the confirmed wire/readback fields are unchanged.
     */
    uint32_t tgt_inspect_requested;
    uint32_t tgt_component_count;
    uint32_t tgt_object_ptr;
    uint32_t tgt_vtable_rva;
    uint32_t tgt_device_ptr;
    uint32_t tgt_device_vtable_rva;
    uint32_t tgt_object_flags;
    uint32_t tgt_cts0;
    uint32_t tgt_cts1;
    uint32_t tgt_cts2;
    uint32_t tgt_ref_flags;
    uint32_t tgt_value_flags;
    uint32_t tgt_sub_flags;
    int32_t tgt_ref_x;
    int32_t tgt_ref_y;
    int32_t tgt_value_x;
    int32_t tgt_value_y;
    int32_t tgt_sub_x;
    int32_t tgt_sub_y;
    uint32_t tgt_box0;
    uint32_t tgt_box1;
    uint32_t tgt_box2;
    uint32_t tgt_box3;
    char tgt_ref_text[32];
    char tgt_value_text[64];
    char tgt_sub_text[64];
    char tgt_device_name[64];
    /* v18: read-only pin data for the isolated target gate and hide readback. */
    uint32_t tpin_read_requested;
    uint32_t tpin_count;
    uint32_t tpin_read_calls;
    uint32_t tpin_record[EXP3_TARGET_PIN_SLOTS_MAX];
    int32_t tpin_x[EXP3_TARGET_PIN_SLOTS_MAX];
    int32_t tpin_y[EXP3_TARGET_PIN_SLOTS_MAX];
    char tpin_labels[EXP3_TARGET_PIN_SLOTS_MAX][EXP3_PIN_LABEL_CHARS];
    /*
     * v19: isolated multi-gate placement/readback.  Appended after the full
     * v18 layout.  These fields report at most eight native components and
     * their direct layout fields/pin getter results.  No field is a file
     * format or an external design-state database.
     */
    uint32_t mg_inspect_requested;
    uint32_t mg_count;
    uint32_t mg_pin_read_calls;
    uint32_t mg_add_requested;
    uint32_t mg_add_called;
    uint32_t mg_add_function;
    uint32_t mg_add_function_rva;
    uint32_t mg_add_prologue;
    uint32_t mg_add_used_null_reference;
    uint32_t mg_old_ptr;
    uint32_t mg_new_pending;
    uint32_t mg_new_vtable_rva;
    uint32_t mg_add_box0;
    uint32_t mg_add_box1;
    uint32_t mg_add_box2;
    uint32_t mg_add_box3;
    uint32_t mg_save_attempted;
    uint32_t mg_hide_requested;
    uint32_t mg_hide_called;
    uint32_t mg_hide_index;
    uint32_t mg_hide_value_flags_before;
    uint32_t mg_hide_value_flags_after;
    uint32_t mg_hide_value_hidden_before;
    uint32_t mg_hide_value_hidden_after;
    uint32_t mg_hide_old_value_flags_before;
    uint32_t mg_hide_old_value_flags_after;
    uint32_t mg_object[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_vtable_rva[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_device_ptr[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_device_vtable_rva[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_object_flags[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_cts0[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_cts1[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_cts2[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_ref_flags[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_value_flags[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_sub_flags[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_obj_box0[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_obj_box1[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_obj_box2[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_obj_box3[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_annotation_ptr[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_annotation_word54[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_pin_count[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_ref_x[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_ref_y[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_value_x[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_value_y[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_sub_x[EXP3_MULTI_COMPONENTS_MAX];
    int32_t mg_sub_y[EXP3_MULTI_COMPONENTS_MAX];
    uint32_t mg_pin_record[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_PINS_MAX];
    int32_t mg_pin_x[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_PINS_MAX];
    int32_t mg_pin_y[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_PINS_MAX];
    char mg_ref_text[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_REF_CHARS];
    char mg_value_text[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_VALUE_CHARS];
    char mg_device_name[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_DEVICE_CHARS];
    char mg_pin_labels[EXP3_MULTI_COMPONENTS_MAX][EXP3_MULTI_PINS_MAX][EXP3_PIN_LABEL_CHARS];
    /*
     * v24: direct initial placement through the native creator's own three
     * by-value geometry dwords.  It is not a post-creation map/move operation.
     */
    uint32_t ig_requested;
    int32_t ig_initial_x;
    int32_t ig_initial_y;
    uint32_t ig_initial_z;
    uint32_t ig_old_cts0_before;
    uint32_t ig_old_cts1_before;
    uint32_t ig_old_cts2_before;
    /*
     * v29: one guarded RES direct-placement probe after the six-gate plan.
     * The RES uses the same native creator; its VALUE argument is NULL and
     * the library default 10k text is retained. No new geometry is inferred
     * beyond the measured RES fields/pins recorded by mg_read_all.
     */
    uint32_t rg_requested;
    uint32_t rg_called;
    uint32_t rg_value_param_null;
    uint32_t rg_called_index;
    /*
     * v32: document-driven general-purpose native operations.  The earlier
     * 9024-byte request prefix and every earlier command remain unchanged.
     * These arrays are results of native getters/readback or inputs to the
     * already identified native creator/visibility/draw/save entries.  No
     * field is a serialized design or a file-format writer.
     */
    uint32_t g_count;
    uint32_t g_pin_read_calls;
    uint32_t g_inspect_ok;
    uint32_t g_object[EXP3_G_MAX_COMPONENTS];
    uint32_t g_vtable_rva[EXP3_G_MAX_COMPONENTS];
    uint32_t g_device_ptr[EXP3_G_MAX_COMPONENTS];
    uint32_t g_object_flags[EXP3_G_MAX_COMPONENTS];
    uint32_t g_cts0[EXP3_G_MAX_COMPONENTS];
    uint32_t g_cts1[EXP3_G_MAX_COMPONENTS];
    uint32_t g_cts2[EXP3_G_MAX_COMPONENTS];
    uint32_t g_ref_flags[EXP3_G_MAX_COMPONENTS];
    uint32_t g_value_flags[EXP3_G_MAX_COMPONENTS];
    uint32_t g_sub_flags[EXP3_G_MAX_COMPONENTS];
    uint32_t g_box0[EXP3_G_MAX_COMPONENTS];
    uint32_t g_box1[EXP3_G_MAX_COMPONENTS];
    uint32_t g_box2[EXP3_G_MAX_COMPONENTS];
    uint32_t g_box3[EXP3_G_MAX_COMPONENTS];
    int32_t g_ref_x[EXP3_G_MAX_COMPONENTS];
    int32_t g_ref_y[EXP3_G_MAX_COMPONENTS];
    int32_t g_value_x[EXP3_G_MAX_COMPONENTS];
    int32_t g_value_y[EXP3_G_MAX_COMPONENTS];
    int32_t g_sub_x[EXP3_G_MAX_COMPONENTS];
    int32_t g_sub_y[EXP3_G_MAX_COMPONENTS];
    uint32_t g_pin_count[EXP3_G_MAX_COMPONENTS];
    uint32_t g_pin_record[EXP3_G_MAX_COMPONENTS][EXP3_G_MAX_PINS];
    int32_t g_pin_x[EXP3_G_MAX_COMPONENTS][EXP3_G_MAX_PINS];
    int32_t g_pin_y[EXP3_G_MAX_COMPONENTS][EXP3_G_MAX_PINS];
    uint32_t g_pin_link[EXP3_G_MAX_COMPONENTS][EXP3_G_MAX_PINS];
    char g_ref_text[EXP3_G_MAX_COMPONENTS][EXP3_G_REF_CHARS];
    char g_value_text[EXP3_G_MAX_COMPONENTS][EXP3_G_VALUE_CHARS];
    char g_device_name[EXP3_G_MAX_COMPONENTS][EXP3_G_DEVICE_CHARS];
    char g_pin_labels[EXP3_G_MAX_COMPONENTS][EXP3_G_MAX_PINS][EXP3_PIN_LABEL_CHARS];
    uint32_t g_wire_count;
    uint32_t g_wire_ptr[EXP3_G_MAX_WIRES];
    uint32_t g_wire_ref1[EXP3_G_MAX_WIRES];
    uint32_t g_wire_ref2[EXP3_G_MAX_WIRES];
    uint32_t g_wire_owner1[EXP3_G_MAX_WIRES];
    uint32_t g_wire_owner2[EXP3_G_MAX_WIRES];
    int32_t g_wire_x1[EXP3_G_MAX_WIRES];
    int32_t g_wire_y1[EXP3_G_MAX_WIRES];
    int32_t g_wire_x2[EXP3_G_MAX_WIRES];
    int32_t g_wire_y2[EXP3_G_MAX_WIRES];
    uint32_t g_wire_route_ptr[EXP3_G_MAX_WIRES];
    uint32_t g_wire_route_last[EXP3_G_MAX_WIRES];
    uint32_t g_wire_kind[EXP3_G_MAX_WIRES];
    uint32_t g_wire_vtable_rva[EXP3_G_MAX_WIRES];
    /* Generic write-call evidence. */
    uint32_t g_op_requested;
    uint32_t g_op_called;
    int32_t g_wire_count_before;
    int32_t g_wire_count_after;
    uint32_t g_draw_result;
    uint32_t g_create_box0;
    uint32_t g_create_box1;
    uint32_t g_create_box2;
    uint32_t g_create_box3;
    uint32_t g_new_pending;
    uint32_t g_new_vtable_rva;
    uint32_t g_hide_before;
    uint32_t g_hide_after;
    uint32_t g_hide_was_hidden;
    /* Generic inputs, copied into the target request by the Python driver. */
    int32_t g_in_x;
    int32_t g_in_y;
    uint32_t g_in_z;
    uint32_t g_in_use_library_value;
    uint32_t g_in_label_kind;
    int32_t g_in_x1;
    int32_t g_in_y1;
    int32_t g_in_x2;
    int32_t g_in_y2;
    uint32_t g_in_route_count;
    int32_t g_in_route_xy[2u * EXP3_G_MAX_ROUTE_POINTS];
    uint32_t g_in_bus_flag;
    char g_in_ref[EXP3_G_REF_CHARS];
    char g_in_device[EXP3_G_DEVICE_CHARS];
    char g_in_value[EXP3_G_VALUE_CHARS];
    uint32_t g_noncomponent_count;
    /*
     * v36 terminal experiment, appended after v32d.  These fields are evidence
     * from one guarded call to ISISAUTODRAW's analyzed +0x14 native method and
     * from reading the resulting TERMINAL through its verified RTTI/vtable.
     */
    uint32_t t_requested;
    uint32_t t_called;
    uint32_t t_function;
    uint32_t t_function_rva;
    uint32_t t_prologue;
    uint32_t t_slot_offset;
    uint32_t t_guard_checks;
    uint32_t t_box0;
    uint32_t t_box1;
    uint32_t t_box2;
    uint32_t t_box3;
    uint32_t t_count_before;
    uint32_t t_wire_count_before;
    uint32_t t_object_count_before;
    uint32_t t_walk_before;
    uint32_t t_pending_before;
    uint32_t t_count_after;
    uint32_t t_noncomponent_after;
    uint32_t t_wire_count_after;
    uint32_t t_object_count_after;
    uint32_t t_walk_after;
    uint32_t t_pending_after;
    uint32_t t_new_object;
    uint32_t t_new_vtable_rva;
    uint32_t t_new_flags;
    uint32_t t_new_cts0;
    uint32_t t_new_cts1;
    uint32_t t_new_cts2;
    uint32_t t_new_type_id;
    uint32_t t_new_symbol_ptr;
    uint32_t t_new_marker_ptr;
    uint32_t t_new_label_flags;
    int32_t t_new_label_x;
    int32_t t_new_label_y;
    uint32_t t_new_object_in_list;
    uint32_t t_inspect_fields_ok;
    char t_new_label[64];
    char t_type_name[64];
    /* v36d read-only terminal geometry getters; appended after v36c. */
    uint32_t tg_requested;
    uint32_t tg_box_called;
    uint32_t tg_box_function;
    uint32_t tg_box_function_rva;
    uint32_t tg_box0;
    uint32_t tg_box1;
    uint32_t tg_box2;
    uint32_t tg_box3;
    uint32_t tg_count_called;
    uint32_t tg_count_function;
    uint32_t tg_count_function_rva;
    int32_t tg_pin_count;
    uint32_t tg_point_called;
    uint32_t tg_point_function;
    uint32_t tg_point_function_rva;
    int32_t tg_pin_x;
    int32_t tg_pin_y;
    uint32_t tg_guard_checks;
    /*
     * v68 multi-terminal inventory (appended after v36d).  The legacy
     * single-terminal fields above are kept untouched so old evidence remains
     * decodable.  Fields below are populated only by commands 44/45.
     */
    uint32_t tt_requested;
    uint32_t tt_ok;
    uint32_t tt_terminal_count;
    uint32_t tt_dot_count;
    uint32_t tt_overflow;
    uint32_t tt_box_calls;
    uint32_t tt_count_calls;
    uint32_t tt_point_calls;
    uint32_t tt_all_boxes_ok;
    uint32_t tt_all_counts_ok;
    uint32_t tt_all_points_ok;
    uint32_t tt_guard_checks;
    uint32_t tt_object[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_vtable_rva[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_flags[EXP3_TT_MAX_TERMINALS];
    int32_t tt_cts0[EXP3_TT_MAX_TERMINALS];
    int32_t tt_cts1[EXP3_TT_MAX_TERMINALS];
    int32_t tt_cts2[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_type_id[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_symbol_ptr[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_marker_ptr[EXP3_TT_MAX_TERMINALS];
    uint32_t tt_label_flags[EXP3_TT_MAX_TERMINALS];
    int32_t tt_label_x[EXP3_TT_MAX_TERMINALS];
    int32_t tt_label_y[EXP3_TT_MAX_TERMINALS];
    int32_t tt_box0[EXP3_TT_MAX_TERMINALS];
    int32_t tt_box1[EXP3_TT_MAX_TERMINALS];
    int32_t tt_box2[EXP3_TT_MAX_TERMINALS];
    int32_t tt_box3[EXP3_TT_MAX_TERMINALS];
    int32_t tt_pin_count[EXP3_TT_MAX_TERMINALS];
    int32_t tt_pin_x[EXP3_TT_MAX_TERMINALS];
    int32_t tt_pin_y[EXP3_TT_MAX_TERMINALS];
    char tt_label[EXP3_TT_MAX_TERMINALS][EXP3_TT_LABEL_CHARS];
    /* v71 isolated ACTIVE DEVICE-PREFIX experiment. */
    uint32_t px_requested;
    uint32_t px_add_rva;
    uint32_t px_get_rva;
    uint32_t px_before_exists;
    uint32_t px_after_exists;
    char px_before[64];
    char px_after[64];
    /* v72 generator/DCLOCK native creation evidence, appended at the end. */
    uint32_t gg_requested;
    uint32_t gg_ctor_called;
    uint32_t gg_object;
    uint32_t gg_vtable_rva;
    uint32_t gg_type_id;
    int32_t gg_cts_before_x;
    int32_t gg_cts_before_y;
    uint32_t gg_cts_before_z;
    uint32_t gg_map_called;
    int32_t gg_cts_after_x;
    int32_t gg_cts_after_y;
    uint32_t gg_cts_after_z;
    uint32_t gg_list_add_called;
    uint32_t gg_list_count_after;
    uint32_t gg_list_first;
    uint32_t gg_list_last;
    uint32_t gg_list_flags_before;
    uint32_t gg_list_flags_after;
    /* v79: one manual-selection call through the registered command-50 handler.
     * These fields are appended so the historical v74 layout stays intact. */
    uint32_t gp_requested;
    uint32_t gp_called;
    uint32_t gp_guard_ok;
    uint32_t gp_editor_ptr;
    uint32_t gp_handler_ptr;
    uint32_t gp_handler_prologue;
    uint32_t gp_prop_ptr;
    uint32_t gp_dclock_count;
    uint32_t gp_selected_dclock_count;
    uint32_t gp_object;
    uint32_t gp_flags_before;
    uint32_t gp_valid_before;
    uint32_t gp_state_before;
    uint32_t gp_prop_d4_before;
    uint32_t gp_prop_d8_before;
    uint32_t gp_prop_e0_before;
    uint32_t gp_flags_after;
    uint32_t gp_valid_after;
    uint32_t gp_state_after;
    uint32_t gp_prop_d4_after;
    uint32_t gp_prop_d8_after;
    uint32_t gp_prop_e0_after;
    int32_t gp_return;
    char gp_label_before[64];
    char gp_label_after[64];
    char gp_text_before[256];
    char gp_text_after[256];
    /* v80: read-only DCLOCK pin, geometry and persisted stimulus observations.
     * These fields are appended so every historical response offset is intact. */
    uint32_t gi_requested;
    uint32_t gi_guard_ok;
    uint32_t gi_object;
    uint32_t gi_vtable_rva;
    uint32_t gi_type_id;
    uint32_t gi_flags;
    uint32_t gi_valid;
    uint32_t gi_state;
    int32_t gi_cts_x;
    int32_t gi_cts_y;
    uint32_t gi_cts_z;
    uint32_t gi_pin_slot0;
    uint32_t gi_pin_slot1;
    uint32_t gi_count_called;
    int32_t gi_pin_count;
    uint32_t gi_point_calls;
    uint32_t gi_point_returns_ok;
    int32_t gi_point0_x;
    int32_t gi_point0_y;
    int32_t gi_point1_x;
    int32_t gi_point1_y;
    uint32_t gi_label_calls;
    uint32_t gi_label0_returned;
    uint32_t gi_label1_returned;
    uint32_t gi_box_calls;
    uint32_t gi_box_returns_ok;
    int32_t gi_box0[4];
    int32_t gi_box1[4];
    int32_t gi_box2[4];
    char gi_label0[32];
    char gi_label1[32];
    char gi_text[256];
    /* v86: DCLOCK stimulus text update (frequency) evidence. */
    uint32_t gs_requested;
    uint32_t gs_guard_ok;
    uint32_t gs_called;
    uint32_t gs_object;
    uint32_t gs_flags_before;
    uint32_t gs_flags_after;
    uint32_t gs_valid_before;
    uint32_t gs_valid_after;
    uint32_t gs_state_before;
    uint32_t gs_state_after;
    uint32_t gs_len;
    char gs_text_before[256];
    char gs_text_after[256];
    /* v86: generic object/wire removal evidence and inputs. */
    uint32_t gr_requested;
    uint32_t gr_guard_ok;
    uint32_t gr_called;
    uint32_t gr_kind;
    uint32_t gr_target;
    uint32_t gr_object_count_before;
    uint32_t gr_object_count_after;
    uint32_t gr_wire_count_before;
    uint32_t gr_wire_count_after;
    uint32_t gr_links_cleared;
    uint32_t gr_still_listed;
    uint32_t gr_in_kind;
    uint32_t gr_in_target;
} EXP3_CTL_REQUEST;

typedef char exp3_assert_path_offset
    [(offsetof(EXP3_CTL_REQUEST, path) == 116) ? 1 : -1];
typedef char exp3_assert_title_offset
    [(offsetof(EXP3_CTL_REQUEST, title) == 636) ? 1 : -1];
typedef char exp3_assert_note_offset
    [(offsetof(EXP3_CTL_REQUEST, note) == 764) ? 1 : -1];
typedef char exp3_assert_old_prefix_size
    [(offsetof(EXP3_CTL_REQUEST, g_count) == 9024) ? 1 : -1];
typedef char exp3_assert_struct_size
    [(sizeof(EXP3_CTL_REQUEST) == 137296) ? 1 : -1];

typedef void (__attribute__((thiscall)) *EXP3_CREATE_DESIGN_PROJECT_FN)(
    void *project, int create_design, int create_layout, int create_firmware);
typedef int (__attribute__((thiscall)) *EXP3_SAVE_PROJECT_FN)(void *subobject, const char *path);
typedef void *(__attribute__((stdcall)) *EXP3_GET_APLNPROCESS_FN)(void);
/*
 * Full x86 thiscall ABI read from ISIS.DLL 0x1000bc00: ret 0x1c clears seven
 * stack dwords.  They are the four documented scalar args (the first is the
 * hidden 16-byte BOX result buffer) followed by the 12 raw bytes copied into
 * the new COMPONENT's base fields at +0x2c..+0x37.  We pass the latter as three
 * zero dwords; declaring them separately matches how the callee pops them.
 */
typedef uint32_t *(__attribute__((thiscall)) *EXP3_CREATE_ONE_FN)(
    void *autodraw,
    uint32_t *box_out,
    const char *reference,
    const char *value,
    const char *device_name,
    uint32_t base0,
    uint32_t base1,
    uint32_t base2);
/*
 * The generator path is separate from COMPONENT/ACTIVECOMPONENT.  For the
 * installed DLL, RVA 0x7a230 is GENERATOR::GENERATOR(uint type_id) with the
 * object supplied in ECX, RVA 0x7bd70 is its virtual map(CTS, flags) slot,
 * RVA 0x5ff40 is DLIST_BASE::addtotail/addtohead(object, mode), and RVA
 * 0x8daea is the cdecl operator-new thunk used by the native loader.
 */
typedef void *(__attribute__((cdecl)) *EXP3_NATIVE_ALLOC_FN)(uint32_t size);
typedef void *(__attribute__((thiscall)) *EXP3_GENERATOR_NEW_FN)(
    void *self, const uint32_t *initial_cts, const char *selector_keyword);
typedef char *(__attribute__((thiscall)) *EXP3_GENERATOR_INSTANCE_FN)(
    void *property_interface, const char *key);
typedef void (__attribute__((thiscall)) *EXP3_GENERATOR_MAP_FN)(
    void *self, uint32_t x, uint32_t y, uint32_t rotation, uint32_t flags);
typedef int (__attribute__((thiscall)) *EXP3_GENERATOR_GETCTS_FN)(
    void *self, void *cts_out);
typedef int32_t *(__attribute__((thiscall)) *EXP3_GENERATOR_GETBOX_FN)(
    void *self, int32_t *box_out, int mode);
typedef struct _EXP3_GENERATOR_CTS_OBS {
    uint32_t x;
    uint32_t y;
    uint16_t z;
    uint16_t z_high;
} EXP3_GENERATOR_CTS_OBS;
typedef void (__attribute__((thiscall)) *EXP3_OBJECT_LIST_ADD_FN)(
    void *dlist, uint32_t object, uint32_t tail);
typedef void (__attribute__((thiscall)) *EXP3_LABEL_SETVISIBLE_FN)(
    void *label, int visible);
typedef int (__attribute__((thiscall)) *EXP3_LABEL_ISHIDDEN_FN)(
    const void *label);
/*
 * COMPONENT's analyzed map method takes a 12-byte CTS by value followed by a
 * flag dword and returns with ret 0x10.  A plain four-dword thiscall passes the
 * same stack layout.  The separate getter is BOX* getbounds(BOX* out,int mode),
 * with ret 8; its returned pointer is the out buffer itself.
 */
typedef void (__attribute__((thiscall)) *EXP3_COMPONENT_MAP_FN)(
    void *component, uint32_t cts0, uint32_t cts1, uint32_t cts2, uint32_t flags);
typedef uint32_t *(__attribute__((thiscall)) *EXP3_COMPONENT_GETBOX_FN)(
    void *component, uint32_t *box_out, int mode);
typedef struct _EXP3_POINT32 {
    int32_t x;
    int32_t y;
} EXP3_POINT32;
typedef int (__attribute__((thiscall)) *EXP3_COMPONENT_PINCOUNT_FN)(
    const void *component);
typedef EXP3_POINT32 *(__attribute__((thiscall)) *EXP3_COMPONENT_GETPOINT_FN)(
    void *component, EXP3_POINT32 *out, int index);
typedef const char *(__attribute__((thiscall)) *EXP3_COMPONENT_PINLABEL_FN)(
    void *component, int index);
/*
 * Read directly from ISIS.DLL 0x10009bc0 (ISISAUTODRAW primary vtable slot
 * +0x20), ending in ret 0x20.  All eight stack arguments are listed so GCC
 * emits the exact same call; the callee removes them.  route and labels are
 * NULL for one ordinary straight wire, busFlag is zero.
 */
typedef int (__attribute__((thiscall)) *EXP3_AUTODRAW_DRAW_WIRE_FN)(
    void *autodraw,
    int32_t x1,
    int32_t y1,
    int32_t x2,
    int32_t y2,
    uint32_t *route,
    uint32_t route_count,
    uint32_t bus_flag,
    void *labels);
/*
 * ISIS.DLL 0x1000c120, ISISAUTODRAW primary vtable +0x14, ends RET 0x1c.
 * Its first stack argument is a 16-byte BOX output buffer; the next two are
 * the terminal type (without the "$TER" prefix) and a label string; the last
 * four raw stack dwords are the 12-byte initial CTS (x,y,rotation) followed
 * by the terminal/port selector.  The v36 probe allows only the selector 0
 * terminal path, type "GROUND", and the guarded coordinates below.
 */
typedef uint32_t *(__attribute__((thiscall)) *EXP3_AUTODRAW_CREATE_TERMINAL_FN)(
    void *autodraw,
    uint32_t *box_out,
    const char *type_name,
    const char *label_text,
    int32_t cts_x,
    int32_t cts_y,
    uint32_t cts_rotation,
    uint32_t is_port);

static volatile LONG g_busy = 0;
static EXP3_CTL_REQUEST *volatile g_request = 0;
static HWND g_target_hwnd = 0;
static WNDPROC g_old_wndproc = 0;
static UINT g_control_msg = 0;
static HANDLE g_done_event = 0;
static volatile LONG g_was_restored = 0;

static void copy_text(char *dst, size_t cap, const char *src) {
    size_t n = 0;
    if (cap == 0) {
        return;
    }
    if (src != 0) {
        while (src[n] != '\0' && n + 1 < cap) {
            dst[n] = src[n];
            ++n;
        }
    }
    dst[n] = '\0';
}

static void set_note(EXP3_CTL_REQUEST *req, const char *text) {
    copy_text(req->note, EXP3_NOTE_CHARS, text);
}

static int text_ends_with_pdsprj(const char *path) {
    static const char suffix[] = ".pdsprj";
    size_t n = strlen(path);
    size_t i;
    if (n < sizeof(suffix) - 1) {
        return 0;
    }
    for (i = 0; i < sizeof(suffix) - 1; ++i) {
        char a = path[n - (sizeof(suffix) - 1) + i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') {
            a = (char)(a - 'A' + 'a');
        }
        if (a != b) {
            return 0;
        }
    }
    return 1;
}

static void fill_project_state(EXP3_CTL_REQUEST *req) {
    BYTE *project = (BYTE *)(uintptr_t)req->project;
    req->vtable_main_rva = *(uint32_t *)(void *)project - req->pds_module;
    req->vtable_applnproject_rva = *(uint32_t *)(void *)(project + 8) - req->pds_module;
    req->vtable_sub_rva = *(uint32_t *)(void *)(project + 0x644) - req->pds_module;
    req->cdb = *(uint32_t *)(void *)(project + 0x8fc);
    req->design_before = *(uint32_t *)(void *)(project + 0x900);
    req->graphsym_before = *(uint32_t *)(void *)(project + 0x904);
    req->layout_before = *(uint32_t *)(void *)(project + 0x908);
}

static int read_project(EXP3_CTL_REQUEST *req);

static int read_target_u32(uint32_t address, uint32_t *out) {
    uint32_t value = 0;
    SIZE_T count = 0;
    if (address < 0x10000u || out == 0) {
        return 0;
    }
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)address,
                           &value, sizeof(value), &count) ||
        count != sizeof(value)) {
        return 0;
    }
    *out = value;
    return 1;
}

static int read_target_cstr(uint32_t address, char *out, size_t cap) {
    SIZE_T count = 0;
    size_t i;
    if (address < 0x10000u || out == 0 || cap == 0) {
        return 0;
    }
    memset(out, 0, cap);
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)address,
                           out, cap - 1, &count)) {
        return 0;
    }
    out[count < cap ? count : cap - 1] = '\0';
    for (i = 0; i < cap; ++i) {
        if (out[i] == '\0') {
            return 1;
        }
    }
    out[cap - 1] = '\0';
    return 1;
}

/*
 * Read the linked list header separately from the sentinel.  v4/v5 counted
 * the sentinel itself; this helper only accepts the current one-component
 * document where the header's first and last pointers are the same non-null
 * node.  The embedded node is at object+0x10.  No target method is called.
 */
static int find_single_component(EXP3_CTL_REQUEST *req) {
    uint32_t header = 0;
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t vtable = 0;
    uint32_t component = 0;

    req->component_count_actual = 0;
    req->component_ptr = 0;
    req->component_vtable_rva = 0;
    if (!read_target_u32(req->isis_module + EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL,
                         &header) || header == 0) {
        return 0;
    }
    if (!read_target_u32(header, &first) ||
        !read_target_u32(header + 4u, &last)) {
        return 0;
    }
    if (first == 0 && last == 0) {
        return 0;
    }
    if (first == 0 || first != last || first == header ||
        (first & 3u) != 0 || first < 0x10u) {
        return 0;
    }
    component = first - 0x10u;
    if (!read_target_u32(component, &vtable)) {
        return 0;
    }
    req->component_count_actual = 1;
    req->component_ptr = component;
    req->component_vtable_rva = vtable - req->isis_module;
    return 1;
}

static int inspect_object_list(EXP3_CTL_REQUEST *req) {
    uint32_t head = 0;
    uint32_t node;
    uint32_t seen[EXP3_OBJECT_WALK_LIMIT];
    uint32_t count = 0;
    uint32_t i;

    req->object_walk_result = 0;
    if (!read_target_u32(req->isis_module + EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL, &head)) {
        req->object_walk_result = 2; /* global/head could not be read */
        return 0;
    }
    req->object_list_head = head;
    node = head;
    while (node != 0 && node != 0x10u) {
        if (count >= EXP3_OBJECT_WALK_LIMIT) {
            req->object_count = count;
            req->object_walk_result = 5; /* bounded walk reached its limit */
            return 0;
        }
        for (i = 0; i < count; ++i) {
            if (seen[i] == node) {
                req->object_count = count;
                req->object_walk_result = 4; /* cycle detected */
                return 0;
            }
        }
        if ((node & 3u) != 0 || node < 0x10000u) {
            req->object_count = count;
            req->object_walk_result = 3; /* implausible node pointer */
            return 0;
        }
        seen[count++] = node;
        if (count == 1) {
            req->first_object = node;
        }
        {
            uint32_t next = 0;
            if (!read_target_u32(node, &next)) {
                req->object_count = count;
                req->object_walk_result = 3; /* node/next link unreadable */
                return 0;
            }
            node = next;
        }
    }
    req->object_count = count;
    req->object_walk_result = 1;
    return 1;
}

/*
 * Pure inspection. This function never calls a virtual method obtained from
 * target objects and never writes target memory. If the first class/table
 * check fails, it stops without interpreting any deeper offsets.
 */
static int inspect_placement_state(EXP3_CTL_REQUEST *req) {
    HMODULE isis;
    uint32_t value = 0;
    int list_ok;

    req->isis_module = 0;
    req->design_vtable = 0;
    req->design_vtable_rva = 0;
    req->autodraw_ptr = 0;
    req->autodraw_vtable = 0;
    req->autodraw_vtable_rva = 0;
    req->autodraw_outer = 0;
    req->autodraw_outer_vtable_rva = 0;
    req->pending_component = 0;
    req->object_list_head = 0;
    req->object_count = 0;
    req->object_walk_result = 0;
    req->first_object = 0;
    req->checks = 0;
    req->isisapp_base = 0;
    req->isisapp_primary_vtable = 0;
    req->isisapp_primary_vtable_rva = 0;

    if (!read_project(req)) {
        return 0;
    }
    isis = GetModuleHandleA("ISIS.dll");
    req->isis_module = (uint32_t)(uintptr_t)isis;
    if (isis == 0) {
        req->last_error = GetLastError();
        set_note(req, "ISIS.dll is not loaded; nothing inspected");
        req->status = EXP3_STATUS_NO_ISIS;
        return 0;
    }
    req->checks |= EXP3_INSPECT_ISIS_PRESENT;
    if (req->design_before == 0) {
        set_note(req, "project has no design module pointer; nothing inspected");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    if (!read_target_u32(req->design_before, &req->design_vtable)) {
        set_note(req, "design object vtable could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->design_vtable_rva = req->design_vtable - req->isis_module;
    if (req->design_vtable_rva != EXP3_ISIS_RVA_ISISAPP_SECONDARY) {
        set_note(req, "design pointer vtable is not the analyzed ISISAPP +0x1b48 interface");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->checks |= EXP3_INSPECT_SECONDARY_VTABLE;
    if (req->design_before < EXP3_ISIS_ISISAPP_SECONDARY_OFFSET) {
        set_note(req, "secondary interface precedes plausible ISISAPP allocation");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->isisapp_base = req->design_before - EXP3_ISIS_ISISAPP_SECONDARY_OFFSET;
    if ((req->isisapp_base & 3u) != 0 ||
        !read_target_u32(req->isisapp_base, &req->isisapp_primary_vtable)) {
        set_note(req, "derived ISISAPP primary object vtable could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->isisapp_primary_vtable_rva =
        req->isisapp_primary_vtable - req->isis_module;
    if (req->isisapp_primary_vtable_rva != EXP3_ISIS_RVA_ISISAPP_VTABLE) {
        set_note(req, "derived ISISAPP base does not have the analyzed primary vtable");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->checks |= EXP3_INSPECT_PRIMARY_VTABLE;

    if (!read_target_u32(req->isisapp_base + EXP3_ISIS_ISISAPP_AUTODRAW_OFFSET,
                         &req->autodraw_ptr) ||
        req->autodraw_ptr == 0) {
        set_note(req, "ISISAPP autodraw factory pointer missing or unreadable");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    if (!read_target_u32(req->autodraw_ptr, &req->autodraw_vtable)) {
        set_note(req, "autodraw candidate vtable could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->autodraw_vtable_rva = req->autodraw_vtable - req->isis_module;
    if (req->autodraw_vtable_rva != EXP3_ISIS_RVA_AUTODRAW_VTABLE) {
        set_note(req, "autodraw candidate vtable is not ISISAUTODRAW primary vtable");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->checks |= EXP3_INSPECT_AUTODRAW_VTABLE;

    if (!read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_OUTER_OFFSET,
                         &req->autodraw_outer)) {
        set_note(req, "autodraw outer pointer could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    if (req->autodraw_outer != 0 &&
        read_target_u32(req->autodraw_outer, &value)) {
        req->autodraw_outer_vtable_rva = value - req->isis_module;
    }
    if (req->autodraw_outer == req->isisapp_base) {
        req->checks |= EXP3_INSPECT_OUTER_IS_ISISAPP;
    }
    if (!read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET,
                         &req->pending_component)) {
        set_note(req, "autodraw pending-component slot could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    if (req->pending_component == 0) {
        req->checks |= EXP3_INSPECT_PENDING_EMPTY;
    }
    list_ok = inspect_object_list(req);
    if (list_ok) {
        req->checks |= EXP3_INSPECT_OBJECT_LIST;
    }
    if (req->checks != EXP3_INSPECT_EXPECTED_CHECKS) {
        set_note(req, "ISISAUTODRAW identified, but blank-state checks did not all pass");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->status = EXP3_STATUS_OK;
    set_note(req, "ISISAPP and ISISAUTODRAW read-only identification passed; no methods called");
    return 1;
}

static int resolve_project_symbols(
    EXP3_CTL_REQUEST *req,
    EXP3_CREATE_DESIGN_PROJECT_FN *create_fn,
    EXP3_SAVE_PROJECT_FN *save_fn) {
    HMODULE pds = GetModuleHandleW(0);
    void *create_proc;
    void *save_proc;

    req->pds_module = (uint32_t)(uintptr_t)pds;
    create_proc = (void *)GetProcAddress(
        pds, "?createdesignproject@PDSPROJECT@@QAEXHHH@Z");
    save_proc = (void *)GetProcAddress(
        pds, "?save@PDSPROJECT@@UAEHPBD@Z");
    if (create_proc == 0 || save_proc == 0) {
        req->last_error = GetLastError();
        set_note(req, "GetProcAddress failed for createdesignproject or save");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    if ((uint32_t)(uintptr_t)create_proc != req->pds_module + 0x17490u ||
        (uint32_t)(uintptr_t)save_proc != req->pds_module + 0x17600u) {
        set_note(req, "export addresses do not match the analyzed PDS build");
        req->status = EXP3_STATUS_VERSION_MISMATCH;
        return 0;
    }
    *create_fn = (EXP3_CREATE_DESIGN_PROJECT_FN)create_proc;
    *save_fn = (EXP3_SAVE_PROJECT_FN)save_proc;
    return 1;
}

static int resolve_app(EXP3_CTL_REQUEST *req) {
    HMODULE appframe = GetModuleHandleA("APPFRAME.dll");
    FARPROC get_process_proc;
    EXP3_GET_APLNPROCESS_FN get_process;
    void *app;

    if (appframe == 0) {
        req->last_error = GetLastError();
        set_note(req, "APPFRAME.dll is not loaded");
        req->status = EXP3_STATUS_NO_APPFRAME;
        return 0;
    }
    req->appframe_module = (uint32_t)(uintptr_t)appframe;
    get_process_proc = GetProcAddress(
        appframe, "?getapplnprocess@@YAPAVAPPLNPROCESS@@XZ");
    if (get_process_proc == 0 ||
        (uint32_t)(uintptr_t)get_process_proc != req->appframe_module + 0x1f870u) {
        req->last_error = GetLastError();
        set_note(req, "getapplnprocess export missing or not the analyzed build");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    get_process = (EXP3_GET_APLNPROCESS_FN)get_process_proc;
    app = get_process();
    if (app == 0) {
        set_note(req, "getapplnprocess returned null");
        req->status = EXP3_STATUS_NO_APP;
        return 0;
    }
    req->app = (uint32_t)(uintptr_t)app;
    req->project = req->app + 0x1ac0u;
    return 1;
}

static int read_project(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN ignored_save = 0;
    if (!resolve_app(req)) {
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &ignored_save)) {
        return 0;
    }
    fill_project_state(req);
    /* These are RVAs.  The preferred-base VAs are 0x487ed0/0x487e68/0x487da0. */
    if (req->vtable_main_rva != 0x87ed0u ||
        req->vtable_applnproject_rva != 0x87e68u ||
        req->vtable_sub_rva != 0x87da0u) {
        set_note(req, "PDSPROJECT vtables differ from analyzed build");
        req->status = EXP3_STATUS_VERSION_MISMATCH;
        return 0;
    }
    req->status = EXP3_STATUS_OK;
    set_note(req, "project object and analyzed vtables read back");
    return 1;
}

static int create_blank_schematic(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN create_project = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS];
    DWORD normalized_len;
    char dir[EXP3_PATH_CHARS];
    char *last_sep;
    WIN32_FILE_ATTRIBUTE_DATA attributes_before;
    WIN32_FILE_ATTRIBUTE_DATA attributes_after;

    if (!read_project(req)) {
        return 0;
    }
    if (!resolve_project_symbols(req, &create_project, &save_project)) {
        return 0;
    }
    if (req->design_before != 0 || req->graphsym_before != 0 || req->layout_before != 0) {
        set_note(req, "refusing create: project already has design/layout module pointers");
        req->status = EXP3_STATUS_PREEXISTING_DOCUMENTS;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute path is required");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "GetFullPathName failed or path does not end in .pdsprj");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&attributes_before, 0, sizeof(attributes_before));
    req->file_exists_before =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_before) ? 1u : 0u;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }

    /* Public exported entry. It calls init(), then opendesign(1) for ISIS. */
    create_project((void *)(uintptr_t)req->project, 1, 0, 0);
    req->design_after = *(uint32_t *)(void *)(uintptr_t)(req->project + 0x900);
    req->graphsym_after = *(uint32_t *)(void *)(uintptr_t)(req->project + 0x904);
    req->layout_after = *(uint32_t *)(void *)(uintptr_t)(req->project + 0x908);

    /* save() is a virtual function on the PDSPROJECT secondary interface. */
    req->save_result = (uint32_t)(uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&attributes_after, 0, sizeof(attributes_after));
    req->file_exists_after =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_after) ? 1u : 0u;
    if (req->file_exists_after != 0) {
        req->file_size_low = attributes_after.nFileSizeLow;
        req->file_size_high = attributes_after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "createdesignproject returned, but PDSPROJECT::save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "save returned nonzero but the target file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    if (req->design_after == 0) {
        set_note(req, "save succeeded but the design module pointer is still null");
        req->status = EXP3_STATUS_VERSION_MISMATCH;
        return 0;
    }
    req->status = EXP3_STATUS_OK;
    set_note(req, "createdesignproject and save returned; output file exists");
    return 1;
}

/*
 * v15: read-only snapshot of one linked target component.  This trusts only
 * the previously analyzed COMPONENT layout (also shared by the larger
 * ACTIVECOMPONENT) and reads fields directly; it calls no object method and
 * writes no target memory.  Device names are inline at DEVICE+4 for the
 * installed library entries (already checked on the two RES instances).
 */
static int read_target_component_fields(EXP3_CTL_REQUEST *req, uint32_t object) {
    uint32_t vptr = 0;
    uint32_t dvptr = 0;
    uint32_t device = 0;
    uint32_t flags = 0;
    uint32_t ref_x = 0, ref_y = 0;
    uint32_t value_x = 0, value_y = 0;
    uint32_t sub_x = 0, sub_y = 0;
    uint32_t ref_label = object + EXP3_COMPONENT_REF_OFFSET;
    uint32_t value_label = object + EXP3_COMPONENT_VALUE_OFFSET;
    uint32_t sub_label = object + EXP3_COMPONENT_SUBCKT_OFFSET;

    memset(req->tgt_ref_text, 0, sizeof(req->tgt_ref_text));
    memset(req->tgt_value_text, 0, sizeof(req->tgt_value_text));
    memset(req->tgt_sub_text, 0, sizeof(req->tgt_sub_text));
    memset(req->tgt_device_name, 0, sizeof(req->tgt_device_name));
    if (!read_target_u32(object, &vptr) ||
        (vptr - req->isis_module != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         vptr - req->isis_module != EXP3_ISIS_RVA_ACTIVE_VTABLE) ||
        !read_target_u32(object + 0x26cu, &device) || device == 0 ||
        !read_target_u32(device, &dvptr) ||
        dvptr - req->isis_module != EXP3_ISIS_RVA_DEVICE_VTABLE ||
        !read_target_u32(object + 0x28u, &flags) ||
        !read_target_u32(object + 0x2cu, &req->tgt_cts0) ||
        !read_target_u32(object + 0x30u, &req->tgt_cts1) ||
        !read_target_u32(object + 0x34u, &req->tgt_cts2) ||
        !read_target_u32(object + 0x18u, &req->tgt_box0) ||
        !read_target_u32(object + 0x1cu, &req->tgt_box1) ||
        !read_target_u32(object + 0x20u, &req->tgt_box2) ||
        !read_target_u32(object + 0x24u, &req->tgt_box3) ||
        !read_target_cstr(ref_label + 4u, req->tgt_ref_text, sizeof(req->tgt_ref_text)) ||
        !read_target_cstr(value_label + 4u, req->tgt_value_text, sizeof(req->tgt_value_text)) ||
        !read_target_cstr(sub_label + 4u, req->tgt_sub_text, sizeof(req->tgt_sub_text)) ||
        !read_target_cstr(device + 4u, req->tgt_device_name, sizeof(req->tgt_device_name)) ||
        !read_target_u32(ref_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &req->tgt_ref_flags) ||
        !read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &req->tgt_value_flags) ||
        !read_target_u32(sub_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &req->tgt_sub_flags) ||
        !read_target_u32(ref_label + 0x38u, &ref_x) ||
        !read_target_u32(ref_label + 0x3cu, &ref_y) ||
        !read_target_u32(value_label + 0x38u, &value_x) ||
        !read_target_u32(value_label + 0x3cu, &value_y) ||
        !read_target_u32(sub_label + 0x38u, &sub_x) ||
        !read_target_u32(sub_label + 0x3cu, &sub_y)) {
        return 0;
    }
    req->tgt_component_count = 1;
    req->tgt_object_ptr = object;
    req->tgt_vtable_rva = vptr - req->isis_module;
    req->tgt_device_ptr = device;
    req->tgt_device_vtable_rva = dvptr - req->isis_module;
    req->tgt_object_flags = flags;
    req->tgt_ref_x = (int32_t)ref_x;
    req->tgt_ref_y = (int32_t)ref_y;
    req->tgt_value_x = (int32_t)value_x;
    req->tgt_value_y = (int32_t)value_y;
    req->tgt_sub_x = (int32_t)sub_x;
    req->tgt_sub_y = (int32_t)sub_y;
    return 1;
}

/*
 * One explicitly authorized creation experiment.  All conditions are checked
 * before the single indirect call, and no cleanup/reset/retry path exists.
 * The factory slot is obtained from the already verified ISISAUTODRAW vtable.
 */
static int create_one_and_maybe_save(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS];
    DWORD normalized_len;
    char dir[EXP3_PATH_CHARS];
    char *last_sep;
    WIN32_FILE_ATTRIBUTE_DATA attributes_before;
    WIN32_FILE_ATTRIBUTE_DATA attributes_after;
    uint32_t box[4];
    uint32_t slot_fn = 0;
    uint32_t prologue = 0;
    uint32_t value = 0;
    int object_ok = 0;
    int target_mode = (req->command == EXP3_CMD_CREATE_TARGET_ONCE);
    const char *reference = target_mode ? "U1" : "R1";

    copy_text(req->create_device, sizeof(req->create_device),
              target_mode ? "74LS00" : "RES");
    req->create_requested = 1;
    memset(box, 0, sizeof(box));
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (target_mode &&
        (req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
         req->object_count != 1 || req->pending_component != 0 ||
         find_single_component(req))) {
        set_note(req, "target creation requires a verified freshly blank schematic with no native objects or pending component; nothing called");
        req->status = EXP3_STATUS_TARGET_CREATE_MISMATCH;
        return 0;
    }
    req->create_guard_checks = req->checks;
    req->object_count_before_create = req->object_count;
    req->object_count_after_create = req->object_count;
    req->object_count_after_save = req->object_count;
    req->object_walk_after_create = req->object_walk_result;
    req->object_walk_after_save = req->object_walk_result;

    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) ||
        slot_fn == 0) {
        set_note(req, "autodraw creation slot +0xc could not be read; nothing called");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->create_function = slot_fn;
    req->create_function_rva = slot_fn - req->isis_module;
    if (req->create_function_rva != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue)) {
        set_note(req, "creation slot does not match analyzed RVA or prologue unreadable; nothing called");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    req->create_prologue = prologue;
    if (prologue != 0x6aec8b55u) {
        set_note(req, "autodraw creation function prologue differs; nothing called");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }

    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing called");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing called");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&attributes_before, 0, sizeof(attributes_before));
    req->file_exists_before =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_before) ? 1u : 0u;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing called");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing called");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before creation; nothing called");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }

    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    req->create_called = 1;
    /*
     * Single call.  Ordinary create-one keeps its proven RES/R1 path.  The new
     * target command asks the same installed library resolver for 74LS00 and
     * an explicit U1 designation; null keeps the library VALUE unchanged.
     */
    create_one((void *)(uintptr_t)req->autodraw_ptr, box,
               reference, (const char *)0, req->create_device, 0u, 0u, 0u);
    req->create_box0 = box[0];
    req->create_box1 = box[1];
    req->create_box2 = box[2];
    req->create_box3 = box[3];

    if (!read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET,
                         &req->pending_after_create)) {
        set_note(req, "factory returned, but pending-object slot could not be read");
        req->status = EXP3_STATUS_PLACEMENT_MISMATCH;
        return 0;
    }
    if (req->pending_after_create != 0 &&
        read_target_u32(req->pending_after_create, &req->pending_after_vtable)) {
        req->pending_after_vtable_rva = req->pending_after_vtable - req->isis_module;
        if (read_target_u32(req->pending_after_create + 0x26cu,
                            &req->created_device_ptr) &&
            req->created_device_ptr != 0) {
            if (read_target_u32(req->created_device_ptr,
                                &req->created_device_vtable)) {
                req->created_device_vtable_rva =
                    req->created_device_vtable - req->isis_module;
            }
        }
        (void)read_target_u32(req->pending_after_create + 0x28u,
                              &req->created_object_flags);
    }
    if (inspect_object_list(req)) {
        req->object_count_after_create = req->object_count;
        req->object_walk_after_create = req->object_walk_result;
    } else {
        req->object_count_after_create = req->object_count;
        req->object_walk_after_create = req->object_walk_result;
    }
    object_ok =
        req->pending_after_create != 0 &&
        (req->pending_after_vtable_rva == EXP3_ISIS_RVA_COMPONENT_VTABLE ||
         req->pending_after_vtable_rva == EXP3_ISIS_RVA_ACTIVE_VTABLE) &&
        req->created_device_ptr != 0 &&
        req->created_device_vtable_rva == EXP3_ISIS_RVA_DEVICE_VTABLE;
    if (!object_ok) {
        set_note(req, "factory returned but no verified new native component was found");
        req->status = EXP3_STATUS_CREATE_NO_OBJECT;
        return 0;
    }
    if (target_mode) {
        if (!read_target_component_fields(req, req->pending_after_create) ||
            req->object_count_after_create != 2 ||
            !find_single_component(req) ||
            req->component_ptr != req->pending_after_create ||
            strcmp(req->tgt_device_name, "74LS00") != 0 ||
            strcmp(req->tgt_ref_text, "U1") != 0) {
            set_note(req, "factory call returned, but the linked target object/device/name did not read back as the requested 74LS00 U1; do not save");
            req->status = EXP3_STATUS_TARGET_CREATE_MISMATCH;
            return 0;
        }
    }

    if (!resolve_project_symbols(req, &ignored_create, &save_project)) {
        return 0;
    }
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&attributes_after, 0, sizeof(attributes_after));
    req->file_exists_after =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_after) ? 1u : 0u;
    if (req->file_exists_after != 0) {
        req->file_size_low = attributes_after.nFileSizeLow;
        req->file_size_high = attributes_after.nFileSizeHigh;
    }
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET,
                          &req->pending_after_save);
    (void)inspect_object_list(req);
    req->object_count_after_save = req->object_count;
    req->object_walk_after_save = req->object_walk_result;
    if (req->save_result == 0) {
        set_note(req, "one component was created and read back, but native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "native save returned nonzero but output file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req,
             target_mode
                 ? "one 74LS00 U1 creation call returned; linked object, device name and save file read back"
                 : "one RES creation call returned; pending object and save file read back");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v7: call the real exported PRIMS.DLL LABEL::setvisible on the VALUE label
 * (COMPONENT+0xbc) of the single COMPONENT in the currently loaded document.
 * The adjacent labels are checked first so we never write through a guessed
 * offset: R1 is visible, 10k is visible, and the RES subckt label is hidden.
 * This function changes visibility only; save is a separate command.
 */
static __attribute__((noinline)) int hide_value_visibility(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0;
    FARPROC proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t reference_label = 0;
    uint32_t value_label = 0;
    uint32_t subckt_label = 0;
    uint32_t prologue = 0;
    uint32_t hidden_prologue = 0;
    uint32_t ref_before = 0;
    uint32_t val_before = 0;
    uint32_t sub_before = 0;
    uint32_t ref_after = 0;
    uint32_t sub_after = 0;
    uint32_t flags = 0;
    uint32_t hidden = 0;

    req->hide_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (!find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE) {
        set_note(req, "current document is not the expected single COMPONENT; no label changed");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    reference_label = req->component_ptr + EXP3_COMPONENT_REF_OFFSET;
    value_label = req->component_ptr + EXP3_COMPONENT_VALUE_OFFSET;
    subckt_label = req->component_ptr + EXP3_COMPONENT_SUBCKT_OFFSET;
    req->value_label_ptr = value_label;

    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        set_note(req, "PRIMS.dll is not loaded; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0) {
        req->last_error = GetLastError();
        set_note(req, "LABEL visibility exports missing; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    req->setvisible_function = (uint32_t)(uintptr_t)proc_setvisible;
    req->setvisible_function_rva = req->setvisible_function - req->prims_module;
    req->ishidden_function = (uint32_t)(uintptr_t)proc_ishidden;
    req->ishidden_function_rva = req->ishidden_function - req->prims_module;
    if (req->setvisible_function_rva != EXP3_PRIMS_RVA_SETVISIBLE ||
        req->ishidden_function_rva != EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32(req->setvisible_function, &prologue) ||
        !read_target_u32(req->ishidden_function, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "LABEL export addresses/prologues differ from analyzed PRIMS build; no label changed");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    req->setvisible_prologue = prologue;
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)req->setvisible_function;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)req->ishidden_function;

    if (!read_target_cstr(value_label + 4u, req->value_text_before,
                          sizeof(req->value_text_before)) ||
        strcmp(req->value_text_before, "10k") != 0 ||
        !read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags)) {
        set_note(req, "VALUE label/string did not match the analyzed 10k label; no label changed");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    req->value_flags_before = flags;
    ref_before = (uint32_t)is_hidden((void *)(uintptr_t)reference_label);
    val_before = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    sub_before = (uint32_t)is_hidden((void *)(uintptr_t)subckt_label);
    req->reference_hidden_before = ref_before;
    req->value_hidden_before = val_before;
    req->subckt_hidden_before = sub_before;
    if (ref_before != 0 || val_before != 0 || sub_before == 0 ||
        (flags & 1u) == 0) {
        set_note(req, "LABEL visibility pre-state differed from R1 visible / 10k visible / RES hidden; no change");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }

    req->hide_called = 1;
    set_visible((void *)(uintptr_t)value_label, 0);

    if (!read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        !read_target_cstr(value_label + 4u, req->value_text_after,
                          sizeof(req->value_text_after))) {
        set_note(req, "setvisible returned, but VALUE label readback failed");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    req->value_flags_after = flags;
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->value_hidden_after = hidden;
    ref_after = (uint32_t)is_hidden((void *)(uintptr_t)reference_label);
    sub_after = (uint32_t)is_hidden((void *)(uintptr_t)subckt_label);
    req->redraw_attempted = 1;
    req->redraw_result =
        InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;
    if (hidden == 0 || (flags & 1u) != 0 ||
        strcmp(req->value_text_after, "10k") != 0 ||
        ref_after != 0 || sub_after == 0) {
        set_note(req, "LABEL visibility readback did not become hidden/unchanged as expected");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    set_note(req, "LABEL::setvisible(value,0) returned; 10k text preserved and hidden flag set");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* Save the already-hidden current document to a new absolute path, no overwrite. */
static int save_copy_to_new_path(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS];
    DWORD normalized_len;
    char dir[EXP3_PATH_CHARS];
    char *last_sep;
    WIN32_FILE_ATTRIBUTE_DATA attributes_before;
    WIN32_FILE_ATTRIBUTE_DATA attributes_after;
    uint32_t flags = 0;

    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (!find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(req->component_ptr + EXP3_COMPONENT_VALUE_OFFSET +
                             EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        (flags & 1u) != 0 ||
        !read_target_cstr(req->component_ptr + EXP3_COMPONENT_VALUE_OFFSET + 4u,
                          req->value_text_before, sizeof(req->value_text_before)) ||
        strcmp(req->value_text_before, "10k") != 0) {
        set_note(req, "VALUE is not in the verified hidden state; nothing saved");
        req->status = EXP3_STATUS_HIDE_MISMATCH;
        return 0;
    }
    req->value_label_ptr = req->component_ptr + EXP3_COMPONENT_VALUE_OFFSET;
    req->value_flags_before = flags;
    req->value_hidden_before = 1;

    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&attributes_before, 0, sizeof(attributes_before));
    req->file_exists_before =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) {
        return 0;
    }
    req->save_copy_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&attributes_after, 0, sizeof(attributes_after));
    req->file_exists_after =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = attributes_after.nFileSizeLow;
        req->file_size_high = attributes_after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "native save-copy returned 0 after hiding VALUE");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "native save-copy returned nonzero but output file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the hidden-VALUE document to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v8: one pure-translation call into COMPONENT's native coordinate map.
 * This is the analyzed virtual method at primary-vtable slot +0x54.
 * The 12-byte CTS argument is reset/identity in its last two fields plus the
 * requested x/y offset; the trailing flags argument is zero so the existing
 * label mapping branch runs without marker-relative repositioning.
 * No object field is written directly.  Only one call is made and there is no
 * retry path.  The separate getter is read-only geometry inspection.
 */
static __attribute__((noinline)) int map_one_component_translate(EXP3_CTL_REQUEST *req) {
    EXP3_COMPONENT_MAP_FN map_component = 0;
    EXP3_COMPONENT_GETBOX_FN get_box = 0;
    uint32_t vptr = 0;
    uint32_t map_fn = 0;
    uint32_t getter_fn = 0;
    uint32_t prologue = 0;
    uint32_t getter_prologue = 0;
    uint32_t ref_label = 0;
    uint32_t value_label = 0;
    uint32_t sub_label = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t ux;
    uint32_t uy;
    int moved_ok = 1;

    req->map_requested = 1;
    req->map_called = 0;
    req->map_getter_called = 0;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (!find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE) {
        set_note(req, "current document is not the single analyzed COMPONENT; nothing mapped");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    if ((req->map_dx == 0 && req->map_dy == 0) ||
        req->map_dx < -10000000 || req->map_dx > 10000000 ||
        req->map_dy < -10000000 || req->map_dy > 10000000) {
        set_note(req, "translation must be nonzero and within the analyzed small-step bound");
        req->status = EXP3_STATUS_MAP_NO_CHANGE;
        return 0;
    }
    if (!read_target_u32(req->component_ptr, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &map_fn) ||
        !read_target_u32(map_fn, &prologue) ||
        map_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_MAP ||
        prologue != 0xf3ec8b55u) {
        set_note(req, "COMPONENT map slot or prologue differs from the analyzed build; nothing called");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    if (!read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
        !read_target_u32(getter_fn, &getter_prologue) ||
        getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
        getter_prologue != 0x8bec8b55u) {
        set_note(req, "COMPONENT bounds getter differs from the analyzed build; nothing called");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    req->map_slot_offset = EXP3_ISIS_COMPONENT_MAP_SLOT;
    req->map_function = map_fn;
    req->map_function_rva = map_fn - req->isis_module;
    req->map_prologue = prologue;
    req->map_getter_function = getter_fn;
    req->map_getter_rva = getter_fn - req->isis_module;
    req->map_getter_prologue = getter_prologue;
    ref_label = req->component_ptr + EXP3_COMPONENT_REF_OFFSET;
    value_label = req->component_ptr + EXP3_COMPONENT_VALUE_OFFSET;
    sub_label = req->component_ptr + EXP3_COMPONENT_SUBCKT_OFFSET;

    if (!read_target_u32(req->component_ptr + 0x18, &req->map_raw_box0_before) ||
        !read_target_u32(req->component_ptr + 0x1c, &req->map_raw_box1_before) ||
        !read_target_u32(req->component_ptr + 0x20, &req->map_raw_box2_before) ||
        !read_target_u32(req->component_ptr + 0x24, &req->map_raw_box3_before) ||
        !read_target_u32(req->component_ptr + 0x2c, &req->map_cts0_before) ||
        !read_target_u32(req->component_ptr + 0x30, &req->map_cts1_before) ||
        !read_target_u32(req->component_ptr + 0x34, &req->map_cts2_before) ||
        !read_target_u32(ref_label + 0x38, &req->map_ref_x_before) ||
        !read_target_u32(ref_label + 0x3c, &req->map_ref_y_before) ||
        !read_target_u32(value_label + 0x38, &req->map_value_x_before) ||
        !read_target_u32(value_label + 0x3c, &req->map_value_y_before) ||
        !read_target_u32(ref_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_ref_flags_before) ||
        !read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_value_flags_before) ||
        !read_target_u32(sub_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_sub_flags_before) ||
        !read_target_cstr(ref_label + 4u, req->map_ref_text_before,
                          sizeof(req->map_ref_text_before)) ||
        !read_target_cstr(value_label + 4u, req->value_text_before,
                          sizeof(req->value_text_before))) {
        set_note(req, "could not read the complete pre-map geometry/label snapshot; nothing called");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    if ((req->map_ref_flags_before & 1u) == 0 ||
        (req->map_value_flags_before & 1u) != 0 ||
        (req->map_sub_flags_before & 1u) != 0 ||
        strcmp(req->map_ref_text_before, "R1") != 0 ||
        strcmp(req->value_text_before, "10k") != 0 ||
        req->map_cts0_before != 0 || req->map_cts1_before != 0 ||
        req->map_cts2_before != 0) {
        set_note(req, "pre-map state is not R1 visible / VALUE+subckt hidden / identity CTS; nothing called");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }

    map_component = (EXP3_COMPONENT_MAP_FN)(uintptr_t)map_fn;
    get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
    ux = (uint32_t)req->map_dx;
    uy = (uint32_t)req->map_dy;
    req->map_called = 1;
    map_component((void *)(uintptr_t)req->component_ptr, ux, uy, 0u, 0u);

    if (!read_target_u32(req->component_ptr + 0x18, &req->map_raw_box0_after) ||
        !read_target_u32(req->component_ptr + 0x1c, &req->map_raw_box1_after) ||
        !read_target_u32(req->component_ptr + 0x20, &req->map_raw_box2_after) ||
        !read_target_u32(req->component_ptr + 0x24, &req->map_raw_box3_after) ||
        !read_target_u32(req->component_ptr + 0x2c, &req->map_cts0_after) ||
        !read_target_u32(req->component_ptr + 0x30, &req->map_cts1_after) ||
        !read_target_u32(req->component_ptr + 0x34, &req->map_cts2_after) ||
        !read_target_u32(ref_label + 0x38, &req->map_ref_x_after) ||
        !read_target_u32(ref_label + 0x3c, &req->map_ref_y_after) ||
        !read_target_u32(value_label + 0x38, &req->map_value_x_after) ||
        !read_target_u32(value_label + 0x3c, &req->map_value_y_after) ||
        !read_target_u32(ref_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_ref_flags_after) ||
        !read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_value_flags_after) ||
        !read_target_u32(sub_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_sub_flags_after) ||
        !read_target_cstr(ref_label + 4u, req->map_ref_text_after,
                          sizeof(req->map_ref_text_after)) ||
        !read_target_cstr(value_label + 4u, req->value_text_after,
                          sizeof(req->value_text_after))) {
        set_note(req, "native map returned, but post-map geometry/label readback failed");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    req->map_getter_called = 1;
    (void)get_box((void *)(uintptr_t)req->component_ptr, box, 0);
    req->map_getter_box0 = box[0];
    req->map_getter_box1 = box[1];
    req->map_getter_box2 = box[2];
    req->map_getter_box3 = box[3];
    req->map_redraw_attempted = 1;
    req->map_redraw_result =
        InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;

    moved_ok =
        req->map_cts0_after == req->map_cts0_before + ux &&
        req->map_cts1_after == req->map_cts1_before + uy &&
        req->map_cts2_after == req->map_cts2_before &&
        req->map_ref_x_after == req->map_ref_x_before + ux &&
        req->map_ref_y_after == req->map_ref_y_before + uy &&
        req->map_value_x_after == req->map_value_x_before + ux &&
        req->map_value_y_after == req->map_value_y_before + uy &&
        ((req->map_ref_flags_before ^ req->map_ref_flags_after) & 1u) == 0 &&
        ((req->map_value_flags_before ^ req->map_value_flags_after) & 1u) == 0 &&
        ((req->map_sub_flags_before ^ req->map_sub_flags_after) & 1u) == 0 &&
        strcmp(req->map_ref_text_before, req->map_ref_text_after) == 0 &&
        strcmp(req->value_text_before, req->value_text_after) == 0 &&
        req->map_getter_box0 == req->map_raw_box0_before + ux &&
        req->map_getter_box1 == req->map_raw_box1_before + uy &&
        req->map_getter_box2 == req->map_raw_box2_before + ux &&
        req->map_getter_box3 == req->map_raw_box3_before + uy;
    if (!moved_ok) {
        set_note(req, "native map returned, but translated geometry or preserved label state did not read back");
        req->status = EXP3_STATUS_MAP_MISMATCH;
        return 0;
    }
    set_note(req, "COMPONENT map returned; CTS, reference/value origins and bounds shifted; visibility and text preserved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v9 helpers.  The document already has a freshly created pending component,
 * so inspect_placement_state's blank-document pending-empty condition cannot
 * be used after creation.  These helpers only read the project, linked-list
 * nodes and component fields; mutation happens solely in the three commands
 * below through the already analyzed native calls.
 */
static int r2_prepare_loaded_document(EXP3_CTL_REQUEST *req) {
    HMODULE isis;

    if (!read_project(req)) {
        return 0;
    }
    isis = GetModuleHandleA("ISIS.dll");
    req->isis_module = (uint32_t)(uintptr_t)isis;
    if (isis == 0) {
        req->last_error = GetLastError();
        set_note(req, "ISIS.dll is not loaded; nothing changed");
        req->status = EXP3_STATUS_NO_ISIS;
        return 0;
    }
    return 1;
}

/*
 * Walk real nodes only.  The header's first DWORD is the first node, each
 * node's first DWORD is the next node (zero terminates), and node=object+0x10.
 * Every listed object must currently be a COMPONENT.  The old inspection
 * counter includes the header and is not used here as an object count.
 */
static int r2_collect_components(
    EXP3_CTL_REQUEST *req, uint32_t *objects, uint32_t capacity,
    uint32_t *count_out, uint32_t *first_node_out, uint32_t *last_node_out) {
    uint32_t header = 0;
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t node = 0;
    uint32_t next = 0;
    uint32_t object = 0;
    uint32_t vtable = 0;
    uint32_t last_seen = 0;
    uint32_t count = 0;

    *count_out = 0;
    *first_node_out = 0;
    *last_node_out = 0;
    if (req->isis_module == 0 ||
        !read_target_u32(req->isis_module + EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL, &header) ||
        header == 0 ||
        !read_target_u32(header, &first) || !read_target_u32(header + 4u, &last)) {
        return 0;
    }
    *first_node_out = first;
    *last_node_out = last;
    if (first == 0) {
        return last == 0;
    }
    node = first;
    while (node != 0) {
        if (count >= capacity || node == header || node < 0x20u || (node & 3u) != 0) {
            return 0;
        }
        object = node - 0x10u;
        if (!read_target_u32(object, &vtable) ||
            vtable != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE) {
            return 0;
        }
        objects[count++] = object;
        last_seen = node;
        if (!read_target_u32(node, &next) || (next != 0 && next == node)) {
            return 0;
        }
        node = next;
    }
    if (last_seen != last) {
        return 0;
    }
    *count_out = count;
    return 1;
}

static int r2_read_ref_text(uint32_t object, char *out, size_t cap) {
    return read_target_cstr(object + EXP3_COMPONENT_REF_OFFSET + 4u, out, cap);
}

/* Existing R1 must be the previously verified shifted, hidden-VALUE object. */
static int r2_verify_existing_r1(EXP3_CTL_REQUEST *req, uint32_t object) {
    uint32_t c0 = 0, c1 = 0, c2 = 0;
    uint32_t ref_flags = 0, value_flags = 0, sub_flags = 0;
    char ref_text[16] = {0};
    char value_text[32] = {0};

    if (!read_target_u32(object + 0x2c, &c0) ||
        !read_target_u32(object + 0x30, &c1) ||
        !read_target_u32(object + 0x34, &c2) ||
        c0 != 2500000u || c1 != 0 || c2 != 0) {
        return 0;
    }
    if (!r2_read_ref_text(object, ref_text, sizeof(ref_text)) ||
        strcmp(ref_text, "R1") != 0 ||
        !read_target_u32(object + EXP3_COMPONENT_REF_OFFSET +
                             EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &ref_flags) ||
        (ref_flags & 1u) == 0 ||
        !read_target_cstr(object + EXP3_COMPONENT_VALUE_OFFSET + 4u,
                          value_text, sizeof(value_text)) ||
        strcmp(value_text, "10k") != 0 ||
        !read_target_u32(object + EXP3_COMPONENT_VALUE_OFFSET +
                             EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &value_flags) ||
        (value_flags & 1u) != 0 ||
        !read_target_u32(object + EXP3_COMPONENT_SUBCKT_OFFSET +
                             EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &sub_flags) ||
        (sub_flags & 1u) != 0) {
        return 0;
    }
    return 1;
}

static int r2_find_pair(EXP3_CTL_REQUEST *req, uint32_t *r1_out, uint32_t *r2_out) {
    uint32_t objects[8] = {0};
    uint32_t count = 0;
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t r1 = 0;
    uint32_t r2 = 0;
    uint32_t i;
    char text[16];

    if (!r2_prepare_loaded_document(req)) {
        return 0;
    }
    if (!r2_collect_components(req, objects, 8, &count, &first, &last) || count != 2) {
        set_note(req, "document is not exactly two verified COMPONENT nodes; nothing changed");
        req->status = EXP3_STATUS_R2_STATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < count; ++i) {
        if (!r2_read_ref_text(objects[i], text, sizeof(text))) {
            req->status = EXP3_STATUS_R2_STATE_MISMATCH;
            return 0;
        }
        if (strcmp(text, "R1") == 0 && r1 == 0) {
            r1 = objects[i];
        } else if (strcmp(text, "R2") == 0 && r2 == 0) {
            r2 = objects[i];
        }
    }
    if (r1 == 0 || r2 == 0 || r1 == r2) {
        set_note(req, "the two verified COMPONENT objects are not the expected R1 and R2; nothing changed");
        req->status = EXP3_STATUS_R2_STATE_MISMATCH;
        return 0;
    }
    req->r2_old_ptr = r1;
    req->r2_new_ptr = r2;
    req->r2_list_count_after = count;
    req->r2_header_first_after = first;
    req->r2_header_last_after = last;
    *r1_out = r1;
    *r2_out = r2;
    return 1;
}

/* Both components must have reference-only visibility and preserved 10k data. */
static int r2_verify_both_hidden(EXP3_CTL_REQUEST *req, uint32_t r1, uint32_t r2) {
    uint32_t objects[2] = {r1, r2};
    uint32_t i;
    const char *expected_ref[2] = {"R1", "R2"};

    for (i = 0; i < 2; ++i) {
        uint32_t o = objects[i];
        uint32_t ref_flags = 0, value_flags = 0, sub_flags = 0;
        char ref_text[16] = {0};
        char value_text[32] = {0};

        if (!r2_read_ref_text(o, ref_text, sizeof(ref_text)) ||
            strcmp(ref_text, expected_ref[i]) != 0 ||
            !read_target_u32(o + EXP3_COMPONENT_REF_OFFSET +
                                 EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &ref_flags) ||
            (ref_flags & 1u) == 0 ||
            !read_target_cstr(o + EXP3_COMPONENT_VALUE_OFFSET + 4u,
                              value_text, sizeof(value_text)) ||
            strcmp(value_text, "10k") != 0 ||
            !read_target_u32(o + EXP3_COMPONENT_VALUE_OFFSET +
                                 EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &value_flags) ||
            (value_flags & 1u) != 0 ||
            !read_target_u32(o + EXP3_COMPONENT_SUBCKT_OFFSET +
                                 EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &sub_flags) ||
            (sub_flags & 1u) != 0) {
            return 0;
        }
    }
    return r2_verify_existing_r1(req, r1);
}

/*
 * v9 command 8: one guarded factory call with explicit reference R2.  It does
 * not save and does not hide anything by itself.  The only new write is the
 * previously proven ISISAUTODRAW +0xc creation slot; no reset/retry/delete.
 */
static __attribute__((noinline)) int create_r2_once(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    EXP3_COMPONENT_GETBOX_FN get_box = 0;
    uint32_t slot_fn = 0;
    uint32_t getter_fn = 0;
    uint32_t prologue = 0;
    uint32_t getter_prologue = 0;
    uint32_t objects[8] = {0};
    uint32_t count_before = 0;
    uint32_t count_after = 0;
    uint32_t first_before = 0, last_before = 0;
    uint32_t first_after = 0, last_after = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t new_box[4] = {0, 0, 0, 0};
    uint32_t pending = 0;
    uint32_t vptr = 0;
    uint32_t vtable_rva = 0;
    uint32_t device = 0;
    uint32_t device_vtable = 0;
    uint32_t flags = 0;
    uint32_t old_found = 0;
    uint32_t new_found = 0;
    uint32_t i;
    uint32_t ref_label, value_label, sub_label;
    uint32_t label_flags;
    uint32_t cts0 = 0, cts1 = 0, cts2 = 0;

    req->r2_create_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    req->r2_create_guard_checks = req->checks;
    if (!find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !r2_verify_existing_r1(req, req->component_ptr)) {
        set_note(req, "pre-create document is not the verified single shifted R1 with hidden VALUE; nothing called");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_old_ptr = req->component_ptr;
    req->r2_pending_ptr = req->pending_component;
    if (req->pending_component != 0 ||
        !r2_collect_components(req, objects, 8, &count_before, &first_before, &last_before) ||
        count_before != 1 || objects[0] != req->r2_old_ptr) {
        set_note(req, "pre-create pending/list state differs from one verified R1; nothing called");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_list_count_before = count_before;
    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        !read_target_u32(slot_fn, &prologue) ||
        slot_fn != req->isis_module + EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        prologue != 0x6aec8b55u) {
        set_note(req, "ISISAUTODRAW creation slot differs from analyzed build; nothing called");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_create_function = slot_fn;
    req->r2_create_function_rva = slot_fn - req->isis_module;
    req->r2_create_prologue = prologue;

    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    req->r2_create_called = 1;
    create_one((void *)(uintptr_t)req->autodraw_ptr, box,
               "R2", (const char *)0, "RES", 0u, 0u, 0u);
    req->r2_factory_box0 = box[0];
    req->r2_factory_box1 = box[1];
    req->r2_factory_box2 = box[2];
    req->r2_factory_box3 = box[3];

    if (!read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET,
                         &pending) || pending == 0 ||
        !read_target_u32(pending, &vptr)) {
        set_note(req, "factory returned but its pending object could not be read");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_pending_ptr = pending;
    req->r2_new_ptr = pending;
    vtable_rva = vptr - req->isis_module;
    req->r2_new_vtable_rva = vtable_rva;
    if (vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(pending + 0x26cu, &device) || device == 0 ||
        !read_target_u32(device, &device_vtable) ||
        device_vtable - req->isis_module != EXP3_ISIS_RVA_DEVICE_VTABLE ||
        !read_target_u32(pending + 0x28u, &flags)) {
        set_note(req, "new pending object is not the verified COMPONENT/DEVICE class");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_new_device_ptr = device;
    req->r2_new_device_vtable_rva = device_vtable - req->isis_module;
    req->r2_new_object_flags = flags;

    if (!r2_collect_components(req, objects, 8, &count_after, &first_after, &last_after) ||
        count_after != 2) {
        set_note(req, "factory returned but the document no longer reads as exactly two COMPONENT nodes");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_list_count_after = count_after;
    req->r2_header_first_after = first_after;
    req->r2_header_last_after = last_after;
    for (i = 0; i < count_after; ++i) {
        if (objects[i] == req->r2_old_ptr) old_found = 1;
        if (objects[i] == pending) new_found = 1;
    }
    if (!old_found || !new_found) {
        set_note(req, "two COMPONENT nodes exist, but not the expected old R1 plus new pending object");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }

    ref_label = pending + EXP3_COMPONENT_REF_OFFSET;
    value_label = pending + EXP3_COMPONENT_VALUE_OFFSET;
    sub_label = pending + EXP3_COMPONENT_SUBCKT_OFFSET;
    if (!read_target_u32(pending + 0x2c, &cts0) ||
        !read_target_u32(pending + 0x30, &cts1) ||
        !read_target_u32(pending + 0x34, &cts2) ||
        !read_target_cstr(ref_label + 4u, req->r2_new_ref_text, sizeof(req->r2_new_ref_text)) ||
        !read_target_cstr(value_label + 4u, req->r2_new_value_text, sizeof(req->r2_new_value_text)) ||
        !read_target_cstr(sub_label + 4u, req->r2_new_subckt_text, sizeof(req->r2_new_subckt_text)) ||
        !read_target_u32(ref_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &label_flags)) {
        set_note(req, "new COMPONENT exists in the list, but its text/CTS could not be read");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    req->r2_new_cts0 = cts0;
    req->r2_new_cts1 = cts1;
    req->r2_new_cts2 = cts2;
    req->r2_new_ref_flags = label_flags;
    if (!read_target_u32(ref_label + 0x38, &req->r2_new_ref_x) ||
        !read_target_u32(ref_label + 0x3c, &req->r2_new_ref_y) ||
        !read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &req->r2_new_value_flags) ||
        !read_target_u32(value_label + 0x38, &req->r2_new_value_x) ||
        !read_target_u32(value_label + 0x3c, &req->r2_new_value_y) ||
        !read_target_u32(sub_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &req->r2_new_subckt_flags) ||
        !read_target_u32(sub_label + 0x38, &req->r2_new_subckt_x) ||
        !read_target_u32(sub_label + 0x3c, &req->r2_new_subckt_y)) {
        set_note(req, "new COMPONENT label geometry could not be read");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }

    if (!read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
        !read_target_u32(getter_fn, &getter_prologue) ||
        getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
        getter_prologue != 0x8bec8b55u) {
        set_note(req, "new COMPONENT exists, but its bounds getter differs; no getter called");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
    (void)get_box((void *)(uintptr_t)pending, new_box, 0);
    req->r2_new_box0 = new_box[0];
    req->r2_new_box1 = new_box[1];
    req->r2_new_box2 = new_box[2];
    req->r2_new_box3 = new_box[3];
    req->r2_redraw_attempted = 1;
    req->r2_redraw_result =
        InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;

    if (strcmp(req->r2_new_ref_text, "R2") != 0 ||
        strcmp(req->r2_new_value_text, "10k") != 0 ||
        strcmp(req->r2_new_subckt_text, "RES") != 0 ||
        (req->r2_new_ref_flags & 1u) == 0 ||
        (req->r2_new_value_flags & 1u) == 0 ||
        (req->r2_new_subckt_flags & 1u) != 0) {
        set_note(req, "factory created a new linked object but its initial labels are not R2 visible / 10k visible / RES hidden");
        req->status = EXP3_STATUS_R2_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one ISISAUTODRAW call created a second verified COMPONENT (R2); list count is 2, no save yet");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v9 command 9: call exported LABEL::setvisible on R2's VALUE once. */
static __attribute__((noinline)) int hide_r2_value(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0;
    FARPROC proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t r1 = 0, r2 = 0;
    uint32_t r2_value_label = 0;
    uint32_t value_flags_before = 0, value_flags_after = 0;
    uint32_t r2_ref_before = 0, r2_ref_after = 0;
    uint32_t r2_sub_before = 0, r2_sub_after = 0;
    uint32_t r1_ref_before = 0, r1_ref_after = 0;
    uint32_t r1_value_before = 0, r1_value_after = 0;
    uint32_t hidden_before = 0, hidden_after = 0;
    uint32_t prologue = 0, hidden_prologue = 0;

    req->r2_hide_requested = 1;
    if (!r2_find_pair(req, &r1, &r2)) {
        return 0;
    }
    r2_value_label = r2 + EXP3_COMPONENT_VALUE_OFFSET;
    if (!read_target_u32(r2 + EXP3_COMPONENT_REF_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r2_ref_before) ||
        !read_target_u32(r2_value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &value_flags_before) ||
        !read_target_u32(r2 + EXP3_COMPONENT_SUBCKT_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r2_sub_before) ||
        !read_target_u32(r1 + EXP3_COMPONENT_REF_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r1_ref_before) ||
        !read_target_u32(r1 + EXP3_COMPONENT_VALUE_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r1_value_before) ||
        !r2_verify_existing_r1(req, r1) ||
        (r2_ref_before & 1u) == 0 || (value_flags_before & 1u) == 0 ||
        (r2_sub_before & 1u) != 0 ||
        !read_target_cstr(r2_value_label + 4u, req->r2_hide_value_text_before,
                          sizeof(req->r2_hide_value_text_before)) ||
        strcmp(req->r2_hide_value_text_before, "10k") != 0 ||
        (r1_ref_before & 1u) == 0 || (r1_value_before & 1u) != 0) {
        set_note(req, "R1 shifted/hidden or R2 initial label state differs; no visibility call made");
        req->status = EXP3_STATUS_R2_HIDE_MISMATCH;
        return 0;
    }
    req->r2_hide_r1_ref_flags_before = r1_ref_before;
    req->r2_hide_r1_value_flags_before = r1_value_before;
    req->r2_hide_r2_ref_flags_before = r2_ref_before;
    req->r2_hide_r2_value_flags_before = value_flags_before;
    req->r2_hide_r2_sub_flags_before = r2_sub_before;

    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0 ||
        (uint32_t)(uintptr_t)proc_setvisible - req->prims_module != EXP3_PRIMS_RVA_SETVISIBLE ||
        (uint32_t)(uintptr_t)proc_ishidden - req->prims_module != EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32((uint32_t)(uintptr_t)proc_setvisible, &prologue) ||
        !read_target_u32((uint32_t)(uintptr_t)proc_ishidden, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        req->status = EXP3_STATUS_R2_HIDE_MISMATCH;
        return 0;
    }
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)proc_setvisible;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)proc_ishidden;
    hidden_before = (uint32_t)is_hidden((void *)(uintptr_t)r2_value_label);
    req->r2_hide_r2_value_hidden_before = hidden_before;
    if (hidden_before != 0) {
        req->status = EXP3_STATUS_R2_HIDE_MISMATCH;
        return 0;
    }
    req->r2_hide_called = 1;
    set_visible((void *)(uintptr_t)r2_value_label, 0);
    if (!read_target_u32(r2_value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &value_flags_after) ||
        !read_target_u32(r2 + EXP3_COMPONENT_REF_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r2_ref_after) ||
        !read_target_u32(r2 + EXP3_COMPONENT_SUBCKT_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r2_sub_after) ||
        !read_target_u32(r1 + EXP3_COMPONENT_REF_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r1_ref_after) ||
        !read_target_u32(r1 + EXP3_COMPONENT_VALUE_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &r1_value_after) ||
        !read_target_cstr(r2_value_label + 4u, req->r2_hide_value_text_after,
                          sizeof(req->r2_hide_value_text_after))) {
        set_note(req, "native setvisible returned, but post-call label readback failed");
        req->status = EXP3_STATUS_R2_HIDE_MISMATCH;
        return 0;
    }
    hidden_after = (uint32_t)is_hidden((void *)(uintptr_t)r2_value_label);
    req->r2_hide_r2_value_hidden_after = hidden_after;
    req->r2_hide_r2_value_flags_after = value_flags_after;
    req->r2_hide_r2_ref_flags_after = r2_ref_after;
    req->r2_hide_r2_sub_flags_after = r2_sub_after;
    req->r2_hide_r1_ref_flags_after = r1_ref_after;
    req->r2_hide_r1_value_flags_after = r1_value_after;
    req->r2_hide_redraw_attempted = 1;
    req->r2_hide_redraw_result =
        InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;
    if (hidden_after == 0 || (value_flags_after & 1u) != 0 ||
        strcmp(req->r2_hide_value_text_after, "10k") != 0 ||
        ((r2_ref_before ^ r2_ref_after) & 1u) != 0 || (r2_ref_after & 1u) == 0 ||
        (r2_sub_after & 1u) != 0 ||
        ((r1_ref_before ^ r1_ref_after) & 1u) != 0 ||
        ((r1_value_before ^ r1_value_after) & 1u) != 0) {
        set_note(req, "R2 VALUE did not read back hidden with text/state preserved; inspect before any save");
        req->status = EXP3_STATUS_R2_HIDE_MISMATCH;
        return 0;
    }
    set_note(req, "LABEL::setvisible(R2 VALUE,0) returned; 10k preserved, R1 and R2 references visible, values hidden");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v9 command 10: save only with exactly R1/R2 both hidden-VALUE verified. */
static __attribute__((noinline)) int save_two_copy_to_new_path(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS];
    DWORD normalized_len;
    char dir[EXP3_PATH_CHARS];
    char *last_sep;
    WIN32_FILE_ATTRIBUTE_DATA attributes_before;
    WIN32_FILE_ATTRIBUTE_DATA attributes_after;
    uint32_t r1 = 0, r2 = 0;

    req->save_two_requested = 1;
    if (!r2_find_pair(req, &r1, &r2)) {
        return 0;
    }
    if (!r2_verify_both_hidden(req, r1, r2)) {
        set_note(req, "two components exist but R1/R2 are not both reference-only with preserved 10k; nothing saved");
        req->status = EXP3_STATUS_R2_STATE_MISMATCH;
        return 0;
    }
    req->save_two_component_count = 2;
    req->save_two_r1_value_hidden = 1;
    req->save_two_r2_value_hidden = 1;
    req->r2_list_count_after = 2;

    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&attributes_before, 0, sizeof(attributes_before));
    req->file_exists_before =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) {
        return 0;
    }
    req->save_two_attempted = 1;
    req->save_copy_attempted = 1;
    req->save_two_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    req->save_result = req->save_two_result;
    memset(&attributes_after, 0, sizeof(attributes_after));
    req->file_exists_after =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = attributes_after.nFileSizeLow;
        req->file_size_high = attributes_after.nFileSizeHigh;
    }
    if (req->save_two_result == 0) {
        set_note(req, "native save of verified R1/R2 returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "native save returned nonzero but output file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save wrote the two verified COMPONENTs with only R1/R2 references visible");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v10 read-only support.  All native addresses and first machine words are
 * checked before either getter or the one draw method is called.  These
 * helpers never modify target object bytes; native getters fill only local
 * buffers, and the new linked objects may be created only by the one call in
 * draw_wire_once below.
 */
static int verify_draw_wire_entry(
    EXP3_CTL_REQUEST *req, uint32_t *function_out, uint32_t *rva_out,
    uint32_t *prologue_out) {
    uint32_t slot_fn = 0;
    uint32_t prologue = 0;
    if (req->isis_module == 0 || req->autodraw_ptr == 0 ||
        req->autodraw_vtable == 0 ||
        req->autodraw_vtable != req->isis_module + EXP3_ISIS_RVA_AUTODRAW_VTABLE ||
        !read_target_u32(req->autodraw_vtable + EXP3_ISIS_AUTODRAW_DRAW_SLOT,
                         &slot_fn) ||
        slot_fn != req->isis_module + EXP3_ISIS_RVA_AUTODRAW_DRAW_WIRE ||
        !read_target_u32(slot_fn, &prologue) ||
        prologue != 0x6aec8b55u) {
        return 0;
    }
    *function_out = slot_fn;
    *rva_out = slot_fn - req->isis_module;
    *prologue_out = prologue;
    return 1;
}

/* Walk DAT_100d2320 (a DLIST_BASE object, not a pointer variable). */
static int collect_wire_list(
    EXP3_CTL_REQUEST *req, uint32_t *wires, uint32_t capacity,
    uint32_t *count_out, uint32_t *first_node_out, uint32_t *last_node_out) {
    uint32_t first = 0;
    uint32_t last = 0;
    uint32_t node = 0;
    uint32_t next = 0;
    uint32_t vtable = 0;
    uint32_t last_seen = 0;
    uint32_t count = 0;

    *count_out = 0;
    *first_node_out = 0;
    *last_node_out = 0;
    if (req->isis_module == 0 ||
        !read_target_u32(req->isis_module + EXP3_ISIS_WIRE_LIST_GLOBAL, &node) ||
        node == 0) {
        return 0;
    }
    /*
     * DAT_100d2320 is a pointer variable.  Its value is the DLIST_BASE object;
     * the list's first/last node links live at offsets 0/4 of that object.
     * The first v10 read-only run mistook the variable address for the list
     * object and stopped in this pure guard before any getter call.
     */
    if (!read_target_u32(node, &first) || !read_target_u32(node + 4u, &last)) {
        return 0;
    }
    *first_node_out = first;
    *last_node_out = last;
    if (first == 0) {
        return last == 0;
    }
    node = first;
    while (node != 0) {
        if (count >= capacity || node < 0x20u || (node & 3u) != 0) {
            return 0;
        }
        if (!read_target_u32(node - 0x10u, &vtable) ||
            vtable != req->isis_module + EXP3_ISIS_RVA_WIRE_VTABLE ||
            !read_target_u32(node, &next) || (next != 0 && next == node)) {
            return 0;
        }
        wires[count++] = node - 0x10u;
        last_seen = node;
        node = next;
    }
    if (last_seen != last) {
        return 0;
    }
    *count_out = count;
    return 1;
}

static int collect_component_pins(
    EXP3_CTL_REQUEST *req, uint32_t component, int is_r2) {
    uint32_t vptr = 0;
    uint32_t count_fn_addr = 0;
    uint32_t point_fn_addr = 0;
    uint32_t label_fn_addr = 0;
    uint32_t prologue = 0;
    uint32_t records_base = 0;
    int32_t count;
    int32_t *xs = is_r2 ? req->pin_r2_x : req->pin_r1_x;
    int32_t *ys = is_r2 ? req->pin_r2_y : req->pin_r1_y;
    uint32_t *records = is_r2 ? req->pin_r2_record : req->pin_r1_record;
    char (*labels)[EXP3_PIN_LABEL_CHARS] =
        is_r2 ? req->pin_r2_labels : req->pin_r1_labels;
    EXP3_COMPONENT_PINCOUNT_FN count_fn;
    EXP3_COMPONENT_GETPOINT_FN point_fn;
    EXP3_COMPONENT_PINLABEL_FN label_fn;
    uint32_t i;

    if (!read_target_u32(component, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + 0x8cu, &count_fn_addr) ||
        !read_target_u32(vptr + 0x94u, &point_fn_addr) ||
        !read_target_u32(vptr + 0x98u, &label_fn_addr) ||
        count_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINCOUNT ||
        point_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETPOINT ||
        label_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINLABEL ||
        !read_target_u32(count_fn_addr, &prologue) || prologue != 0x026c818bu ||
        !read_target_u32(point_fn_addr, &prologue) || prologue != 0x8dec8b55u ||
        !read_target_u32(label_fn_addr, &prologue) || prologue != 0x53ec8b55u ||
        !read_target_u32(component + EXP3_COMPONENT_PIN_RECORD_OFFSET, &records_base) ||
        records_base == 0) {
        return 0;
    }
    if (is_r2) {
        req->pin_r2_vtable_rva = vptr - req->isis_module;
    } else {
        req->pin_r1_vtable_rva = vptr - req->isis_module;
    }
    count_fn = (EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn_addr;
    point_fn = (EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn_addr;
    label_fn = (EXP3_COMPONENT_PINLABEL_FN)(uintptr_t)label_fn_addr;
    req->pin_read_called++;
    count = count_fn((const void *)(uintptr_t)component);
    if (count != 2) {
        return 0;
    }
    if (is_r2) {
        req->pin_r2_count = (uint32_t)count;
    } else {
        req->pin_r1_count = (uint32_t)count;
    }
    for (i = 0; i < (uint32_t)count; ++i) {
        EXP3_POINT32 point;
        EXP3_POINT32 *returned;
        const char *native_label;
        memset(&point, 0, sizeof(point));
        req->pin_read_called++;
        returned = point_fn((void *)(uintptr_t)component, &point, (int)i);
        if (returned != &point) {
            return 0;
        }
        /*
         * +0x90 returns the address of a 12-byte endpoint record; its first
         * DWORD is the attached-wire slot and is expected to be zero before
         * drawing.  Store the record address itself, never dereference it as
         * a pointer to a pointer.  The earlier guard wrongly demanded the
         * empty slot's value be nonzero and stopped after one read-only
         * coordinate call, before any draw call.
         */
        records[i] = records_base + i * 0xcu;
        xs[i] = point.x;
        ys[i] = point.y;
        req->pin_read_called++;
        native_label = label_fn((void *)(uintptr_t)component, (int)i);
        if (native_label == (const char *)0 ||
            !read_target_cstr((uint32_t)(uintptr_t)native_label, labels[i],
                              EXP3_PIN_LABEL_CHARS)) {
            return 0;
        }
    }
    return 1;
}

/* v10 command 11: native getters only; fills evidence and never draws. */
static __attribute__((noinline)) int read_res_pins(EXP3_CTL_REQUEST *req) {
    uint32_t r1 = 0, r2 = 0;
    uint32_t function = 0, rva = 0, prologue = 0;
    uint32_t wires[4] = {0};
    uint32_t count = 0, first = 0, last = 0;

    req->pin_read_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (!r2_find_pair(req, &r1, &r2)) {
        return 0;
    }
    if (!r2_verify_both_hidden(req, r1, r2)) {
        set_note(req, "two components found, but their hidden-VALUE state differs; nothing called");
        req->status = EXP3_STATUS_PIN_READ_MISMATCH;
        return 0;
    }
    if (!verify_draw_wire_entry(req, &function, &rva, &prologue)) {
        set_note(req, "current ISISAUTODRAW +0x20 slot/function differs from the analyzed build; no getter called");
        req->status = EXP3_STATUS_PIN_READ_MISMATCH;
        return 0;
    }
    req->draw_wire_function = function;
    req->draw_wire_function_rva = rva;
    req->draw_wire_prologue = prologue;
    if (!collect_wire_list(req, wires, 4, &count, &first, &last)) {
        set_note(req, "native wire list did not read back as the expected analyzed list; no getter called");
        req->status = EXP3_STATUS_PIN_READ_MISMATCH;
        return 0;
    }
    req->wire_list_first_before = first;
    req->wire_list_last_before = last;
    req->wire_list_count_before = count;
    if (!collect_component_pins(req, r2, 1) ||
        !collect_component_pins(req, r1, 0)) {
        set_note(req, "native COMPONENT pin getters returned an unexpected state; read-only command stopped");
        req->status = EXP3_STATUS_PIN_READ_MISMATCH;
        return 0;
    }
    set_note(req, "read R2/R1 native pin counts, labels and coordinates; draw slot verified but not called");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v10 command 12: the one explicitly authorized draw call.  Only the native
 * draw method may allocate/register endpoints and the wire.  This function
 * writes no target bytes directly, never saves, never retries and never calls
 * a delete/reset method.
 */
static __attribute__((noinline)) int draw_wire_once(EXP3_CTL_REQUEST *req) {
    uint32_t r1 = 0, r2 = 0;
    uint32_t function = 0, rva = 0, prologue = 0;
    uint32_t wires[4] = {0};
    uint32_t count = 0, first = 0, last = 0;
    uint32_t objects[8] = {0};
    uint32_t comp_count = 0, comp_first = 0, comp_last = 0;
    uint32_t i;
    uint32_t chosen1 = 0, chosen2 = 0;
    int comp_list_ok;
    int labels_preserved;
    int route_ok = 0;
    int32_t route_points[4] = {0, 0, 0, 0};
    static const SIZE_T route_bytes = 16;
    EXP3_AUTODRAW_DRAW_WIRE_FN draw_wire;

    req->draw_wire_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (!r2_find_pair(req, &r1, &r2)) {
        return 0;
    }
    if (!r2_verify_both_hidden(req, r1, r2)) {
        set_note(req, "two components or hidden-VALUE state differ from the verified scratch; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }
    if (!verify_draw_wire_entry(req, &function, &rva, &prologue)) {
        set_note(req, "current ISISAUTODRAW +0x20 slot/function differs from the analyzed build; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }
    req->draw_wire_function = function;
    req->draw_wire_function_rva = rva;
    req->draw_wire_prologue = prologue;
    /*
     * Each driver invocation has a fresh request buffer.  Do not depend on
     * pin fields from the previous read-only request: refresh both native pin
     * lists in this request before deciding whether to issue the draw call.
     */
    if (!collect_component_pins(req, r2, 1) ||
        !collect_component_pins(req, r1, 0) ||
        req->pin_r2_count != 2 || req->pin_r1_count != 2) {
        set_note(req, "native pin readback is required before drawing; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }
    if (req->draw_wire_x1 == req->draw_wire_x2 &&
        req->draw_wire_y1 == req->draw_wire_y2) {
        set_note(req, "identical endpoints would return without creating a wire; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }
    if (!collect_wire_list(req, wires, 4, &count, &first, &last)) {
        set_note(req, "pre-draw native wire list could not be read; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }
    req->wire_list_first_before = first;
    req->wire_list_last_before = last;
    req->wire_list_count_before = count;
    if (count != 0) {
        set_note(req, "pre-draw native wire list is not empty; draw not called");
        req->status = EXP3_STATUS_WIRE_STATE_MISMATCH;
        return 0;
    }

    draw_wire = (EXP3_AUTODRAW_DRAW_WIRE_FN)(uintptr_t)function;
    req->draw_wire_called = 1;
    req->draw_wire_result = (uint32_t)(int32_t)
        draw_wire((void *)(uintptr_t)req->autodraw_ptr,
                  req->draw_wire_x1, req->draw_wire_y1,
                  req->draw_wire_x2, req->draw_wire_y2,
                  (uint32_t *)0, 0u, 0u, (void *)0);

    if (!collect_wire_list(req, wires, 4, &count, &first, &last)) {
        set_note(req, "draw returned but native wire list could not be read back; stop, do not save");
        req->status = EXP3_STATUS_WIRE_DRAW_MISMATCH;
        return 0;
    }
    req->wire_list_first_after = first;
    req->wire_list_last_after = last;
    req->wire_list_count_after = count;
    if (count != 1) {
        set_note(req, "draw returned but native wire list does not contain exactly one new WIRE; stop, do not save");
        req->status = EXP3_STATUS_WIRE_DRAW_MISMATCH;
        return 0;
    }
    req->wire_ptr = wires[0];
    if (!read_target_u32(req->wire_ptr, &req->wire_raw[0]) ||
        !ReadProcessMemory(GetCurrentProcess(),
                           (LPCVOID)(uintptr_t)req->wire_ptr,
                           req->wire_raw, sizeof(req->wire_raw),
                           (SIZE_T *)&count) ||
        count != sizeof(req->wire_raw)) {
        set_note(req, "new WIRE pointer found but its raw native fields could not be read; stop, do not save");
        req->status = EXP3_STATUS_WIRE_DRAW_MISMATCH;
        return 0;
    }
    req->wire_vtable_rva = req->wire_raw[0] - req->isis_module;
    req->wire_flags = req->wire_raw[EXP3_WIRE_FLAGS_OFFSET / 4u];
    req->wire_x1 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT1_OFFSET / 4u];
    req->wire_y1 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT1_Y_OFFSET / 4u];
    req->wire_owner1 = req->wire_raw[EXP3_WIRE_OWNER1_OFFSET / 4u];
    req->wire_ref1 = req->wire_raw[EXP3_WIRE_REF1_OFFSET / 4u];
    req->wire_x2 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT2_X_OFFSET / 4u];
    req->wire_y2 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT2_Y_OFFSET / 4u];
    req->wire_owner2 = req->wire_raw[EXP3_WIRE_OWNER2_OFFSET / 4u];
    req->wire_ref2 = req->wire_raw[EXP3_WIRE_REF2_OFFSET / 4u];
    req->wire_kind = req->wire_raw[EXP3_WIRE_KIND_OFFSET / 4u];
    req->wire_route_ptr = req->wire_raw[EXP3_WIRE_ROUTE_PTR_OFFSET / 4u];
    req->wire_route_count = req->wire_raw[EXP3_WIRE_ROUTE_COUNT_OFFSET / 4u];
    if (req->wire_ref1 != 0) {
        (void)read_target_u32(req->wire_ref1, &req->wire_ref1_first);
    }
    if (req->wire_ref2 != 0) {
        (void)read_target_u32(req->wire_ref2, &req->wire_ref2_first);
    }
    for (i = 0; i < req->pin_r2_count; ++i) {
        if (req->pin_r2_record[i] == req->wire_ref1) {
            chosen1 = i + 1u;
        }
    }
    for (i = 0; i < req->pin_r1_count; ++i) {
        if (req->pin_r1_record[i] == req->wire_ref2) {
            chosen2 = i + 1u;
        }
    }
    comp_list_ok = r2_collect_components(req, objects, 8, &comp_count,
                                         &comp_first, &comp_last);
    if (comp_list_ok) {
        req->r2_list_count_after = comp_count;
        req->r2_header_first_after = comp_first;
        req->r2_header_last_after = comp_last;
    }
    labels_preserved = r2_verify_both_hidden(req, r1, r2);
    /*
     * The native WIRE normalizes a straight wire after binding to a two-point
     * route array and stores the last valid index (1) at +0x80, so the route
     * pointer is non-null even when the caller passed route=NULL,count=0.
     * Validate that native normalization instead of demanding null/zero.
     * (After save+reload the native loader may reverse endpoint/route order;
     * this command validates the just-created in-memory object only.)
     */
    if (req->wire_route_ptr != 0 && req->wire_route_count == 1u &&
        ReadProcessMemory(GetCurrentProcess(),
                          (LPCVOID)(uintptr_t)req->wire_route_ptr,
                          route_points, route_bytes, (SIZE_T *)&count) &&
        count == route_bytes &&
        route_points[0] == req->wire_x1 && route_points[1] == req->wire_y1 &&
        route_points[2] == req->wire_x2 && route_points[3] == req->wire_y2) {
        route_ok = 1;
    }
    if (req->draw_wire_result == 0 ||
        req->wire_vtable_rva != EXP3_ISIS_RVA_WIRE_VTABLE ||
        req->wire_x1 != req->draw_wire_x1 ||
        req->wire_y1 != req->draw_wire_y1 ||
        req->wire_x2 != req->draw_wire_x2 ||
        req->wire_y2 != req->draw_wire_y2 ||
        req->wire_owner1 != r2 || req->wire_owner2 != r1 ||
        chosen1 == 0 || chosen2 == 0 ||
        req->wire_ref1 == 0 || req->wire_ref2 == 0 ||
        req->wire_ref1 == req->wire_ref2 ||
        req->wire_ref1_first != req->wire_ptr ||
        req->wire_ref2_first != req->wire_ptr ||
        req->wire_kind != 0 || !route_ok ||
        !comp_list_ok || comp_count != 2 ||
        !labels_preserved) {
        set_note(req, "draw returned and list read back, but WIRE endpoints/owners/backlinks/component state failed strict checks; stop, do not save");
        req->status = EXP3_STATUS_WIRE_DRAW_MISMATCH;
        return 0;
    }
    set_note(req, "one native draw call created/registered one WIRE between R2 pin and R1 pin with matching endpoint records; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v15 command 14: read-only check after saving/reopening the isolated target.
 * It never creates, hides, draws, invalidates or saves anything.
 */
static int inspect_target_once(EXP3_CTL_REQUEST *req) {
    req->tgt_inspect_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
        req->pending_component != 0 || req->object_count != 2 ||
        !find_single_component(req) ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 ||
        (strcmp(req->tgt_ref_text, "U1") != 0 &&
         strcmp(req->tgt_ref_text, "U1:A") != 0)) {
        set_note(req, "expected exactly one linked U1 with native device 74LS00; read-only inspection failed");
        req->status = EXP3_STATUS_TARGET_INSPECT_MISMATCH;
        return 0;
    }
    set_note(req, "read-only: one linked U1, native device name 74LS00, labels/CTS/box read back");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v18: native pin enumeration for the single 74LS00 gate.  This is the same
 * proven COMPONENT getter trio used for the two RES instances, but with the
 * real observed count recorded instead of the old RES-specific count==2.
 * It is read-only: only count/label/point getters are called.
 */
static int collect_target_pins(EXP3_CTL_REQUEST *req, uint32_t component) {
    uint32_t vptr = 0;
    uint32_t count_fn_addr = 0;
    uint32_t point_fn_addr = 0;
    uint32_t label_fn_addr = 0;
    uint32_t prologue = 0;
    uint32_t records_base = 0;
    int32_t count;
    EXP3_COMPONENT_PINCOUNT_FN count_fn;
    EXP3_COMPONENT_GETPOINT_FN point_fn;
    EXP3_COMPONENT_PINLABEL_FN label_fn;
    uint32_t i;

    req->tpin_count = 0;
    req->tpin_read_calls = 0;
    memset(req->tpin_record, 0, sizeof(req->tpin_record));
    memset(req->tpin_x, 0, sizeof(req->tpin_x));
    memset(req->tpin_y, 0, sizeof(req->tpin_y));
    memset(req->tpin_labels, 0, sizeof(req->tpin_labels));
    if (!read_target_u32(component, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + 0x8cu, &count_fn_addr) ||
        !read_target_u32(vptr + 0x94u, &point_fn_addr) ||
        !read_target_u32(vptr + 0x98u, &label_fn_addr) ||
        count_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINCOUNT ||
        point_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETPOINT ||
        label_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINLABEL ||
        !read_target_u32(count_fn_addr, &prologue) || prologue != 0x026c818bu ||
        !read_target_u32(point_fn_addr, &prologue) || prologue != 0x8dec8b55u ||
        !read_target_u32(label_fn_addr, &prologue) || prologue != 0x53ec8b55u ||
        !read_target_u32(component + EXP3_COMPONENT_PIN_RECORD_OFFSET, &records_base) ||
        records_base == 0) {
        return 0;
    }
    count_fn = (EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn_addr;
    point_fn = (EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn_addr;
    label_fn = (EXP3_COMPONENT_PINLABEL_FN)(uintptr_t)label_fn_addr;
    req->tpin_read_calls++;
    count = count_fn((const void *)(uintptr_t)component);
    if (count <= 0 || count > (int32_t)EXP3_TARGET_PIN_SLOTS_MAX) {
        return 0;
    }
    req->tpin_count = (uint32_t)count;
    for (i = 0; i < (uint32_t)count; ++i) {
        EXP3_POINT32 point;
        EXP3_POINT32 *returned;
        const char *native_label;
        memset(&point, 0, sizeof(point));
        req->tpin_read_calls++;
        returned = point_fn((void *)(uintptr_t)component, &point, (int)i);
        if (returned != &point) {
            return 0;
        }
        req->tpin_record[i] = records_base + i * 0xcu;
        req->tpin_x[i] = point.x;
        req->tpin_y[i] = point.y;
        req->tpin_read_calls++;
        native_label = label_fn((void *)(uintptr_t)component, (int)i);
        if (native_label == (const char *)0 ||
            !read_target_cstr((uint32_t)(uintptr_t)native_label,
                              req->tpin_labels[i], EXP3_PIN_LABEL_CHARS)) {
            return 0;
        }
    }
    return 1;
}

/* v18 command 15: pure readback, never changes an object. */
static int read_target_pins(EXP3_CTL_REQUEST *req) {
    req->tpin_read_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
        req->pending_component != 0 || req->object_count != 2 ||
        !find_single_component(req) ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 ||
        (strcmp(req->tgt_ref_text, "U1") != 0 &&
         strcmp(req->tgt_ref_text, "U1:A") != 0) ||
        !collect_target_pins(req, req->component_ptr)) {
        set_note(req, "read-only target pin enumeration failed a class/device/count/getter guard; no object changed");
        req->status = EXP3_STATUS_TARGET_PIN_MISMATCH;
        return 0;
    }
    set_note(req, "read-only: native 74LS00 pin count, labels, coordinates and endpoint records returned");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v18 command 16: hide only the VALUE label of the verified reopened target.
 * One exported LABEL::setvisible(value,0) call.  No retry, no save, no text
 * replacement and no other object touched.
 */
static int hide_target_value_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0;
    FARPROC proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t component = 0;
    uint32_t reference_label = 0;
    uint32_t value_label = 0;
    uint32_t subckt_label = 0;
    uint32_t prologue = 0;
    uint32_t hidden_prologue = 0;
    uint32_t ref_before = 0, val_before = 0, sub_before = 0;
    uint32_t ref_after = 0, val_after = 0, sub_after = 0;
    uint32_t flags = 0;

    req->hide_requested = 1;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
        req->pending_component != 0 || req->object_count != 2 ||
        !find_single_component(req) ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 ||
        (strcmp(req->tgt_ref_text, "U1") != 0 &&
         strcmp(req->tgt_ref_text, "U1:A") != 0)) {
        set_note(req, "current document is not the verified single 74LS00 target; no label changed");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }
    component = req->component_ptr;
    reference_label = component + EXP3_COMPONENT_REF_OFFSET;
    value_label = component + EXP3_COMPONENT_VALUE_OFFSET;
    subckt_label = component + EXP3_COMPONENT_SUBCKT_OFFSET;
    req->value_label_ptr = value_label;

    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        set_note(req, "PRIMS.dll is not loaded; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0) {
        req->last_error = GetLastError();
        set_note(req, "LABEL visibility exports missing; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    req->setvisible_function = (uint32_t)(uintptr_t)proc_setvisible;
    req->setvisible_function_rva = req->setvisible_function - req->prims_module;
    req->ishidden_function = (uint32_t)(uintptr_t)proc_ishidden;
    req->ishidden_function_rva = req->ishidden_function - req->prims_module;
    if (req->setvisible_function_rva != EXP3_PRIMS_RVA_SETVISIBLE ||
        req->ishidden_function_rva != EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32(req->setvisible_function, &prologue) ||
        !read_target_u32(req->ishidden_function, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "LABEL export addresses/prologues differ from analyzed PRIMS build; no label changed");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }
    req->setvisible_prologue = prologue;
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)req->setvisible_function;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)req->ishidden_function;

    if (!read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        !read_target_cstr(value_label + 4u, req->value_text_before,
                          sizeof(req->value_text_before)) ||
        strcmp(req->value_text_before, "74LS00") != 0 ||
        (flags & 1u) == 0) {
        set_note(req, "target VALUE is not the visible analyzed 74LS00 text; no label changed");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }
    req->value_flags_before = flags;
    ref_before = (uint32_t)is_hidden((void *)(uintptr_t)reference_label);
    val_before = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    sub_before = (uint32_t)is_hidden((void *)(uintptr_t)subckt_label);
    req->reference_hidden_before = ref_before;
    req->value_hidden_before = val_before;
    req->subckt_hidden_before = sub_before;
    if (ref_before != 0 || val_before != 0 || sub_before == 0) {
        set_note(req, "pre-state differs from target reference visible / VALUE visible / subckt hidden; no label changed");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }

    req->hide_called = 1;
    set_visible((void *)(uintptr_t)value_label, 0);

    if (!read_target_u32(value_label + EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        !read_target_cstr(value_label + 4u, req->value_text_after,
                          sizeof(req->value_text_after)) ||
        !read_target_component_fields(req, component)) {
        set_note(req, "native setvisible returned, but target label readback failed");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }
    req->value_flags_after = flags;
    val_after = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->value_hidden_after = val_after;
    ref_after = (uint32_t)is_hidden((void *)(uintptr_t)reference_label);
    sub_after = (uint32_t)is_hidden((void *)(uintptr_t)subckt_label);
    req->redraw_attempted = 1;
    req->redraw_result =
        InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;
    if (val_after == 0 || (flags & 1u) != 0 ||
        strcmp(req->value_text_after, "74LS00") != 0 ||
        ref_after != 0 || sub_after == 0 ||
        (req->tgt_ref_flags & 1u) == 0 ||
        (req->tgt_value_flags & 1u) != 0 ||
        (req->tgt_sub_flags & 1u) != 0) {
        set_note(req, "post-state did not match reference visible / VALUE text preserved but hidden / subckt hidden");
        req->status = EXP3_STATUS_TARGET_HIDE_MISMATCH;
        return 0;
    }
    set_note(req, "one native LABEL::setvisible(value,0) returned; target reference remains visible and 74LS00 data preserved hidden");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v18 command 17: save only the already readback-verified reference-only
 * 74LS00 in the current PID52632 memory to a brand-new absolute file.
 */
static int save_target_refonly_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS];
    DWORD normalized_len;
    char dir[EXP3_PATH_CHARS];
    char *last_sep;
    WIN32_FILE_ATTRIBUTE_DATA attributes_before;
    WIN32_FILE_ATTRIBUTE_DATA attributes_after;

    if (!inspect_placement_state(req)) {
        return 0;
    }
    if (req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
        req->pending_component != 0 || req->object_count != 2 ||
        !find_single_component(req) ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 ||
        (strcmp(req->tgt_ref_text, "U1") != 0 &&
         strcmp(req->tgt_ref_text, "U1:A") != 0) ||
        strcmp(req->tgt_value_text, "74LS00") != 0 ||
        (req->tgt_ref_flags & 1u) == 0 ||
        (req->tgt_value_flags & 1u) != 0 ||
        (req->tgt_sub_flags & 1u) != 0) {
        set_note(req, "target is not readback-verified reference-visible / VALUE hidden / 74LS00 text preserved; nothing saved");
        req->status = EXP3_STATUS_TARGET_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&attributes_before, 0, sizeof(attributes_before));
    req->file_exists_before =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) {
        return 0;
    }
    req->save_copy_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&attributes_after, 0, sizeof(attributes_after));
    req->file_exists_after =
        GetFileAttributesExA(req->path, GetFileExInfoStandard, &attributes_after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = attributes_after.nFileSizeLow;
        req->file_size_high = attributes_after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "one verified target reference-only native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "native save returned nonzero but target file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the verified reference-only 74LS00 target to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v19: bounded read-only walk of the real component chain.  The first node is
 * the header's first pointer; object = node - 0x10.  Verify the final node is
 * the header's last pointer and every class is the analyzed COMPONENT type.
 */
static int mg_find_components(EXP3_CTL_REQUEST *req, uint32_t expected) {
    uint32_t header = 0, first = 0, last = 0, node = 0, prior = 0;
    uint32_t count = 0, i = 0;
    req->mg_count = 0;
    if (expected == 0 || expected > EXP3_MULTI_COMPONENTS_MAX) {
        return 0;
    }
    if (!read_target_u32(req->isis_module + EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL, &header) ||
        header == 0 || !read_target_u32(header, &first) ||
        !read_target_u32(header + 4u, &last) || first == 0 || last == 0) {
        return 0;
    }
    node = first;
    while (node != 0) {
        uint32_t next = 0;
        if (count >= expected || node == header || (node & 3u) != 0 ||
            node < 0x10010u || !read_target_u32(node, &next)) {
            return 0;
        }
        prior = node;
        req->mg_object[count] = node - 0x10u;
        count++;
        node = next;
    }
    if (count != expected || prior != last) {
        req->mg_count = 0;
        return 0;
    }
    for (i = 0; i < count; ++i) {
        uint32_t vptr = 0;
        if (!read_target_u32(req->mg_object[i], &vptr)) {
            req->mg_count = 0;
            return 0;
        }
        req->mg_vtable_rva[i] = vptr - req->isis_module;
        if (req->mg_vtable_rva[i] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
            req->mg_vtable_rva[i] != EXP3_ISIS_RVA_ACTIVE_VTABLE) {
            req->mg_count = 0;
            return 0;
        }
    }
    req->mg_count = count;
    return 1;
}

/* v19: the same analyzed pin getter trio, stored per reported gate. */
static int mg_collect_pins(EXP3_CTL_REQUEST *req, uint32_t index, uint32_t component) {
    uint32_t vptr = 0, count_fn_addr = 0, point_fn_addr = 0, label_fn_addr = 0;
    uint32_t prologue = 0, records_base = 0, i = 0;
    int32_t count = 0;
    EXP3_COMPONENT_PINCOUNT_FN count_fn = 0;
    EXP3_COMPONENT_GETPOINT_FN point_fn = 0;
    EXP3_COMPONENT_PINLABEL_FN label_fn = 0;
    if (index >= EXP3_MULTI_COMPONENTS_MAX ||
        req->mg_vtable_rva[index] != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(component, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + 0x8cu, &count_fn_addr) ||
        !read_target_u32(vptr + 0x94u, &point_fn_addr) ||
        !read_target_u32(vptr + 0x98u, &label_fn_addr) ||
        count_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINCOUNT ||
        point_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETPOINT ||
        label_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINLABEL ||
        !read_target_u32(count_fn_addr, &prologue) || prologue != 0x026c818bu ||
        !read_target_u32(point_fn_addr, &prologue) || prologue != 0x8dec8b55u ||
        !read_target_u32(label_fn_addr, &prologue) || prologue != 0x53ec8b55u ||
        !read_target_u32(component + EXP3_COMPONENT_PIN_RECORD_OFFSET, &records_base) ||
        records_base == 0) {
        return 0;
    }
    count_fn = (EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn_addr;
    point_fn = (EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn_addr;
    label_fn = (EXP3_COMPONENT_PINLABEL_FN)(uintptr_t)label_fn_addr;
    req->mg_pin_read_calls++;
    count = count_fn((const void *)(uintptr_t)component);
    if (count <= 0 || count > (int32_t)EXP3_MULTI_PINS_MAX) {
        return 0;
    }
    req->mg_pin_count[index] = (uint32_t)count;
    for (i = 0; i < (uint32_t)count; ++i) {
        EXP3_POINT32 point;
        EXP3_POINT32 *returned = 0;
        const char *native_label = 0;
        memset(&point, 0, sizeof(point));
        req->mg_pin_read_calls++;
        returned = point_fn((void *)(uintptr_t)component, &point, (int)i);
        if (returned != &point) {
            return 0;
        }
        req->mg_pin_record[index][i] = records_base + i * 0xcu;
        req->mg_pin_x[index][i] = point.x;
        req->mg_pin_y[index][i] = point.y;
        req->mg_pin_read_calls++;
        native_label = label_fn((void *)(uintptr_t)component, (int)i);
        if (native_label == (const char *)0 ||
            !read_target_cstr((uint32_t)(uintptr_t)native_label,
                              req->mg_pin_labels[index][i], EXP3_PIN_LABEL_CHARS)) {
            return 0;
        }
    }
    return 1;
}

/* Read fields and pins of the exact expected component count; no target write. */
static int mg_read_all(EXP3_CTL_REQUEST *req, uint32_t expected) {
    uint32_t i = 0;
    req->mg_count = 0;
    req->mg_pin_read_calls = 0;
    if (!mg_find_components(req, expected)) {
        return 0;
    }
    for (i = 0; i < expected; ++i) {
        uint32_t object = req->mg_object[i];
        uint32_t annotation = 0, word54 = 0;
        if (!read_target_component_fields(req, object) ||
            !read_target_u32(object + 0x2a0u, &annotation)) {
            return 0;
        }
        req->mg_device_ptr[i] = req->tgt_device_ptr;
        req->mg_device_vtable_rva[i] = req->tgt_device_vtable_rva;
        req->mg_object_flags[i] = req->tgt_object_flags;
        req->mg_cts0[i] = req->tgt_cts0;
        req->mg_cts1[i] = req->tgt_cts1;
        req->mg_cts2[i] = req->tgt_cts2;
        req->mg_ref_flags[i] = req->tgt_ref_flags;
        req->mg_value_flags[i] = req->tgt_value_flags;
        req->mg_sub_flags[i] = req->tgt_sub_flags;
        req->mg_obj_box0[i] = req->tgt_box0;
        req->mg_obj_box1[i] = req->tgt_box1;
        req->mg_obj_box2[i] = req->tgt_box2;
        req->mg_obj_box3[i] = req->tgt_box3;
        req->mg_ref_x[i] = req->tgt_ref_x;
        req->mg_ref_y[i] = req->tgt_ref_y;
        req->mg_value_x[i] = req->tgt_value_x;
        req->mg_value_y[i] = req->tgt_value_y;
        req->mg_sub_x[i] = req->tgt_sub_x;
        req->mg_sub_y[i] = req->tgt_sub_y;
        copy_text(req->mg_ref_text[i], sizeof(req->mg_ref_text[i]), req->tgt_ref_text);
        copy_text(req->mg_value_text[i], sizeof(req->mg_value_text[i]), req->tgt_value_text);
        copy_text(req->mg_device_name[i], sizeof(req->mg_device_name[i]), req->tgt_device_name);
        req->mg_annotation_ptr[i] = annotation;
        if (annotation != 0 && read_target_u32(annotation + 0x54u, &word54)) {
            req->mg_annotation_word54[i] = word54;
        }
        if (!mg_collect_pins(req, i, object)) {
            return 0;
        }
    }
    return 1;
}

/*
 * v23 no-unintended-connection guard.  Reads the native WIRE list through the
 * analyzed global and reads every reported pin record's first DWORD.  Both
 * must be empty.  The wire summary is copied into the existing v13 result
 * fields for evidence; this helper performs no native object-method call.
 */
static int mg_require_no_wires_or_slots(EXP3_CTL_REQUEST *req, int after_stage) {
    uint32_t wires[EXP3_PIN_SLOTS_MAX], count = 0, first = 0, last = 0;
    uint32_t i = 0, j = 0, slot = 0;
    int list_ok = collect_wire_list(req, wires, EXP3_PIN_SLOTS_MAX, &count, &first, &last);
    if (after_stage) {
        req->wire_list_count_after = count;
        req->wire_list_first_after = first;
        req->wire_list_last_after = last;
    } else {
        req->wire_list_count_before = count;
        req->wire_list_first_before = first;
        req->wire_list_last_before = last;
    }
    if (!list_ok || count != 0 || first != 0 || last != 0) {
        return 0;
    }
    for (i = 0; i < req->mg_count; ++i) {
        for (j = 0; j < req->mg_pin_count[i]; ++j) {
            if (!read_target_u32(req->mg_pin_record[i][j], &slot) || slot != 0) {
                return 0;
            }
        }
    }
    return 1;
}

/* v19 command 18: pure readback of exactly two native components. */
static int mg_inspect(EXP3_CTL_REQUEST *req) {
    req->mg_inspect_requested = 1;
    {
        int inspected = inspect_placement_state(req);
        if (inspected) {
            /* Normal reopened state: all seven checks and empty pending slot. */
        } else if (req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            /* After native create, Proteus legitimately keeps the new object pending. */
            req->status = EXP3_STATUS_OK;
        } else {
            set_note(req, "read-only: base ISISAPP/autodraw/list checks failed before two-gate readback");
            req->status = EXP3_STATUS_MULTI_INSPECT_MISMATCH;
            return 0;
        }
    }
    if (
        (req->checks != EXP3_INSPECT_EXPECTED_CHECKS &&
         req->checks != (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) ||
        req->object_count != 3 || !mg_read_all(req, 2) ||
        strcmp(req->mg_device_name[0], "74LS00") != 0 ||
        strcmp(req->mg_device_name[1], "74LS00") != 0 ||
        strcmp(req->mg_ref_text[0], req->mg_ref_text[1]) == 0 ||
        !mg_require_no_wires_or_slots(req, 1) ||
        (req->pending_component != 0 && req->pending_component != req->mg_object[0] &&
         req->pending_component != req->mg_object[1])) {
        set_note(req, "read-only: expected two linked native 74LS00 components with distinct references; inspection failed");
        req->status = EXP3_STATUS_MULTI_INSPECT_MISMATCH;
        return 0;
    }
    set_note(req, "read-only: two linked native 74LS00 components, labels/CTS/boxes/pins read back");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v19 command 19: one native creation-slot call on a verified single
 * reference-only U1:A.  NULL reference selects the factory's own annotation
 * branch; this code never guesses or writes a U1:B name.  One call; no save.
 */
static int mg_add_next_gate_auto_once(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t slot_fn = 0, prologue = 0, pending = 0, pending_vptr = 0;
    uint32_t old_object = 0;
    int linked_new = 0, i = 0;
    req->mg_add_requested = 1;
    req->mg_add_used_null_reference = 1;
    if (!inspect_placement_state(req) ||
        req->checks != EXP3_INSPECT_EXPECTED_CHECKS || req->pending_component != 0 ||
        req->object_count != 2 || !find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 ||
        strcmp(req->tgt_ref_text, "U1:A") != 0 ||
        (req->tgt_ref_flags & 1u) == 0 || (req->tgt_value_flags & 1u) != 0 ||
        (req->tgt_sub_flags & 1u) != 0 || strcmp(req->tgt_value_text, "74LS00") != 0 ||
        req->tgt_cts0 < 3000000u || req->tgt_cts0 > 9000000u ||
        req->tgt_cts1 != 0 || req->tgt_cts2 != 0 ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "next-gate creation requires a moved reference-only U1:A at nonzero horizontal CTS with no native wires/pin links; nothing called");
        req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
        return 0;
    }
    old_object = req->component_ptr;
    req->mg_old_ptr = old_object;
    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "autodraw +0xc slot/RVA/prologue mismatch before next gate; nothing called");
        req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
        return 0;
    }
    req->mg_add_function = slot_fn;
    req->mg_add_function_rva = slot_fn - req->isis_module;
    req->mg_add_prologue = prologue;
    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    req->mg_add_called = 1;
    create_one((void *)(uintptr_t)req->autodraw_ptr, box, (const char *)0,
               (const char *)0, "74LS00", 0u, 0u, 0u);
    req->mg_add_box0 = box[0];
    req->mg_add_box1 = box[1];
    req->mg_add_box2 = box[2];
    req->mg_add_box3 = box[3];
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending);
    req->mg_new_pending = pending;
    if (pending != 0 && read_target_u32(pending, &pending_vptr)) {
        req->mg_new_vtable_rva = pending_vptr - req->isis_module;
    }
    {
        int inspected = inspect_placement_state(req);
        if (!inspected && req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
            inspected = 1;
        }
        if (!inspected) {
            set_note(req, "base inspection after auto reference creation failed; stop, do not retry or save");
            req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
            return 0;
        }
    }
    if (
        (req->checks != EXP3_INSPECT_EXPECTED_CHECKS &&
         req->checks != (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) ||
        req->pending_component != pending || req->object_count != 3 ||
        pending == 0 || pending == old_object ||
        req->mg_new_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !mg_read_all(req, 2)) {
        set_note(req, "one auto-reference creation call returned, but linked two-gate readback failed; stop, do not retry or save");
        req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
        return 0;
    }
    for (i = 0; i < 2; ++i) {
        if (req->mg_object[i] == pending) {
            linked_new = 1;
        }
    }
    if (!linked_new || strcmp(req->mg_device_name[0], "74LS00") != 0 ||
        strcmp(req->mg_device_name[1], "74LS00") != 0 ||
        strcmp(req->mg_ref_text[0], req->mg_ref_text[1]) == 0 ||
        (strcmp(req->mg_ref_text[0], "U1:A") != 0 &&
         strcmp(req->mg_ref_text[1], "U1:A") != 0) ||
        (req->mg_object[0] != old_object && req->mg_object[1] != old_object)) {
        set_note(req, "one auto-reference creation call returned two objects, but device/reference identity checks failed; do not retry or save");
        req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
        return 0;
    }
    if (!mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "creation returned two objects but native WIRE list or a pin link slot is nonempty; stop, do not hide or save");
        req->status = EXP3_STATUS_NEXT_GATE_ADD_MISMATCH;
        return 0;
    }
    set_note(req, "one native creation call returned separated U1:A/U1:B with empty native WIRE list and all pin link slots zero; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v24 command 24: create the next gate at a planned EMPTY position from the
 * outset.  Static analysis of ISIS+0xbc00 shows that its final three by-value
 * stack dwords are passed by address to COMPONENT's constructor (ISIS+0x61820),
 * whose base constructor (ISIS+0x5fd70) copies them to object+0x2c/+0x30/+0x34.
 * These are the same CTS fields read back by all previous probes.  Passing zero
 * made every new gate start at the origin.  This command instead passes the
 * caller's planned X as the first initial geometry dword, with zero Y/rotation.
 *
 * The sole old U1:A must still be at identity CTS and untouched; this command
 * has no map/move call at all.  It is deliberately limited to the already
 * measured empty right-hand horizontal band and refuses if any native wire or
 * pin slot is nonempty before or after the single creator call.
 */
static int mg_add_next_gate_initial_xy_once(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t slot_fn = 0, prologue = 0, pending = 0, pending_vptr = 0;
    uint32_t old_object = 0, ux = 0, uy = 0;
    int old_i = -1, new_i = -1, i = 0;

    req->mg_add_requested = 1;
    req->mg_add_used_null_reference = 1;
    req->ig_requested = 1;
    req->ig_initial_x = req->map_dx;
    req->ig_initial_y = req->map_dy;
    req->ig_initial_z = 0;
    if (!inspect_placement_state(req) ||
        req->checks != EXP3_INSPECT_EXPECTED_CHECKS || req->pending_component != 0 ||
        req->object_count != 2 || !find_single_component(req) || !mg_read_all(req, 1) ||
        req->mg_object[0] == 0 ||
        req->component_ptr != req->mg_object[0] ||
        strcmp(req->mg_device_name[0], "74LS00") != 0 ||
        strcmp(req->mg_ref_text[0], "U1:A") != 0 ||
        strcmp(req->mg_value_text[0], "74LS00") != 0 ||
        (req->mg_ref_flags[0] & 1u) == 0 || (req->mg_value_flags[0] & 1u) != 0 ||
        (req->mg_sub_flags[0] & 1u) != 0 ||
        req->mg_cts0[0] != 0 || req->mg_cts1[0] != 0 || req->mg_cts2[0] != 0 ||
        req->map_dx < 3000000 || req->map_dx > 9000000 ||
        req->map_dy != 0 || !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "initial placement requires the untouched origin U1:A and a planned empty X in 3M..9M with zero Y/rotation, WIRE list and pin slots empty; nothing called");
        req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
        return 0;
    }
    old_object = req->mg_object[0];
    req->mg_old_ptr = old_object;
    req->ig_old_cts0_before = req->mg_cts0[0];
    req->ig_old_cts1_before = req->mg_cts1[0];
    req->ig_old_cts2_before = req->mg_cts2[0];
    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "autodraw +0xc slot/RVA/prologue mismatch before initial placement; nothing called");
        req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
        return 0;
    }
    req->mg_add_function = slot_fn;
    req->mg_add_function_rva = slot_fn - req->isis_module;
    req->mg_add_prologue = prologue;
    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    ux = (uint32_t)req->map_dx;
    uy = (uint32_t)req->map_dy;
    req->mg_add_called = 1;
    /* The three final arguments enter the new object's geometry in its constructor. */
    create_one((void *)(uintptr_t)req->autodraw_ptr, box, (const char *)0,
               (const char *)0, "74LS00", ux, uy, 0u);
    req->mg_add_box0 = box[0];
    req->mg_add_box1 = box[1];
    req->mg_add_box2 = box[2];
    req->mg_add_box3 = box[3];
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending);
    req->mg_new_pending = pending;
    if (pending != 0 && read_target_u32(pending, &pending_vptr)) {
        req->mg_new_vtable_rva = pending_vptr - req->isis_module;
    }
    {
        int inspected = inspect_placement_state(req);
        if (!inspected && req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
            inspected = 1;
        }
        if (!inspected) {
            set_note(req, "base inspection after initial placement failed; stop, do not retry or save");
            req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
            return 0;
        }
    }
    if ((req->checks != EXP3_INSPECT_EXPECTED_CHECKS &&
         req->checks != (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) ||
        req->pending_component != pending || req->object_count != 3 ||
        pending == 0 || pending == old_object ||
        req->mg_new_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !mg_read_all(req, 2)) {
        set_note(req, "one initial-placement creation call returned, but linked two-gate readback failed; stop, do not retry or save");
        req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < 2; ++i) {
        if (req->mg_object[i] == old_object) old_i = i;
        if (req->mg_object[i] == pending) new_i = i;
    }
    if (old_i < 0 || new_i < 0 || old_i == new_i ||
        strcmp(req->mg_device_name[old_i], "74LS00") != 0 ||
        strcmp(req->mg_device_name[new_i], "74LS00") != 0 ||
        strcmp(req->mg_ref_text[old_i], "U1:A") != 0 ||
        strcmp(req->mg_ref_text[new_i], "U1:B") != 0 ||
        strcmp(req->mg_value_text[old_i], "74LS00") != 0 ||
        strcmp(req->mg_value_text[new_i], "74LS00") != 0 ||
        req->mg_cts0[old_i] != 0 || req->mg_cts1[old_i] != 0 || req->mg_cts2[old_i] != 0 ||
        req->mg_cts0[new_i] != ux || req->mg_cts1[new_i] != uy || req->mg_cts2[new_i] != 0 ||
        (req->mg_ref_flags[old_i] & 1u) == 0 || (req->mg_value_flags[old_i] & 1u) != 0 ||
        (req->mg_sub_flags[old_i] & 1u) != 0 ||
        (req->mg_ref_flags[new_i] & 1u) == 0 || (req->mg_value_flags[new_i] & 1u) == 0 ||
        (req->mg_sub_flags[new_i] & 1u) != 0 ||
        req->mg_annotation_ptr[old_i] == 0 ||
        req->mg_annotation_ptr[old_i] != req->mg_annotation_ptr[new_i] ||
        req->mg_annotation_word54[old_i] != 4 || req->mg_annotation_word54[new_i] != 4) {
        set_note(req, "initial placement returned two gates, but old-unchanged/new-CTS/device/label/package identity checks failed; stop, do not hide or save");
        req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
        return 0;
    }
    if (!mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "initial placement returned two objects, but native WIRE list or any pin link slot is nonempty; stop, do not hide or save");
        req->status = EXP3_STATUS_INITIAL_GATE_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one native creation call put the new U1:B directly at planned X; old U1:A stayed at origin; native WIRE list empty and all six pin slots zero; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v19 command 20: hide only the new gate's native VALUE label once. */
static int mg_hide_new_gate_value_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0, proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    int old_i = -1, new_i = -1, i = 0;
    uint32_t prologue = 0, hidden_prologue = 0, flags = 0, old_flags = 0;
    uint32_t value_label = 0, hidden = 0;
    req->mg_hide_requested = 1;
    {
        int inspected = inspect_placement_state(req);
        if (!inspected && req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
            inspected = 1;
        }
        if (!inspected || req->object_count != 3 || !mg_read_all(req, 2)) {
            set_note(req, "expected two linked native 74LS00 gates before hiding new VALUE; inspection failed, nothing changed");
            req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
            return 0;
        }
    }
    for (i = 0; i < 2; ++i) {
        if (strcmp(req->mg_ref_text[i], "U1:A") == 0) old_i = i;
        if (strcmp(req->mg_ref_text[i], "U1:B") == 0) new_i = i;
    }
    if (old_i < 0 || new_i < 0 || old_i == new_i ||
        strcmp(req->mg_device_name[old_i], "74LS00") != 0 ||
        strcmp(req->mg_device_name[new_i], "74LS00") != 0 ||
        strcmp(req->mg_value_text[old_i], "74LS00") != 0 ||
        strcmp(req->mg_value_text[new_i], "74LS00") != 0 ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "expected separated native 74LS00 U1:A/U1:B with empty WIRE list and all pin link slots zero; no label changed");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    if ((req->mg_ref_flags[old_i] & 1u) == 0 || (req->mg_value_flags[old_i] & 1u) != 0 ||
        (req->mg_sub_flags[old_i] & 1u) != 0 ||
        (req->mg_ref_flags[new_i] & 1u) == 0 || (req->mg_value_flags[new_i] & 1u) == 0 ||
        (req->mg_sub_flags[new_i] & 1u) != 0) {
        set_note(req, "native label states differ from old value hidden / new value visible; no label changed");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        set_note(req, "PRIMS.dll is not loaded; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0 ||
        (uint32_t)(uintptr_t)proc_setvisible != req->prims_module + EXP3_PRIMS_RVA_SETVISIBLE ||
        (uint32_t)(uintptr_t)proc_ishidden != req->prims_module + EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32((uint32_t)(uintptr_t)proc_setvisible, &prologue) ||
        !read_target_u32((uint32_t)(uintptr_t)proc_ishidden, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "LABEL exports/address/prologue differ; no label changed");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    req->setvisible_function = (uint32_t)(uintptr_t)proc_setvisible;
    req->setvisible_function_rva = req->setvisible_function - req->prims_module;
    req->setvisible_prologue = prologue;
    req->ishidden_function = (uint32_t)(uintptr_t)proc_ishidden;
    req->ishidden_function_rva = req->ishidden_function - req->prims_module;
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)req->setvisible_function;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)req->ishidden_function;
    old_flags = req->mg_value_flags[old_i];
    value_label = req->mg_object[new_i] + EXP3_COMPONENT_VALUE_OFFSET;
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_index = new_i;
    req->mg_hide_value_flags_before = req->mg_value_flags[new_i];
    req->mg_hide_value_hidden_before = hidden;
    req->mg_hide_old_value_flags_before = old_flags;
    if (hidden != 0 || (req->mg_value_flags[new_i] & 1u) == 0) {
        set_note(req, "new gate VALUE is not visible through native getter; no label changed");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    req->mg_hide_called = 1;
    set_visible((void *)(uintptr_t)value_label, 0);
    if (!read_target_u32(req->mg_object[new_i] + EXP3_COMPONENT_VALUE_OFFSET +
                         EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        !read_target_u32(req->mg_object[old_i] + EXP3_COMPONENT_VALUE_OFFSET +
                         EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &old_flags)) {
        set_note(req, "native setvisible returned, but post-read of compact flags failed");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_value_flags_after = flags;
    req->mg_hide_value_hidden_after = hidden;
    req->mg_hide_old_value_flags_after = old_flags;
    if ((flags & 1u) != 0 || hidden == 0 || old_flags != req->mg_hide_old_value_flags_before ||
        !mg_read_all(req, 2) || strcmp(req->mg_value_text[new_i], "74LS00") != 0 ||
        (req->mg_value_flags[new_i] & 1u) != 0 || (req->mg_ref_flags[new_i] & 1u) == 0 ||
        (req->mg_sub_flags[new_i] & 1u) != 0 ||
        (req->mg_value_flags[old_i] & 1u) != 0) {
        set_note(req, "one native setvisible(0) returned, but new gate hidden-value readback failed; stop, do not retry");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    if (!mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "after hiding VALUE, native WIRE list or a pin link slot is nonempty; stop, do not save");
        req->status = EXP3_STATUS_NEW_GATE_HIDE_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native LABEL::setvisible(U1:B VALUE,0) returned; reference visible, VALUE hidden with text preserved, U1:A unchanged");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v19 command 21: native save-as-new only after both hidden-value gates verify. */
static int mg_save_two_gates_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    int has_a = 0, has_b = 0, i = 0;
    {
        int inspected = inspect_placement_state(req);
        if (!inspected && req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
            inspected = 1;
        }
        if (!inspected || req->object_count != 3 || !mg_read_all(req, 2)) {
            set_note(req, "expected exactly two fully readable native 74LS00 gates before save; nothing saved");
            req->status = EXP3_STATUS_TWO_GATES_SAVE_MISMATCH;
            return 0;
        }
    }
    if (!mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "native WIRE list or a pin link slot is nonempty before save; refusing to save an unintended connection");
        req->status = EXP3_STATUS_TWO_GATES_SAVE_MISMATCH;
        return 0;
    }
    for (i = 0; i < 2; ++i) {
        if (strcmp(req->mg_ref_text[i], "U1:A") == 0) has_a = 1;
        if (strcmp(req->mg_ref_text[i], "U1:B") == 0) has_b = 1;
        if (strcmp(req->mg_device_name[i], "74LS00") != 0 ||
            strcmp(req->mg_value_text[i], "74LS00") != 0 ||
            (req->mg_ref_flags[i] & 1u) == 0 || (req->mg_value_flags[i] & 1u) != 0 ||
            (req->mg_sub_flags[i] & 1u) != 0) {
            set_note(req, "two gates are not both native 74LS00 reference-only with VALUE data preserved hidden; nothing saved");
            req->status = EXP3_STATUS_TWO_GATES_SAVE_MISMATCH;
            return 0;
        }
    }
    if (!has_a || !has_b) {
        set_note(req, "native gate references do not read back as U1:A and U1:B; nothing saved");
        req->status = EXP3_STATUS_TWO_GATES_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS || !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) {
        return 0;
    }
    req->mg_save_attempted = 1;
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "two-gate native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "two-gate native save returned nonzero but output file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the verified two-gate 74LS00 U1:A/U1:B reference-only target to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v21 command 22: pure horizontal translation of U1:B only, using the same
 * analyzed COMPONENT map slot (+0x54 -> ISIS+0x65d00) already proven for R1.
 * Both gates must first read back as the same-package 74LS00 U1:A/U1:B,
 * reference-only, coincident at CTS zero.  One native map call; no save.
 */
static int mg_move_second_gate_translate(EXP3_CTL_REQUEST *req) {
    EXP3_COMPONENT_MAP_FN map_component = 0;
    EXP3_COMPONENT_GETBOX_FN get_box = 0;
    uint32_t vptr = 0, map_fn = 0, getter_fn = 0;
    uint32_t prologue = 0, getter_prologue = 0, box[4] = {0, 0, 0, 0};
    uint32_t before_box[4] = {0, 0, 0, 0};
    uint32_t target = 0, ux = 0;
    uint32_t old_cts0 = 0, old_cts1 = 0, old_cts2 = 0;
    uint32_t old_ref_x = 0, old_ref_y = 0, old_val_x = 0, old_val_y = 0;
    uint32_t old_ref_flags = 0, old_val_flags = 0, old_sub_flags = 0;
    uint32_t old_b0 = 0, old_b1 = 0, old_b2 = 0, old_b3 = 0;
    char old_ref[32], old_value[32];
    int old_i = -1, new_i = -1, i = 0;
    int same_before = 0, old_unchanged = 0, target_moved = 0;
    long long final_cts0 = 0;

    req->map_requested = 1;
    if (!inspect_placement_state(req) ||
        req->checks != EXP3_INSPECT_EXPECTED_CHECKS || req->pending_component != 0 ||
        req->object_count != 3 || !mg_read_all(req, 2)) {
        set_note(req, "horizontal gate placement requires two readable reopened native gates with empty pending slot; nothing mapped");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    for (i = 0; i < 2; ++i) {
        if (strcmp(req->mg_ref_text[i], "U1:A") == 0) old_i = i;
        if (strcmp(req->mg_ref_text[i], "U1:B") == 0) new_i = i;
    }
    if (old_i < 0 || new_i < 0 || old_i == new_i ||
        strcmp(req->mg_device_name[old_i], "74LS00") != 0 ||
        strcmp(req->mg_device_name[new_i], "74LS00") != 0 ||
        strcmp(req->mg_value_text[old_i], "74LS00") != 0 ||
        strcmp(req->mg_value_text[new_i], "74LS00") != 0) {
        set_note(req, "two gates are not native 74LS00 U1:A and U1:B; nothing mapped");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    for (i = 0; i < 2; ++i) {
        if ((req->mg_ref_flags[i] & 1u) == 0 || (req->mg_value_flags[i] & 1u) != 0 ||
            (req->mg_sub_flags[i] & 1u) != 0) {
            set_note(req, "both gates must have visible references and hidden VALUE/subckt before movement; nothing mapped");
            req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
            return 0;
        }
    }
    if (req->mg_cts0[old_i] != 0 || req->mg_cts1[old_i] != 0 || req->mg_cts2[old_i] != 0 ||
        req->mg_cts0[new_i] > 9000000u || req->mg_cts1[new_i] != 0 || req->mg_cts2[new_i] != 0) {
        set_note(req, "expected U1:A at identity CTS and unrotated U1:B within the small horizontal bound; nothing mapped");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    same_before = req->mg_obj_box0[old_i] == req->mg_obj_box0[new_i] &&
                  req->mg_obj_box1[old_i] == req->mg_obj_box1[new_i] &&
                  req->mg_obj_box2[old_i] == req->mg_obj_box2[new_i] &&
                  req->mg_obj_box3[old_i] == req->mg_obj_box3[new_i];
    if (req->mg_cts0[new_i] == 0 && !same_before) {
        set_note(req, "expected the two gates to share their raw default bounds before this overlap-correction step; nothing mapped");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    final_cts0 = (long long)(int64_t)req->mg_cts0[new_i] + (long long)req->map_dx;
    if (req->map_dy != 0 || req->map_dx == 0 || req->map_dx < -10000000 || req->map_dx > 10000000 ||
        final_cts0 < 3000000 || final_cts0 > 9000000) {
        set_note(req, "only a horizontal adjustment keeping U1:B's final CTS x between the separation bounds; nothing mapped");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    target = req->mg_object[new_i];
    ux = (uint32_t)req->map_dx;
    if (!read_target_u32(target, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &map_fn) ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
        map_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_MAP ||
        getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
        !read_target_u32(map_fn, &prologue) || prologue != 0xf3ec8b55u ||
        !read_target_u32(getter_fn, &getter_prologue) || getter_prologue != 0x8bec8b55u) {
        set_note(req, "U1:B map/getter slots, addresses or prologues differ from the analyzed build; nothing called");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    old_cts0 = req->mg_cts0[old_i];
    old_cts1 = req->mg_cts1[old_i];
    old_cts2 = req->mg_cts2[old_i];
    old_ref_x = (uint32_t)req->mg_ref_x[old_i];
    old_ref_y = (uint32_t)req->mg_ref_y[old_i];
    old_val_x = (uint32_t)req->mg_value_x[old_i];
    old_val_y = (uint32_t)req->mg_value_y[old_i];
    old_ref_flags = req->mg_ref_flags[old_i];
    old_val_flags = req->mg_value_flags[old_i];
    old_sub_flags = req->mg_sub_flags[old_i];
    old_b0 = req->mg_obj_box0[old_i];
    old_b1 = req->mg_obj_box1[old_i];
    old_b2 = req->mg_obj_box2[old_i];
    old_b3 = req->mg_obj_box3[old_i];
    copy_text(old_ref, sizeof(old_ref), req->mg_ref_text[old_i]);
    copy_text(old_value, sizeof(old_value), req->mg_value_text[old_i]);

    req->map_slot_offset = EXP3_ISIS_COMPONENT_MAP_SLOT;
    req->map_function = map_fn;
    req->map_function_rva = map_fn - req->isis_module;
    req->map_prologue = prologue;
    req->map_getter_function = getter_fn;
    req->map_getter_rva = getter_fn - req->isis_module;
    req->map_getter_prologue = getter_prologue;
    req->map_raw_box0_before = req->mg_obj_box0[new_i];
    req->map_raw_box1_before = req->mg_obj_box1[new_i];
    req->map_raw_box2_before = req->mg_obj_box2[new_i];
    req->map_raw_box3_before = req->mg_obj_box3[new_i];
    req->map_cts0_before = req->mg_cts0[new_i];
    req->map_cts1_before = req->mg_cts1[new_i];
    req->map_cts2_before = req->mg_cts2[new_i];
    req->map_ref_x_before = req->mg_ref_x[new_i];
    req->map_ref_y_before = req->mg_ref_y[new_i];
    req->map_value_x_before = req->mg_value_x[new_i];
    req->map_value_y_before = req->mg_value_y[new_i];
    req->map_ref_flags_before = req->mg_ref_flags[new_i];
    req->map_value_flags_before = req->mg_value_flags[new_i];
    req->map_sub_flags_before = req->mg_sub_flags[new_i];
    copy_text(req->map_ref_text_before, sizeof(req->map_ref_text_before),
              req->mg_ref_text[new_i]);
    copy_text(req->value_text_before, sizeof(req->value_text_before),
              req->mg_value_text[new_i]);
    map_component = (EXP3_COMPONENT_MAP_FN)(uintptr_t)map_fn;
    get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
    req->map_getter_called = 1;
    memset(box, 0, sizeof(box));
    (void)get_box((void *)(uintptr_t)target, box, 0);
    for (i = 0; i < 4; ++i) {
        before_box[i] = box[i];
    }
    req->map_called = 1;
    map_component((void *)(uintptr_t)target, ux, 0u, 0u, 0u);

    if (!read_target_u32(target + 0x18u, &req->map_raw_box0_after) ||
        !read_target_u32(target + 0x1cu, &req->map_raw_box1_after) ||
        !read_target_u32(target + 0x20u, &req->map_raw_box2_after) ||
        !read_target_u32(target + 0x24u, &req->map_raw_box3_after) ||
        !read_target_u32(target + 0x2cu, &req->map_cts0_after) ||
        !read_target_u32(target + 0x30u, &req->map_cts1_after) ||
        !read_target_u32(target + 0x34u, &req->map_cts2_after) ||
        !read_target_u32(target + EXP3_COMPONENT_REF_OFFSET + 0x38u, &req->map_ref_x_after) ||
        !read_target_u32(target + EXP3_COMPONENT_REF_OFFSET + 0x3cu, &req->map_ref_y_after) ||
        !read_target_u32(target + EXP3_COMPONENT_VALUE_OFFSET + 0x38u, &req->map_value_x_after) ||
        !read_target_u32(target + EXP3_COMPONENT_VALUE_OFFSET + 0x3cu, &req->map_value_y_after) ||
        !read_target_u32(target + EXP3_COMPONENT_REF_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_ref_flags_after) ||
        !read_target_u32(target + EXP3_COMPONENT_VALUE_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_value_flags_after) ||
        !read_target_u32(target + EXP3_COMPONENT_SUBCKT_OFFSET + EXP3_LABEL_HIDDEN_FLAGS_OFFSET,
                         &req->map_sub_flags_after) ||
        !read_target_cstr(target + EXP3_COMPONENT_REF_OFFSET + 4u,
                          req->map_ref_text_after, sizeof(req->map_ref_text_after)) ||
        !read_target_cstr(target + EXP3_COMPONENT_VALUE_OFFSET + 4u,
                          req->value_text_after, sizeof(req->value_text_after))) {
        set_note(req, "native map returned, but direct post-map target readback failed");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    memset(box, 0, sizeof(box));
    (void)get_box((void *)(uintptr_t)target, box, 0);
    req->map_getter_box0 = box[0];
    req->map_getter_box1 = box[1];
    req->map_getter_box2 = box[2];
    req->map_getter_box3 = box[3];
    req->map_redraw_attempted = 1;
    req->map_redraw_result = InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;
    if (!mg_read_all(req, 2)) {
        set_note(req, "native map returned, but the final two-gate readback failed");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    old_i = -1;
    new_i = -1;
    for (i = 0; i < 2; ++i) {
        if (strcmp(req->mg_ref_text[i], "U1:A") == 0) old_i = i;
        if (strcmp(req->mg_ref_text[i], "U1:B") == 0) new_i = i;
    }
    if (old_i < 0 || new_i < 0) {
        set_note(req, "native map returned, but U1:A/U1:B references were not both readable afterwards");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    old_unchanged =
        req->mg_cts0[old_i] == old_cts0 && req->mg_cts1[old_i] == old_cts1 &&
        req->mg_cts2[old_i] == old_cts2 &&
        (uint32_t)req->mg_ref_x[old_i] == old_ref_x && (uint32_t)req->mg_ref_y[old_i] == old_ref_y &&
        (uint32_t)req->mg_value_x[old_i] == old_val_x && (uint32_t)req->mg_value_y[old_i] == old_val_y &&
        req->mg_ref_flags[old_i] == old_ref_flags && req->mg_value_flags[old_i] == old_val_flags &&
        req->mg_sub_flags[old_i] == old_sub_flags &&
        req->mg_obj_box0[old_i] == old_b0 && req->mg_obj_box1[old_i] == old_b1 &&
        req->mg_obj_box2[old_i] == old_b2 && req->mg_obj_box3[old_i] == old_b3 &&
        strcmp(req->mg_ref_text[old_i], old_ref) == 0 &&
        strcmp(req->mg_value_text[old_i], old_value) == 0;
    target_moved =
        req->map_cts0_after == req->map_cts0_before + ux &&
        req->map_cts1_after == req->map_cts1_before &&
        req->map_cts2_after == req->map_cts2_before &&
        req->map_ref_x_after == req->map_ref_x_before + ux &&
        req->map_ref_y_after == req->map_ref_y_before &&
        req->map_value_x_after == req->map_value_x_before + ux &&
        req->map_value_y_after == req->map_value_y_before &&
        ((req->map_ref_flags_before ^ req->map_ref_flags_after) & 1u) == 0 &&
        ((req->map_value_flags_before ^ req->map_value_flags_after) & 1u) == 0 &&
        ((req->map_sub_flags_before ^ req->map_sub_flags_after) & 1u) == 0 &&
        strcmp(req->map_ref_text_before, req->map_ref_text_after) == 0 &&
        strcmp(req->value_text_before, req->value_text_after) == 0 &&
        req->map_getter_box0 == before_box[0] + ux &&
        req->map_getter_box1 == before_box[1] &&
        req->map_getter_box2 == before_box[2] + ux &&
        req->map_getter_box3 == before_box[3] &&
        req->mg_cts0[new_i] == req->map_cts0_after && req->mg_cts1[new_i] == req->map_cts1_after &&
        req->mg_cts2[new_i] == req->map_cts2_after &&
        (req->mg_ref_flags[new_i] & 1u) != 0 && (req->mg_value_flags[new_i] & 1u) == 0 &&
        (req->mg_sub_flags[new_i] & 1u) == 0;
    if (!old_unchanged || !target_moved) {
        set_note(req, "native map returned, but U1:B translation/label preservation or U1:A unchanged readback failed; stop, do not retry");
        req->status = EXP3_STATUS_SECOND_GATE_MOVE_MISMATCH;
        return 0;
    }
    set_note(req, "one native COMPONENT map call translated only U1:B horizontally; its CTS, labels and native bounds shifted, U1:A unchanged");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v23 command 23: before adding a second gate, move the sole original U1:A
 * away from the factory's origin.  This avoids coincident native pins during
 * the later add.  The same proven map slot is called once; empty WIRE list
 * and all three empty endpoint slots are checked before and after.  No save.
 */
static int mg_move_single_gate_translate(EXP3_CTL_REQUEST *req) {
    EXP3_COMPONENT_MAP_FN map_component = 0;
    EXP3_COMPONENT_GETBOX_FN get_box = 0;
    uint32_t target = 0, vptr = 0, map_fn = 0, getter_fn = 0;
    uint32_t prologue = 0, getter_prologue = 0, box[4] = {0, 0, 0, 0};
    uint32_t wires[EXP3_PIN_SLOTS_MAX], wc = 0, wf = 0, wl = 0, ux = 0;
    uint32_t slot = 0, i = 0;
    int moved_ok = 0;
    req->map_requested = 1;
    if (!inspect_placement_state(req) || req->checks != EXP3_INSPECT_EXPECTED_CHECKS ||
        req->pending_component != 0 || req->object_count != 2 || !find_single_component(req) ||
        req->component_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_component_fields(req, req->component_ptr) ||
        strcmp(req->tgt_device_name, "74LS00") != 0 || strcmp(req->tgt_ref_text, "U1:A") != 0 ||
        (req->tgt_ref_flags & 1u) == 0 || (req->tgt_value_flags & 1u) != 0 ||
        (req->tgt_sub_flags & 1u) != 0 || strcmp(req->tgt_value_text, "74LS00") != 0 ||
        req->tgt_cts0 != 0 || req->tgt_cts1 != 0 || req->tgt_cts2 != 0) {
        set_note(req, "pre-add gate move requires the original reference-only 74LS00 U1:A at identity CTS; nothing mapped");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    if (!collect_target_pins(req, req->component_ptr) || req->tpin_count != 3) {
        set_note(req, "could not verify the three original U1:A pin records; nothing mapped");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    for (i = 0; i < 3; ++i) {
        if (!read_target_u32(req->tpin_record[i], &slot) || slot != 0) {
            set_note(req, "an original U1:A pin link slot is nonempty; nothing mapped or saved");
            req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
            return 0;
        }
    }
    if (!collect_wire_list(req, wires, EXP3_PIN_SLOTS_MAX, &wc, &wf, &wl) ||
        wc != 0 || wf != 0 || wl != 0) {
        req->wire_list_count_before = wc;
        req->wire_list_first_before = wf;
        req->wire_list_last_before = wl;
        set_note(req, "original single-gate native WIRE list is nonempty; nothing mapped or saved");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    req->wire_list_count_before = wc;
    req->wire_list_first_before = wf;
    req->wire_list_last_before = wl;
    if (req->map_dy != 0 || req->map_dx < 3000000 || req->map_dx > 9000000) {
        set_note(req, "pre-add horizontal separation requires dx between 3,000,000 and 9,000,000 and dy=0; nothing mapped");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    target = req->component_ptr;
    ux = (uint32_t)req->map_dx;
    if (!read_target_u32(target, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &map_fn) ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
        map_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_MAP ||
        getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
        !read_target_u32(map_fn, &prologue) || prologue != 0xf3ec8b55u ||
        !read_target_u32(getter_fn, &getter_prologue) || getter_prologue != 0x8bec8b55u) {
        set_note(req, "U1:A map/getter slots, addresses or prologues differ; nothing called");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    req->map_slot_offset = EXP3_ISIS_COMPONENT_MAP_SLOT;
    req->map_function = map_fn;
    req->map_function_rva = map_fn - req->isis_module;
    req->map_prologue = prologue;
    req->map_getter_function = getter_fn;
    req->map_getter_rva = getter_fn - req->isis_module;
    req->map_getter_prologue = getter_prologue;
    req->map_raw_box0_before = req->tgt_box0;
    req->map_raw_box1_before = req->tgt_box1;
    req->map_raw_box2_before = req->tgt_box2;
    req->map_raw_box3_before = req->tgt_box3;
    req->map_cts0_before = req->tgt_cts0;
    req->map_cts1_before = req->tgt_cts1;
    req->map_cts2_before = req->tgt_cts2;
    req->map_ref_x_before = req->tgt_ref_x;
    req->map_ref_y_before = req->tgt_ref_y;
    req->map_value_x_before = req->tgt_value_x;
    req->map_value_y_before = req->tgt_value_y;
    req->map_ref_flags_before = req->tgt_ref_flags;
    req->map_value_flags_before = req->tgt_value_flags;
    req->map_sub_flags_before = req->tgt_sub_flags;
    copy_text(req->map_ref_text_before, sizeof(req->map_ref_text_before), req->tgt_ref_text);
    copy_text(req->value_text_before, sizeof(req->value_text_before), req->tgt_value_text);
    map_component = (EXP3_COMPONENT_MAP_FN)(uintptr_t)map_fn;
    get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
    req->map_called = 1;
    map_component((void *)(uintptr_t)target, ux, 0u, 0u, 0u);
    if (!read_target_component_fields(req, target)) {
        set_note(req, "native map returned but U1:A readback failed");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    req->map_raw_box0_after = req->tgt_box0;
    req->map_raw_box1_after = req->tgt_box1;
    req->map_raw_box2_after = req->tgt_box2;
    req->map_raw_box3_after = req->tgt_box3;
    req->map_cts0_after = req->tgt_cts0;
    req->map_cts1_after = req->tgt_cts1;
    req->map_cts2_after = req->tgt_cts2;
    req->map_ref_x_after = req->tgt_ref_x;
    req->map_ref_y_after = req->tgt_ref_y;
    req->map_value_x_after = req->tgt_value_x;
    req->map_value_y_after = req->tgt_value_y;
    req->map_ref_flags_after = req->tgt_ref_flags;
    req->map_value_flags_after = req->tgt_value_flags;
    req->map_sub_flags_after = req->tgt_sub_flags;
    copy_text(req->map_ref_text_after, sizeof(req->map_ref_text_after), req->tgt_ref_text);
    copy_text(req->value_text_after, sizeof(req->value_text_after), req->tgt_value_text);
    req->map_getter_called = 1;
    (void)get_box((void *)(uintptr_t)target, box, 0);
    req->map_getter_box0 = box[0];
    req->map_getter_box1 = box[1];
    req->map_getter_box2 = box[2];
    req->map_getter_box3 = box[3];
    req->map_redraw_attempted = 1;
    req->map_redraw_result = InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE) ? 1u : 0u;
    if (!collect_wire_list(req, wires, EXP3_PIN_SLOTS_MAX, &wc, &wf, &wl) ||
        wc != 0 || wf != 0 || wl != 0) {
        req->wire_list_count_after = wc;
        req->wire_list_first_after = wf;
        req->wire_list_last_after = wl;
        set_note(req, "after mapping U1:A the native WIRE list is nonempty; stop, do not add or retry");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    req->wire_list_count_after = wc;
    req->wire_list_first_after = wf;
    req->wire_list_last_after = wl;
    for (i = 0; i < 3; ++i) {
        if (!read_target_u32(req->tpin_record[i], &slot) || slot != 0) {
            set_note(req, "a pin link slot became nonempty after mapping U1:A alone; stop, do not add or retry");
            req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
            return 0;
        }
    }
    moved_ok =
        req->map_cts0_after == req->map_cts0_before + ux &&
        req->map_cts1_after == req->map_cts1_before && req->map_cts2_after == req->map_cts2_before &&
        req->map_ref_x_after == req->map_ref_x_before + ux &&
        req->map_ref_y_after == req->map_ref_y_before &&
        req->map_value_x_after == req->map_value_x_before + ux &&
        req->map_value_y_after == req->map_value_y_before &&
        ((req->map_ref_flags_before ^ req->map_ref_flags_after) & 1u) == 0 &&
        ((req->map_value_flags_before ^ req->map_value_flags_after) & 1u) == 0 &&
        ((req->map_sub_flags_before ^ req->map_sub_flags_after) & 1u) == 0 &&
        strcmp(req->map_ref_text_before, req->map_ref_text_after) == 0 &&
        strcmp(req->value_text_before, req->value_text_after) == 0 &&
        (req->tgt_ref_flags & 1u) != 0 && (req->tgt_value_flags & 1u) == 0 &&
        (req->tgt_sub_flags & 1u) == 0 &&
        req->map_getter_box0 == req->map_raw_box0_before + ux &&
        req->map_getter_box1 == req->map_raw_box1_before &&
        req->map_getter_box2 == req->map_raw_box2_before + ux &&
        req->map_getter_box3 == req->map_raw_box3_before;
    if (!moved_ok) {
        set_note(req, "native map returned, but U1:A translation/label/bounds readback failed; stop, do not retry");
        req->status = EXP3_STATUS_SINGLE_GATE_MOVE_MISMATCH;
        return 0;
    }
    set_note(req, "one native map moved the sole U1:A right before adding; native WIRE list empty and all three pin slots zero");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v25: guarded expansion of the proven direct initial placement from the
 * single-gate prototype to a planned six-gate, two-package layout.  The plan
 * is deliberately explicit: U1:A-D and U2:A-B occupy two columns by three
 * rows, at x=0 and x=3,000,000, which fits the normal maximized PDS viewport
 * with right-hand margin for every visible pin number.
 * Only the native creator's initial-geometry arguments place a gate;
 * there is no map/move call in any v25 command.
 *
 * The first gate is the original untouched U1:A at (0,0).  All other gates
 * are born at the coordinates below, with zero third geometry word.  Existing
 * gates are never repositioned.  Every creation, visibility change, readback
 * and save is bounded by native object/pin/WIRE list checks.
 */
#define EXP3_LAYOUT_GATES 6u
static const char *const exp3_layout_refs[EXP3_LAYOUT_GATES] = {
    "U1:A", "U1:B", "U1:C", "U1:D", "U2:A", "U2:B"
};
static const int32_t exp3_layout_x[EXP3_LAYOUT_GATES] = {
    0, 3000000, 0, 3000000, 0, 3000000
};
static const int32_t exp3_layout_y[EXP3_LAYOUT_GATES] = {
    0, 0, 2500000, 2500000, 5000000, 5000000
};

static int ig_inspect_allow_pending(EXP3_CTL_REQUEST *req) {
    int inspected = inspect_placement_state(req);
    if (!inspected &&
        req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
        req->status = EXP3_STATUS_OK;
        inspected = 1;
    }
    return inspected;
}

/*
 * Read each existing component's bounds through its verified read-only native
 * getter.  Raw +0x18/+0x1c/+0x20/+0x24 may temporarily hold [1,1,-1,-1] on a
 * newly created object until reload; the getter immediately returns usable
 * bounds.  Store those bounds in the existing mg_obj_box fields for this
 * command's evidence and overlap check only.  No raw field is written.
 */
static int mg_layout_read_live_boxes(EXP3_CTL_REQUEST *req, uint32_t n) {
    uint32_t i = 0;
    if (req->mg_count != n || n == 0 || n > EXP3_LAYOUT_GATES) return 0;
    for (i = 0; i < n; ++i) {
        uint32_t obj = req->mg_object[i], vptr = 0, getter_fn = 0, prologue = 0;
        uint32_t box[4] = {0, 0, 0, 0};
        EXP3_COMPONENT_GETBOX_FN get_box = 0;
        if (!read_target_u32(obj, &vptr) ||
            vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
            !read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
            getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
            !read_target_u32(getter_fn, &prologue) || prologue != 0x8bec8b55u) {
            return 0;
        }
        get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
        (void)get_box((void *)(uintptr_t)obj, box, 0);
        req->mg_obj_box0[i] = box[0];
        req->mg_obj_box1[i] = box[1];
        req->mg_obj_box2[i] = box[2];
        req->mg_obj_box3[i] = box[3];
    }
    return 1;
}

/*
 * Validate the exact planned prefix for this scratch.  expected_visible is 0
 * for the all-reference-only state, or 1 immediately after creating exactly
 * one new gate whose VALUE has not yet been hidden.  pins/CTS/device/labels
 * come from native getters and direct object fields already collected by
 * mg_read_all; boxes are refreshed by the verified read-only getter above.
 */
static int mg_layout_validate(EXP3_CTL_REQUEST *req, uint32_t n,
                              uint32_t expected_visible, int *visible_index) {
    uint32_t seen = 0, i = 0, j = 0, visible_count = 0;
    int vis = -1;
    if (visible_index != 0) *visible_index = -1;
    if (req->mg_count != n || n == 0 || n > EXP3_LAYOUT_GATES ||
        !mg_layout_read_live_boxes(req, n)) {
        return 0;
    }
    for (i = 0; i < n; ++i) {
        int found = -1;
        int32_t px = 0, py = 0;
        int32_t b0 = 0, b1 = 0, b2 = 0, b3 = 0;
        for (j = 0; j < n; ++j) {
            if ((seen & (1u << j)) == 0 && strcmp(req->mg_ref_text[i], exp3_layout_refs[j]) == 0) {
                found = (int)j;
                break;
            }
        }
        if (found < 0) return 0;
        j = (uint32_t)found;
        seen |= 1u << j;
        px = exp3_layout_x[j];
        py = exp3_layout_y[j];
        if (strcmp(req->mg_device_name[i], "74LS00") != 0 ||
            strcmp(req->mg_value_text[i], "74LS00") != 0 ||
            req->mg_cts0[i] != (uint32_t)px || req->mg_cts1[i] != (uint32_t)py ||
            req->mg_cts2[i] != 0 ||
            (req->mg_ref_flags[i] & 1u) == 0 ||
            (req->mg_sub_flags[i] & 1u) != 0 ||
            req->mg_pin_count[i] != 3 ||
            strcmp(req->mg_pin_labels[i][0], "A") != 0 ||
            strcmp(req->mg_pin_labels[i][1], "B") != 0 ||
            strcmp(req->mg_pin_labels[i][2], "Y") != 0 ||
            req->mg_pin_x[i][0] != px - 1270000 ||
            req->mg_pin_x[i][1] != px - 1270000 ||
            req->mg_pin_x[i][2] != px + 1270000 ||
            req->mg_pin_y[i][0] != py + 254000 ||
            req->mg_pin_y[i][1] != py - 254000 ||
            req->mg_pin_y[i][2] != py ||
            req->mg_ref_x[i] != px - 782320 || req->mg_ref_y[i] != py + 528320 ||
            req->mg_value_x[i] != px - 782320 || req->mg_value_y[i] != py - 528320 ||
            req->mg_sub_x[i] != px - 782320 || req->mg_sub_y[i] != py - 782320 ||
            req->mg_annotation_ptr[i] == 0 || req->mg_annotation_word54[i] != 4u) {
            return 0;
        }
        if ((req->mg_value_flags[i] & 1u) != 0) {
            visible_count++;
            vis = (int)j;
        }
        b0 = (int32_t)req->mg_obj_box0[i];
        b1 = (int32_t)req->mg_obj_box1[i];
        b2 = (int32_t)req->mg_obj_box2[i];
        b3 = (int32_t)req->mg_obj_box3[i];
        /* Native getter before reload may return either the conservative or
           normalized top edge; x extents and bottom edge are the same. */
        if (b0 != px - 1290320 || b2 != px + 1290320 || b3 != py + 880745 ||
            (b1 != py - 763270 && b1 != py - 528320)) {
            return 0;
        }
    }
    if (seen != ((1u << n) - 1u) || visible_count != expected_visible ||
        (expected_visible > 1u)) {
        return 0;
    }
    /* Signed conservative rectangle intersection: only positive gaps allowed. */
    for (i = 0; i < n; ++i) {
        int32_t ax0 = (int32_t)req->mg_obj_box0[i], ay0 = (int32_t)req->mg_obj_box1[i];
        int32_t ax1 = (int32_t)req->mg_obj_box2[i], ay1 = (int32_t)req->mg_obj_box3[i];
        for (j = i + 1; j < n; ++j) {
            int32_t bx0 = (int32_t)req->mg_obj_box0[j], by0 = (int32_t)req->mg_obj_box1[j];
            int32_t bx1 = (int32_t)req->mg_obj_box2[j], by1 = (int32_t)req->mg_obj_box3[j];
            if (ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1) return 0;
        }
    }
    if (visible_index != 0) *visible_index = vis;
    return 1;
}

/* v25/v26 command 25: one more gate, explicit reference + initial geometry only. */
static int mg_add_layout_gate_initial_once(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t old_obj[EXP3_LAYOUT_GATES] = {0};
    uint32_t slot_fn = 0, prologue = 0, pending = 0, pending_vptr = 0;
    uint32_t n = 0, i = 0, j = 0, ux = 0, uy = 0;
    int vis = -1, new_i = -1;
    req->mg_add_requested = 1;
    /*
     * v26 correction (E31): the native auto-reference branch with NULL was
     * only proven for the first addition. A second NULL addition produced a
     * duplicate U1:B. The creator already has an explicit reference argument;
     * pass the exact planned reference here for every new gate.
     */
    req->mg_add_used_null_reference = 0;
    req->ig_requested = 1;
    req->ig_initial_x = req->map_dx;
    req->ig_initial_y = req->map_dy;
    req->ig_initial_z = 0;
    if (!ig_inspect_allow_pending(req) || req->object_count < 2u ||
        req->object_count > EXP3_LAYOUT_GATES) {
        set_note(req, "planned creation requires an inspected native document with 1..5 existing gates; nothing called");
        req->status = EXP3_STATUS_LAYOUT_CREATE_MISMATCH;
        return 0;
    }
    n = req->object_count - 1u;
    if (!mg_read_all(req, n) || !mg_layout_validate(req, n, 0u, &vis) || vis != -1 ||
        req->map_dx != exp3_layout_x[n] || req->map_dy != exp3_layout_y[n] ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "six-gate two-column three-row plan requires all existing gates reference-only at the exact prior plan positions, next requested coordinate, and zero native wires/slots; nothing called");
        req->status = EXP3_STATUS_LAYOUT_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < n; ++i) old_obj[i] = req->mg_object[i];
    req->mg_old_ptr = old_obj[0];
    req->ig_old_cts0_before = req->mg_cts0[0];
    req->ig_old_cts1_before = req->mg_cts1[0];
    req->ig_old_cts2_before = req->mg_cts2[0];
    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "autodraw +0xc slot/RVA/prologue mismatch before planned direct creation; nothing called");
        req->status = EXP3_STATUS_LAYOUT_CREATE_MISMATCH;
        return 0;
    }
    req->mg_add_function = slot_fn;
    req->mg_add_function_rva = slot_fn - req->isis_module;
    req->mg_add_prologue = prologue;
    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    ux = (uint32_t)req->map_dx;
    uy = (uint32_t)req->map_dy;
    req->mg_add_called = 1;
    /* Only the native creator.  Its final three arguments are initial geometry. */
    create_one((void *)(uintptr_t)req->autodraw_ptr, box, exp3_layout_refs[n],
               (const char *)0, "74LS00", ux, uy, 0u);
    req->mg_add_box0 = box[0];
    req->mg_add_box1 = box[1];
    req->mg_add_box2 = box[2];
    req->mg_add_box3 = box[3];
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending);
    req->mg_new_pending = pending;
    if (pending != 0 && read_target_u32(pending, &pending_vptr)) {
        req->mg_new_vtable_rva = pending_vptr - req->isis_module;
    }
    if (!ig_inspect_allow_pending(req) || req->object_count != n + 2u ||
        req->pending_component != pending || pending == 0 ||
        req->mg_new_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !mg_read_all(req, n + 1u)) {
        set_note(req, "one planned creation returned, but native pending/list/class readback failed; stop, do not retry, hide or save");
        req->status = EXP3_STATUS_LAYOUT_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < n + 1u; ++i) {
        if (req->mg_object[i] == pending) new_i = (int)i;
    }
    for (i = 0; i < n; ++i) {
        int present = 0;
        for (j = 0; j < n + 1u; ++j) {
            if (req->mg_object[j] == old_obj[i]) present = 1;
        }
        if (!present) break;
    }
    if (i != n || new_i < 0 ||
        !mg_layout_validate(req, n + 1u, 1u, &vis) || vis < 0 ||
        req->mg_object[vis] != pending ||
        strcmp(req->mg_ref_text[new_i], exp3_layout_refs[n]) != 0 ||
        !mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "one planned creation returned, but old-object survival/new U-ref+CTS/pin/label/bounds or zero WIRE+slots failed; stop, do not retry, hide or save");
        req->status = EXP3_STATUS_LAYOUT_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one native creator call with the explicit planned reference placed the next 74LS00 gate directly at its planned empty XY; every prior gate stayed unchanged at its plan position; WIRE list and all pin slots empty; new VALUE still visible; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v25 command 26: hide VALUE on the one still-visible newly created gate. */
static int mg_hide_sole_visible_value_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0, proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t n = 0, prologue = 0, hidden_prologue = 0, flags = 0;
    uint32_t old_flags = 0, value_label = 0, hidden = 0;
    int vis = -1, vis_after = -1, old_i = -1;
    req->mg_hide_requested = 1;
    if (!ig_inspect_allow_pending(req) || req->object_count < 3u ||
        req->object_count > EXP3_LAYOUT_GATES + 1u) {
        set_note(req, "planned VALUE hide requires an inspected document with 2..6 native gates; nothing changed");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    n = req->object_count - 1u;
    if (!mg_read_all(req, n) || !mg_layout_validate(req, n, 1u, &vis) ||
        vis < 1 || vis >= (int)n || !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "planned VALUE hide requires exactly one newly born non-original gate VALUE visible, all others hidden on the exact plan, zero WIRE/slots; no label changed");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    old_i = vis == 0 ? 1 : 0;
    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        set_note(req, "PRIMS.dll is not loaded; no label changed");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0 ||
        (uint32_t)(uintptr_t)proc_setvisible != req->prims_module + EXP3_PRIMS_RVA_SETVISIBLE ||
        (uint32_t)(uintptr_t)proc_ishidden != req->prims_module + EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32((uint32_t)(uintptr_t)proc_setvisible, &prologue) ||
        !read_target_u32((uint32_t)(uintptr_t)proc_ishidden, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "LABEL exports/address/prologue differ; no label changed");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    req->setvisible_function = (uint32_t)(uintptr_t)proc_setvisible;
    req->setvisible_function_rva = req->setvisible_function - req->prims_module;
    req->setvisible_prologue = prologue;
    req->ishidden_function = (uint32_t)(uintptr_t)proc_ishidden;
    req->ishidden_function_rva = req->ishidden_function - req->prims_module;
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)req->setvisible_function;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)req->ishidden_function;
    old_flags = req->mg_value_flags[old_i];
    value_label = req->mg_object[vis] + EXP3_COMPONENT_VALUE_OFFSET;
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_index = (uint32_t)vis;
    req->mg_hide_value_flags_before = req->mg_value_flags[vis];
    req->mg_hide_value_hidden_before = hidden;
    req->mg_hide_old_value_flags_before = old_flags;
    if (hidden != 0 || (req->mg_value_flags[vis] & 1u) == 0) {
        set_note(req, "sole visible VALUE is not visible through native getter; no label changed");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    req->mg_hide_called = 1;
    set_visible((void *)(uintptr_t)value_label, 0);
    if (!read_target_u32(req->mg_object[vis] + EXP3_COMPONENT_VALUE_OFFSET +
                         EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags) ||
        !read_target_u32(req->mg_object[old_i] + EXP3_COMPONENT_VALUE_OFFSET +
                         EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &old_flags)) {
        set_note(req, "native setvisible returned, but post-read of compact flags failed");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_value_flags_after = flags;
    req->mg_hide_value_hidden_after = hidden;
    req->mg_hide_old_value_flags_after = old_flags;
    if ((flags & 1u) != 0 || hidden == 0 || old_flags != req->mg_hide_old_value_flags_before) {
        set_note(req, "one native setvisible(0) returned, but VALUE hidden/old-value unchanged readback failed; stop, do not retry");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    if (!mg_read_all(req, n) || !mg_layout_validate(req, n, 0u, &vis_after) ||
        vis_after != -1 || !mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "setvisible returned, but final all-hidden plan geometry/labels/pins or zero WIRE/slots readback failed; stop, do not save");
        req->status = EXP3_STATUS_LAYOUT_HIDE_MISMATCH;
        return 0;
    }
    set_note(req, "one native LABEL::setvisible(VALUE,0) hid only the newest gate VALUE, data preserved; all gates reference-only on the exact plan; native WIRE list and every pin slot still empty");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v25 command 27: pure read-only validation of the current planned prefix. */
static int mg_inspect_layout_readonly(EXP3_CTL_REQUEST *req) {
    uint32_t n = 0;
    int vis = -1;
    req->mg_inspect_requested = 1;
    if (!ig_inspect_allow_pending(req) || req->object_count < 2u ||
        req->object_count > EXP3_LAYOUT_GATES + 1u) {
        set_note(req, "planned layout read-only inspection requires 1..6 native gates in the inspected document");
        req->status = EXP3_STATUS_LAYOUT_READ_MISMATCH;
        return 0;
    }
    n = req->object_count - 1u;
    if (!mg_read_all(req, n) || !mg_layout_validate(req, n, 0u, &vis) || vis != -1 ||
        !mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "planned layout read-only inspection expected the exact reference-only plan prefix, canonical native labels/pins/bounds and zero native WIRE/pin links; failed");
        req->status = EXP3_STATUS_LAYOUT_READ_MISMATCH;
        return 0;
    }
    set_note(req, "read-only: every existing gate is native 74LS00 at its exact plan position with reference visible, VALUE text 74LS00 preserved hidden, subckt hidden; native WIRE list and all pin slots empty");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v25 command 28: save only the fully read-back six-gate planned layout. */
static int mg_save_layout_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    int vis = -1;
    if (!ig_inspect_allow_pending(req) || req->object_count != EXP3_LAYOUT_GATES + 1u ||
        !mg_read_all(req, EXP3_LAYOUT_GATES) ||
        !mg_layout_validate(req, EXP3_LAYOUT_GATES, 0u, &vis) || vis != -1 ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "save refused: expected exactly six 74LS00 gates U1:A-D/U2:A-B reference-only at the planned three-row positions, zero native WIRE and pin links, final pending allowed; nothing saved");
        req->status = EXP3_STATUS_LAYOUT_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) return 0;
    req->mg_save_attempted = 1;
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "six-gate layout native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "six-gate layout native save returned nonzero but target file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the verified six-gate two-package 74LS00 planned layout to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v29: one RES direct-placement probe, explicitly authorized after the v28
 * six-gate milestone.  The six existing 74LS00 gates are never moved, hidden
 * or otherwise edited here.  The sole native creator call appends R1/RES at
 * one fixed, pre-planned blank coordinate with reference="R1", value=NULL,
 * device="RES", initial geometry=(x,y,0).  VALUE is later hidden only by one
 * native LABEL::setvisible call.  No wire/draw/map/model/ERC/simulation code
 * is added or called.
 */
#define EXP3_RES_LAYOUT_COUNT 7u
#define EXP3_RES_LAYOUT_GATES 6u
#define EXP3_RES_LAYOUT_X (-3000000)
#define EXP3_RES_LAYOUT_Y 1000000

static int rg_read_live_boxes(EXP3_CTL_REQUEST *req, uint32_t n) {
    uint32_t i = 0;
    if (req->mg_count != n || n == 0 || n > EXP3_MULTI_COMPONENTS_MAX) return 0;
    for (i = 0; i < n; ++i) {
        uint32_t obj = req->mg_object[i], vptr = 0, getter_fn = 0, prologue = 0;
        uint32_t box[4] = {0, 0, 0, 0};
        EXP3_COMPONENT_GETBOX_FN get_box = 0;
        if (!read_target_u32(obj, &vptr) ||
            vptr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
            !read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
            getter_fn != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETBOX ||
            !read_target_u32(getter_fn, &prologue) || prologue != 0x8bec8b55u) {
            return 0;
        }
        get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
        (void)get_box((void *)(uintptr_t)obj, box, 0);
        req->mg_obj_box0[i] = box[0];
        req->mg_obj_box1[i] = box[1];
        req->mg_obj_box2[i] = box[2];
        req->mg_obj_box3[i] = box[3];
    }
    return 1;
}

static int rg_boxes_intersect(int32_t ax0, int32_t ay0, int32_t ax1, int32_t ay1,
                              int32_t bx0, int32_t by0, int32_t bx1, int32_t by1) {
    return ax0 < bx1 && bx0 < ax1 && ay0 < by1 && by0 < ay1;
}

/*
 * Validate exactly six original native 74LS00 gates (in any list order) plus
 * one native RES with explicit R1/default-10k text.  res_visible is 1 only
 * between creation and the single hide; every gate VALUE stays hidden.
 * Pin positions/labels and box extents are read back from the live objects;
 * the raw cached box is deliberately not used as geometry truth.
 */
static int rg_validate_gates_and_res(EXP3_CTL_REQUEST *req, uint32_t res_visible) {
    uint32_t i = 0, j = 0, seen = 0, gate_indices[EXP3_RES_LAYOUT_GATES] = {0};
    uint32_t n_gates = 0, res_i = 0, res_count = 0;
    if (req->mg_count != EXP3_RES_LAYOUT_COUNT ||
        !rg_read_live_boxes(req, EXP3_RES_LAYOUT_COUNT)) {
        return 0;
    }
    for (i = 0; i < EXP3_RES_LAYOUT_COUNT; ++i) {
        if (strcmp(req->mg_device_name[i], "74LS00") == 0) {
            int found = -1;
            int32_t px = 0, py = 0, b0 = 0, b1 = 0, b2 = 0, b3 = 0;
            for (j = 0; j < EXP3_RES_LAYOUT_GATES; ++j) {
                if ((seen & (1u << j)) == 0 &&
                    strcmp(req->mg_ref_text[i], exp3_layout_refs[j]) == 0) {
                    found = (int)j;
                    break;
                }
            }
            if (found < 0) return 0;
            j = (uint32_t)found;
            seen |= 1u << j;
            gate_indices[n_gates++] = i;
            px = exp3_layout_x[j];
            py = exp3_layout_y[j];
            if (strcmp(req->mg_value_text[i], "74LS00") != 0 ||
                req->mg_cts0[i] != (uint32_t)px || req->mg_cts1[i] != (uint32_t)py ||
                req->mg_cts2[i] != 0 ||
                (req->mg_ref_flags[i] & 1u) == 0 ||
                (req->mg_value_flags[i] & 1u) != 0 ||
                (req->mg_sub_flags[i] & 1u) != 0 ||
                req->mg_pin_count[i] != 3 ||
                strcmp(req->mg_pin_labels[i][0], "A") != 0 ||
                strcmp(req->mg_pin_labels[i][1], "B") != 0 ||
                strcmp(req->mg_pin_labels[i][2], "Y") != 0 ||
                req->mg_pin_x[i][0] != px - 1270000 ||
                req->mg_pin_x[i][1] != px - 1270000 ||
                req->mg_pin_x[i][2] != px + 1270000 ||
                req->mg_pin_y[i][0] != py + 254000 ||
                req->mg_pin_y[i][1] != py - 254000 ||
                req->mg_pin_y[i][2] != py ||
                req->mg_ref_x[i] != px - 782320 || req->mg_ref_y[i] != py + 528320 ||
                req->mg_value_x[i] != px - 782320 || req->mg_value_y[i] != py - 528320 ||
                req->mg_sub_x[i] != px - 782320 || req->mg_sub_y[i] != py - 782320 ||
                req->mg_annotation_ptr[i] == 0 || req->mg_annotation_word54[i] != 4u) {
                return 0;
            }
            b0 = (int32_t)req->mg_obj_box0[i];
            b1 = (int32_t)req->mg_obj_box1[i];
            b2 = (int32_t)req->mg_obj_box2[i];
            b3 = (int32_t)req->mg_obj_box3[i];
            if (b0 != px - 1290320 || b2 != px + 1290320 || b3 != py + 880745 ||
                (b1 != py - 763270 && b1 != py - 528320)) {
                return 0;
            }
        } else if (strcmp(req->mg_device_name[i], "RES") == 0) {
            if (res_count != 0) return 0;
            res_i = i;
            res_count++;
        } else {
            return 0;
        }
    }
    if (seen != 0x3fu || n_gates != EXP3_RES_LAYOUT_GATES || res_count != 1u) return 0;
    {
        uint32_t ires = res_i;
        int32_t px = EXP3_RES_LAYOUT_X, py = EXP3_RES_LAYOUT_Y;
        int32_t b0 = (int32_t)req->mg_obj_box0[ires];
        int32_t b1 = (int32_t)req->mg_obj_box1[ires];
        int32_t b2 = (int32_t)req->mg_obj_box2[ires];
        int32_t b3 = (int32_t)req->mg_obj_box3[ires];
        if (strcmp(req->mg_ref_text[ires], "R1") != 0 ||
            strcmp(req->mg_value_text[ires], "10k") != 0 ||
            req->mg_cts0[ires] != (uint32_t)px || req->mg_cts1[ires] != (uint32_t)py ||
            req->mg_cts2[ires] != 0 ||
            (req->mg_ref_flags[ires] & 1u) == 0 ||
            (((req->mg_value_flags[ires] & 1u) != 0) ? 1u : 0u) != res_visible ||
            (req->mg_sub_flags[ires] & 1u) != 0 ||
            req->mg_pin_count[ires] != 2 ||
            strcmp(req->mg_pin_labels[ires][0], "1") != 0 ||
            strcmp(req->mg_pin_labels[ires][1], "2") != 0 ||
            req->mg_pin_x[ires][0] != px - 508000 || req->mg_pin_y[ires][0] != py ||
            req->mg_pin_x[ires][1] != px + 762000 || req->mg_pin_y[ires][1] != py ||
            req->mg_ref_x[ires] != px - 274320 || req->mg_ref_y[ires] != py + 121920 ||
            req->mg_value_x[ires] != px - 274320 || req->mg_value_y[ires] != py - 121920 ||
            req->mg_sub_x[ires] != px - 274320 || req->mg_sub_y[ires] != py - 375920 ||
            b0 != px - 528320 || b2 != px + 782320 || b3 != py + 474345 ||
            (res_visible != 0 ? (b1 != py - 356870)
                              : (b1 != py - 356870 && b1 != py - 121920))) {
            return 0;
        }
        for (i = 0; i < n_gates; ++i) {
            uint32_t gi = gate_indices[i];
            if (rg_boxes_intersect(b0, b1, b2, b3,
                                   (int32_t)req->mg_obj_box0[gi],
                                   (int32_t)req->mg_obj_box1[gi],
                                   (int32_t)req->mg_obj_box2[gi],
                                   (int32_t)req->mg_obj_box3[gi])) {
                return 0;
            }
        }
        for (i = 0; i < n_gates; ++i) {
            uint32_t ai = gate_indices[i];
            for (j = i + 1u; j < n_gates; ++j) {
                uint32_t bi = gate_indices[j];
                if (rg_boxes_intersect((int32_t)req->mg_obj_box0[ai],
                                       (int32_t)req->mg_obj_box1[ai],
                                       (int32_t)req->mg_obj_box2[ai],
                                       (int32_t)req->mg_obj_box3[ai],
                                       (int32_t)req->mg_obj_box0[bi],
                                       (int32_t)req->mg_obj_box1[bi],
                                       (int32_t)req->mg_obj_box2[bi],
                                       (int32_t)req->mg_obj_box3[bi])) {
                    return 0;
                }
            }
        }
    }
    return 1;
}

/* v29 command 29: append exactly one library-default RES directly at the fixed blank spot. */
static int rg_add_res_initial_once(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    uint32_t old_obj[EXP3_RES_LAYOUT_GATES] = {0};
    uint32_t slot_fn = 0, prologue = 0, pending = 0, pending_vptr = 0;
    uint32_t i = 0, j = 0, ux = 0, uy = 0;
    int vis = -1, new_i = -1;
    req->rg_requested = 1;
    req->mg_add_requested = 1;
    req->ig_requested = 1;
    req->ig_initial_x = req->map_dx;
    req->ig_initial_y = req->map_dy;
    req->ig_initial_z = 0;
    req->rg_value_param_null = 1;
    req->mg_add_used_null_reference = 0;
    if (req->map_dx != EXP3_RES_LAYOUT_X || req->map_dy != EXP3_RES_LAYOUT_Y) {
        set_note(req, "v29 RES probe accepts only its single planned blank coordinate (-3000000,1000000); nothing called");
        req->status = EXP3_STATUS_RES_CREATE_MISMATCH;
        return 0;
    }
    if (!inspect_placement_state(req) ||
        req->checks != EXP3_INSPECT_EXPECTED_CHECKS || req->pending_component != 0 ||
        req->object_count != EXP3_RES_LAYOUT_COUNT ||
        !mg_read_all(req, EXP3_RES_LAYOUT_GATES) ||
        !mg_layout_validate(req, EXP3_RES_LAYOUT_GATES, 0u, &vis) || vis != -1 ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "RES creation requires fresh six-gate reference-only exact plan with empty pending/WIRE/slots; nothing called");
        req->status = EXP3_STATUS_RES_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < EXP3_RES_LAYOUT_GATES; ++i) old_obj[i] = req->mg_object[i];
    req->mg_old_ptr = old_obj[0];
    req->ig_old_cts0_before = req->mg_cts0[0];
    req->ig_old_cts1_before = req->mg_cts1[0];
    req->ig_old_cts2_before = req->mg_cts2[0];
    if (!read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "autodraw +0xc slot/RVA/prologue mismatch before RES creation; nothing called");
        req->status = EXP3_STATUS_RES_CREATE_MISMATCH;
        return 0;
    }
    req->mg_add_function = slot_fn;
    req->mg_add_function_rva = slot_fn - req->isis_module;
    req->mg_add_prologue = prologue;
    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    ux = (uint32_t)req->map_dx;
    uy = (uint32_t)req->map_dy;
    req->rg_called = 1;
    req->mg_add_called = 1;
    /*
     * One native creator call only.  reference is explicit "R1"; value is
     * NULL so Proteus supplies the RES library default text "10k"; device is
     * RES; the final three args are the initial (x,y,z) geometry dwords.
     */
    create_one((void *)(uintptr_t)req->autodraw_ptr, box, "R1", (const char *)0,
               "RES", ux, uy, 0u);
    req->mg_add_box0 = box[0];
    req->mg_add_box1 = box[1];
    req->mg_add_box2 = box[2];
    req->mg_add_box3 = box[3];
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending);
    req->mg_new_pending = pending;
    if (pending != 0 && read_target_u32(pending, &pending_vptr)) {
        req->mg_new_vtable_rva = pending_vptr - req->isis_module;
    }
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        req->pending_component != pending || pending == 0 ||
        req->mg_new_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT)) {
        set_note(req, "one RES creator call returned, but pending/list/class/readback failed; stop, do not retry or hide/save");
        req->status = EXP3_STATUS_RES_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < EXP3_RES_LAYOUT_COUNT; ++i) {
        if (req->mg_object[i] == pending) new_i = (int)i;
    }
    req->rg_called_index = new_i < 0 ? 0xffffffffu : (uint32_t)new_i;
    for (i = 0; i < EXP3_RES_LAYOUT_GATES; ++i) {
        int present = 0;
        for (j = 0; j < EXP3_RES_LAYOUT_COUNT; ++j) {
            if (req->mg_object[j] == old_obj[i]) present = 1;
        }
        if (!present) break;
    }
    if (i != EXP3_RES_LAYOUT_GATES || new_i < 0 ||
        !rg_validate_gates_and_res(req, 1u) ||
        req->mg_object[new_i] != pending ||
        !mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "RES creation returned, but old six gates/new R1 field, geometry, pins, labels, bounds, WIRE0/slots0 readback failed; stop, do not retry or hide/save");
        req->status = EXP3_STATUS_RES_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one native creator call added explicit R1/RES with value argument NULL at the fixed planned blank coordinate; old six gates unchanged; new VALUE visible as 10k; WIRE list and all pin slots empty; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v29 command 30: hide only the sole newly created RES VALUE, once. */
static int rg_hide_new_res_value_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0, proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t old_obj[EXP3_RES_LAYOUT_COUNT] = {0};
    uint32_t old_value_flags[EXP3_RES_LAYOUT_COUNT] = {0};
    uint32_t i = 0, j = 0, res_i = 0, prologue = 0, hidden_prologue = 0, flags = 0;
    uint32_t value_label = 0, hidden = 0;
    req->mg_hide_requested = 1;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 1u) ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "RES VALUE hide requires exact six gates plus one visible new R1, WIRE0/slots0; no label changed");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    for (i = 0; i < EXP3_RES_LAYOUT_COUNT; ++i) {
        old_obj[i] = req->mg_object[i];
        old_value_flags[i] = req->mg_value_flags[i];
        if (strcmp(req->mg_device_name[i], "RES") == 0 &&
            strcmp(req->mg_ref_text[i], "R1") == 0) {
            res_i = i;
        }
    }
    prims = GetModuleHandleA("PRIMS.dll");
    req->prims_module = (uint32_t)(uintptr_t)prims;
    if (prims == 0) {
        req->last_error = GetLastError();
        set_note(req, "PRIMS.dll is not loaded; RES label unchanged");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (proc_setvisible == 0 || proc_ishidden == 0 ||
        (uint32_t)(uintptr_t)proc_setvisible != req->prims_module + EXP3_PRIMS_RVA_SETVISIBLE ||
        (uint32_t)(uintptr_t)proc_ishidden != req->prims_module + EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32((uint32_t)(uintptr_t)proc_setvisible, &prologue) ||
        !read_target_u32((uint32_t)(uintptr_t)proc_ishidden, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "LABEL exports/address/prologue differ; RES label unchanged");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    req->setvisible_function = (uint32_t)(uintptr_t)proc_setvisible;
    req->setvisible_function_rva = req->setvisible_function - req->prims_module;
    req->setvisible_prologue = prologue;
    req->ishidden_function = (uint32_t)(uintptr_t)proc_ishidden;
    req->ishidden_function_rva = req->ishidden_function - req->prims_module;
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)req->setvisible_function;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)req->ishidden_function;
    value_label = req->mg_object[res_i] + EXP3_COMPONENT_VALUE_OFFSET;
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_index = res_i;
    req->mg_hide_value_flags_before = old_value_flags[res_i];
    req->mg_hide_value_hidden_before = hidden;
    req->mg_hide_old_value_flags_before = old_value_flags[0];
    if (hidden != 0 || (old_value_flags[res_i] & 1u) == 0) {
        set_note(req, "new R1 VALUE is not visible through native getter; no label changed");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    req->mg_hide_called = 1;
    set_visible((void *)(uintptr_t)value_label, 0);
    if (!read_target_u32(req->mg_object[res_i] + EXP3_COMPONENT_VALUE_OFFSET +
                         EXP3_LABEL_HIDDEN_FLAGS_OFFSET, &flags)) {
        set_note(req, "native setvisible returned, but RES VALUE flag readback failed; stop, do not retry");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)value_label);
    req->mg_hide_value_flags_after = flags;
    req->mg_hide_value_hidden_after = hidden;
    if ((flags & 1u) != 0 || hidden == 0 ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u)) {
        set_note(req, "one native setvisible(0) returned, but hidden R1/default-text/geometry or six-gate readback failed; stop, do not retry or save");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    for (i = 0; i < EXP3_RES_LAYOUT_COUNT; ++i) {
        int found = -1;
        for (j = 0; j < EXP3_RES_LAYOUT_COUNT; ++j) {
            if (req->mg_object[j] == old_obj[i]) found = (int)j;
        }
        if (found < 0 || (i != res_i &&
                          req->mg_value_flags[found] != old_value_flags[i])) {
            set_note(req, "post-hide readback lost a prior object or changed a prior VALUE flag; stop, do not retry or save");
            req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
            return 0;
        }
        if (i == 0) req->mg_hide_old_value_flags_after = req->mg_value_flags[found];
    }
    req->mg_hide_called = 1;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    if (!mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "post-hide native WIRE list or any pin slot is not empty; stop, do not save");
        req->status = EXP3_STATUS_RES_HIDE_MISMATCH;
        return 0;
    }
    set_note(req, "one native LABEL::setvisible(R1 VALUE,0) hid only new RES VALUE; text 10k and six hidden gate VALUEs preserved; old objects/geometry unchanged; WIRE list and all pin slots empty");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v29 command 31: pure read-only validation of six gates plus hidden R1/RES. */
static int rg_inspect_res_layout_readonly(EXP3_CTL_REQUEST *req) {
    req->mg_inspect_requested = 1;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        !mg_require_no_wires_or_slots(req, 1)) {
        set_note(req, "read-only inspection expected six unchanged reference-only 74LS00 gates plus hidden R1/RES(REF-only,10k preserved) at the fixed blank coordinate, with WIRE0/slots0; failed");
        req->status = EXP3_STATUS_RES_READ_MISMATCH;
        return 0;
    }
    set_note(req, "read-only: six exact native74LS00 gates unchanged plus native RES R1 at (-3000000,1000000), VALUE/SUB hidden and 10k text preserved; boxes disjoint; native WIRE list and all pin slots empty");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/* v29 command 32: guarded native save to a brand-new output path. */
static int rg_save_res_layout_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "save refused: expected six unchanged reference-only gates plus hidden R1/RES on exact plan and zero native WIRE/pin links; nothing saved");
        req->status = EXP3_STATUS_RES_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) return 0;
    req->mg_save_attempted = 1;
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "RES layout native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "RES layout native save returned nonzero but target file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the verified six unchanged 74LS00 gates plus newly placed reference-only RES R1 to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v30: user explicitly stopped further placement and asked to start wiring.
 * First real signal wire on the isolated v29 copy:
 *   U1:A native output Y (sheet pin 3) (1270000, 0)
 *      -> U1:B native input B (sheet pin 5) (1730000, -254000)
 * This is N1 into U1:B of the majority-vote NAND network. The caller supplies
 * the two pin coordinates; the native drawWire entry itself auto-orthogonalizes
 * them into a three-point/two-segment L route: horizontal (1270000,0)->
 * (1730000,0), then vertical down along the target pin's own lead to its tip
 * (1730000,-254000). That observed native normalization is what v31 validates.
 * One call to the already-verified native drawWire entry, no retries. No other
 * wire, move, component creation, power, model, ERC or simulation is added.
 */
static int rg_find_index(EXP3_CTL_REQUEST *req, const char *ref, const char *device) {
    uint32_t i = 0;
    for (i = 0; i < req->mg_count; ++i) {
        if (strcmp(req->mg_ref_text[i], ref) == 0 &&
            strcmp(req->mg_device_name[i], device) == 0) return (int)i;
    }
    return -1;
}

static int rg_validate_first_wire(EXP3_CTL_REQUEST *req) {
    uint32_t wires[EXP3_PIN_SLOTS_MAX] = {0};
    uint32_t count = 0, first = 0, last = 0, i = 0, j = 0;
    SIZE_T got = 0;
    int ia = -1, ib = -1, attached = 0, forward = 0, reverse = 0;
    uint32_t rec_y = 0, rec_b = 0, obj_a = 0, obj_b = 0;
    int32_t route_points[6] = {0, 0, 0, 0, 0, 0};
    if (req->mg_count != EXP3_RES_LAYOUT_COUNT) return 0;
    ia = rg_find_index(req, "U1:A", "74LS00");
    ib = rg_find_index(req, "U1:B", "74LS00");
    if (ia < 0 || ib < 0) return 0;
    rec_y = req->mg_pin_record[ia][2];
    rec_b = req->mg_pin_record[ib][1];
    obj_a = req->mg_object[ia];
    obj_b = req->mg_object[ib];
    if (rec_y == 0 || rec_b == 0 || rec_y == rec_b ||
        req->mg_pin_x[ia][2] != 1270000 || req->mg_pin_y[ia][2] != 0 ||
        req->mg_pin_x[ib][1] != 1730000 || req->mg_pin_y[ib][1] != -254000) {
        return 0;
    }
    if (!collect_wire_list(req, wires, EXP3_PIN_SLOTS_MAX, &count, &first, &last) ||
        count != 1u || first == 0 || last == 0 || first != last) {
        return 0;
    }
    req->wire_list_count_after = count;
    req->wire_list_first_after = first;
    req->wire_list_last_after = last;
    req->wire_ptr = wires[0];
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)req->wire_ptr,
                           req->wire_raw, sizeof(req->wire_raw), &got) ||
        got != sizeof(req->wire_raw)) {
        return 0;
    }
    req->wire_vtable_rva = req->wire_raw[0] - req->isis_module;
    req->wire_flags = req->wire_raw[EXP3_WIRE_FLAGS_OFFSET / 4u];
    req->wire_x1 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT1_OFFSET / 4u];
    req->wire_y1 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT1_Y_OFFSET / 4u];
    req->wire_owner1 = req->wire_raw[EXP3_WIRE_OWNER1_OFFSET / 4u];
    req->wire_ref1 = req->wire_raw[EXP3_WIRE_REF1_OFFSET / 4u];
    req->wire_x2 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT2_X_OFFSET / 4u];
    req->wire_y2 = (int32_t)req->wire_raw[EXP3_WIRE_ENDPOINT2_Y_OFFSET / 4u];
    req->wire_owner2 = req->wire_raw[EXP3_WIRE_OWNER2_OFFSET / 4u];
    req->wire_ref2 = req->wire_raw[EXP3_WIRE_REF2_OFFSET / 4u];
    req->wire_kind = req->wire_raw[EXP3_WIRE_KIND_OFFSET / 4u];
    req->wire_route_ptr = req->wire_raw[EXP3_WIRE_ROUTE_PTR_OFFSET / 4u];
    req->wire_route_count = req->wire_raw[EXP3_WIRE_ROUTE_COUNT_OFFSET / 4u];
    if (!read_target_u32(req->wire_ref1, &req->wire_ref1_first) ||
        !read_target_u32(req->wire_ref2, &req->wire_ref2_first) ||
        req->wire_vtable_rva != EXP3_ISIS_RVA_WIRE_VTABLE ||
        req->wire_kind != 0 || req->wire_ref1 == 0 || req->wire_ref2 == 0 ||
        req->wire_ref1 == req->wire_ref2 ||
        req->wire_ref1_first != req->wire_ptr ||
        req->wire_ref2_first != req->wire_ptr) {
        return 0;
    }
    forward = (req->wire_ref1 == rec_y && req->wire_ref2 == rec_b &&
               req->wire_owner1 == obj_a && req->wire_owner2 == obj_b &&
               req->wire_x1 == 1270000 && req->wire_y1 == 0 &&
               req->wire_x2 == 1730000 && req->wire_y2 == -254000);
    reverse = (req->wire_ref1 == rec_b && req->wire_ref2 == rec_y &&
               req->wire_owner1 == obj_b && req->wire_owner2 == obj_a &&
               req->wire_x1 == 1730000 && req->wire_y1 == -254000 &&
               req->wire_x2 == 1270000 && req->wire_y2 == 0);
    if (!forward && !reverse) return 0;
    for (i = 0; i < req->mg_count; ++i) {
        for (j = 0; j < req->mg_pin_count[i]; ++j) {
            uint32_t record = req->mg_pin_record[i][j], slot = 0, expected = 0;
            if (!read_target_u32(record, &slot)) return 0;
            if (record == req->wire_ref1 || record == req->wire_ref2) {
                expected = req->wire_ptr;
                attached++;
            }
            if (slot != expected) return 0;
        }
    }
    if (attached != 2 || req->wire_route_ptr == 0 || req->wire_route_count != 2u) return 0;
    if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)req->wire_route_ptr,
                           route_points, sizeof(route_points), &got) ||
        got != sizeof(route_points) ||
        !((forward &&
           route_points[0] == 1270000 && route_points[1] == 0 &&
           route_points[2] == 1730000 && route_points[3] == 0 &&
           route_points[4] == 1730000 && route_points[5] == -254000) ||
          (reverse &&
           route_points[0] == 1730000 && route_points[1] == -254000 &&
           route_points[2] == 1730000 && route_points[3] == 0 &&
           route_points[4] == 1270000 && route_points[5] == 0))) {
        return 0;
    }
    return 1;
}

static int rg_draw_first_gate_wire_once(EXP3_CTL_REQUEST *req) {
    uint32_t function = 0, rva = 0, prologue = 0;
    EXP3_AUTODRAW_DRAW_WIRE_FN draw_wire = 0;
    req->draw_wire_requested = 1;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        !mg_require_no_wires_or_slots(req, 0)) {
        set_note(req, "v30 first-wire guard requires the exact seven-component v29 state with zero WIRE/20 empty pin slots; draw not called");
        req->status = EXP3_STATUS_FIRST_WIRE_MISMATCH;
        return 0;
    }
    if (!verify_draw_wire_entry(req, &function, &rva, &prologue)) {
        set_note(req, "current ISISAUTODRAW +0x20 slot/function differs from analyzed draw entry; draw not called");
        req->status = EXP3_STATUS_FIRST_WIRE_MISMATCH;
        return 0;
    }
    req->draw_wire_function = function;
    req->draw_wire_function_rva = rva;
    req->draw_wire_prologue = prologue;
    req->draw_wire_x1 = 1270000;
    req->draw_wire_y1 = 0;
    req->draw_wire_x2 = 1730000;
    req->draw_wire_y2 = -254000;
    draw_wire = (EXP3_AUTODRAW_DRAW_WIRE_FN)(uintptr_t)function;
    req->draw_wire_called = 1;
    req->draw_wire_result = (uint32_t)(int32_t)
        draw_wire((void *)(uintptr_t)req->autodraw_ptr,
                  1270000, 0, 1730000, -254000,
                  (uint32_t *)0, 0u, 0u, (void *)0);
    if (!mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        req->draw_wire_result == 0 ||
        !rg_validate_first_wire(req)) {
        set_note(req, "one native drawWire returned, but WIRE list/endpoints/owners/backlinks/route/unchanged components readback failed; stop, do not retry or save");
        req->status = EXP3_STATUS_FIRST_WIRE_MISMATCH;
        return 0;
    }
    set_note(req, "one native drawWire call made first actual signal connection: U1:A output Y sheet pin3 at (1270000,0) to U1:B input B sheet pin5 at (1730000,-254000); exactly one WIRE, both endpoint backlinks, all other 18 pins empty; native normalized three-point L route via (1730000,0); not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static int rg_inspect_first_wire_readonly(EXP3_CTL_REQUEST *req) {
    req->mg_inspect_requested = 1;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        !rg_validate_first_wire(req)) {
        set_note(req, "read-only inspection expected unchanged seven components plus exactly one real WIRE U1:A.Y<->U1:B.B with correct owners/backlinks/native normalized three-point route and 18 other slots zero; failed");
        req->status = EXP3_STATUS_FIRST_WIRE_MISMATCH;
        return 0;
    }
    req->wire_list_count_before = req->wire_list_count_after;
    req->wire_list_first_before = req->wire_list_first_after;
    req->wire_list_last_before = req->wire_list_last_after;
    set_note(req, "read-only: unchanged v29 seven components plus exactly one WIRE from U1:A.Y(sheet3) to U1:B.B(sheet5), matching owners/backlinks/native normalized three-point route; other 18 pin slots empty; no write methods called");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static int rg_save_first_wire_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    if (!ig_inspect_allow_pending(req) ||
        req->object_count != EXP3_RES_LAYOUT_COUNT + 1u ||
        !mg_read_all(req, EXP3_RES_LAYOUT_COUNT) ||
        !rg_validate_gates_and_res(req, 0u) ||
        !rg_validate_first_wire(req)) {
        set_note(req, "save refused: expected exact seven-component v29 state plus verified sole WIRE U1:A.Y<->U1:B.B; nothing saved");
        req->status = EXP3_STATUS_FIRST_WIRE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "an absolute output .pdsprj path is required; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "output path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite an existing output file; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "SetCurrentDirectory failed before save; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) return 0;
    req->mg_save_attempted = 1;
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0) {
        set_note(req, "first-wire native save returned 0");
        req->status = EXP3_STATUS_SAVE_FAILED;
        return 0;
    }
    if (req->file_exists_after == 0) {
        set_note(req, "first-wire native save returned nonzero but target file was not found");
        req->status = EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "native save copied the verified v29 seven components plus the single real wire U1:A.Y(sheet3)->U1:B.B(sheet5) to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v32 document-driven operations.  These helpers only call the same native
 * getters and the already measured native creator/LABEL visibility/drawWire/
 * save entries.  They never write into an existing target object and never
 * modify a project file directly.  All write commands issue at most one call
 * and have no retry loop.
 */
static int g_collect_pins(EXP3_CTL_REQUEST *req, uint32_t index, uint32_t component) {
    uint32_t vptr = 0, count_fn_addr = 0, point_fn_addr = 0, label_fn_addr = 0;
    uint32_t prologue = 0, records_base = 0, i = 0, link = 0;
    int32_t count = 0;
    EXP3_COMPONENT_PINCOUNT_FN count_fn = 0;
    EXP3_COMPONENT_GETPOINT_FN point_fn = 0;
    EXP3_COMPONENT_PINLABEL_FN label_fn = 0;
    if (index >= EXP3_G_MAX_COMPONENTS ||
        (req->g_vtable_rva[index] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         req->g_vtable_rva[index] != EXP3_ISIS_RVA_ACTIVE_VTABLE) ||
        !read_target_u32(component, &vptr) ||
        (vptr - req->isis_module != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         vptr - req->isis_module != EXP3_ISIS_RVA_ACTIVE_VTABLE) ||
        !read_target_u32(vptr + 0x8cu, &count_fn_addr) ||
        !read_target_u32(vptr + 0x94u, &point_fn_addr) ||
        !read_target_u32(vptr + 0x98u, &label_fn_addr) ||
        count_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINCOUNT ||
        point_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_GETPOINT ||
        label_fn_addr != req->isis_module + EXP3_ISIS_RVA_COMPONENT_PINLABEL ||
        !read_target_u32(count_fn_addr, &prologue) || prologue != 0x026c818bu ||
        !read_target_u32(point_fn_addr, &prologue) || prologue != 0x8dec8b55u ||
        !read_target_u32(label_fn_addr, &prologue) || prologue != 0x53ec8b55u ||
        !read_target_u32(component + EXP3_COMPONENT_PIN_RECORD_OFFSET, &records_base) ||
        records_base == 0) {
        return 0;
    }
    count_fn = (EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn_addr;
    point_fn = (EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn_addr;
    label_fn = (EXP3_COMPONENT_PINLABEL_FN)(uintptr_t)label_fn_addr;
    req->g_pin_read_calls++;
    count = count_fn((const void *)(uintptr_t)component);
    if (count <= 0 || count > (int32_t)EXP3_G_MAX_PINS) {
        return 0;
    }
    req->g_pin_count[index] = (uint32_t)count;
    for (i = 0; i < (uint32_t)count; ++i) {
        EXP3_POINT32 point;
        EXP3_POINT32 *returned = 0;
        const char *native_label = 0;
        memset(&point, 0, sizeof(point));
        req->g_pin_read_calls++;
        returned = point_fn((void *)(uintptr_t)component, &point, (int)i);
        if (returned != &point) {
            return 0;
        }
        req->g_pin_record[index][i] = records_base + i * 0xcu;
        req->g_pin_x[index][i] = point.x;
        req->g_pin_y[index][i] = point.y;
        if (!read_target_u32(req->g_pin_record[index][i], &link)) {
            return 0;
        }
        req->g_pin_link[index][i] = link;
        req->g_pin_read_calls++;
        native_label = label_fn((void *)(uintptr_t)component, (int)i);
        if (native_label == (const char *)0 ||
            !read_target_cstr((uint32_t)(uintptr_t)native_label,
                              req->g_pin_labels[index][i], EXP3_PIN_LABEL_CHARS)) {
            return 0;
        }
    }
    return 1;
}

static int g_read_wires(EXP3_CTL_REQUEST *req) {
    uint32_t wires[EXP3_G_MAX_WIRES];
    uint32_t count = 0, first = 0, last = 0, i = 0;
    if (!collect_wire_list(req, wires, EXP3_G_MAX_WIRES, &count, &first, &last)) {
        return 0;
    }
    req->g_wire_count = count;
    req->wire_list_first_after = first;
    req->wire_list_last_after = last;
    req->wire_list_count_after = count;
    for (i = 0; i < count; ++i) {
        uint32_t p = wires[i], raw = 0;
        req->g_wire_ptr[i] = p;
        if (!read_target_u32(p, &raw)) return 0;
        req->g_wire_vtable_rva[i] = raw - req->isis_module;
        if (req->g_wire_vtable_rva[i] != EXP3_ISIS_RVA_WIRE_VTABLE) return 0;
        if (!read_target_u32(p + EXP3_WIRE_ENDPOINT1_OFFSET, &raw)) return 0;
        req->g_wire_x1[i] = (int32_t)raw;
        if (!read_target_u32(p + EXP3_WIRE_ENDPOINT1_Y_OFFSET, &raw)) return 0;
        req->g_wire_y1[i] = (int32_t)raw;
        if (!read_target_u32(p + EXP3_WIRE_OWNER1_OFFSET, &req->g_wire_owner1[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_REF1_OFFSET, &req->g_wire_ref1[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_ENDPOINT2_X_OFFSET, &raw)) return 0;
        req->g_wire_x2[i] = (int32_t)raw;
        if (!read_target_u32(p + EXP3_WIRE_ENDPOINT2_Y_OFFSET, &raw)) return 0;
        req->g_wire_y2[i] = (int32_t)raw;
        if (!read_target_u32(p + EXP3_WIRE_OWNER2_OFFSET, &req->g_wire_owner2[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_REF2_OFFSET, &req->g_wire_ref2[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_ROUTE_PTR_OFFSET, &req->g_wire_route_ptr[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_ROUTE_COUNT_OFFSET, &req->g_wire_route_last[i])) return 0;
        if (!read_target_u32(p + EXP3_WIRE_KIND_OFFSET, &req->g_wire_kind[i])) return 0;
    }
    return 1;
}

static int g_read_all(EXP3_CTL_REQUEST *req) {
    uint32_t node = 0, last = 0, prior = 0, count = 0, total = 0, i = 0, vptr = 0;
    uint32_t getter_fn = 0, prologue = 0, box[4] = {0, 0, 0, 0};
    EXP3_COMPONENT_GETBOX_FN get_box = 0;
    req->g_count = 0;
    req->g_pin_read_calls = 0;
    req->g_inspect_ok = 0;
    req->g_noncomponent_count = 0;
    if (!ig_inspect_allow_pending(req) || req->object_list_head == 0 ||
        req->isis_module == 0) {
        return 0;
    }
    if (!read_target_u32(req->object_list_head, &node) ||
        !read_target_u32(req->object_list_head + 4u, &last)) {
        return 0;
    }
    while (node != 0) {
        uint32_t next = 0, obj = 0, class_rva = 0;
        if (node == req->object_list_head || node < 0x10010u || (node & 3u) != 0 ||
            !read_target_u32(node, &next)) {
            return 0;
        }
        obj = node - 0x10u;
        total++;
        if (!read_target_u32(obj, &vptr)) return 0;
        class_rva = vptr - req->isis_module;
        if (class_rva == EXP3_ISIS_RVA_COMPONENT_VTABLE ||
            class_rva == EXP3_ISIS_RVA_ACTIVE_VTABLE) {
            if (count >= EXP3_G_MAX_COMPONENTS) return 0;
            req->g_object[count++] = obj;
        } else if (class_rva == EXP3_ISIS_RVA_DOT_VTABLE ||
                   class_rva == EXP3_ISIS_RVA_TERMINAL_VTABLE) {
            req->g_noncomponent_count++;
        } else if (class_rva == EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            /* v81 minimal wiring experiment: the verified DCLOCK GENERATOR is
             * a non-component graph object.  It is counted here only so the
             * already-proven generic creator/getter paths can coexist with it;
             * its own geometry is read separately by command 81. */
            req->g_noncomponent_count++;
        } else {
            return 0;
        }
        prior = node;
        node = next;
    }
    /* Native junctions (DOT, vtable RVA 0xa1604) can be linked beside components. */
    if (req->object_count == 0 || total != req->object_count - 1u ||
        (total != 0u && prior != last)) {
        req->g_count = 0;
        return 0;
    }
    for (i = 0; i < count; ++i) {
        uint32_t obj = req->g_object[i];
        if (!read_target_u32(obj, &vptr) ||
            (vptr - req->isis_module != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
             vptr - req->isis_module != EXP3_ISIS_RVA_ACTIVE_VTABLE) ||
            !read_target_component_fields(req, obj)) {
            req->g_count = 0;
            return 0;
        }
        req->g_vtable_rva[i] = req->tgt_vtable_rva;
        req->g_device_ptr[i] = req->tgt_device_ptr;
        req->g_object_flags[i] = req->tgt_object_flags;
        req->g_cts0[i] = req->tgt_cts0;
        req->g_cts1[i] = req->tgt_cts1;
        req->g_cts2[i] = req->tgt_cts2;
        req->g_ref_flags[i] = req->tgt_ref_flags;
        req->g_value_flags[i] = req->tgt_value_flags;
        req->g_sub_flags[i] = req->tgt_sub_flags;
        req->g_ref_x[i] = req->tgt_ref_x;
        req->g_ref_y[i] = req->tgt_ref_y;
        req->g_value_x[i] = req->tgt_value_x;
        req->g_value_y[i] = req->tgt_value_y;
        req->g_sub_x[i] = req->tgt_sub_x;
        req->g_sub_y[i] = req->tgt_sub_y;
        copy_text(req->g_ref_text[i], sizeof(req->g_ref_text[i]), req->tgt_ref_text);
        copy_text(req->g_value_text[i], sizeof(req->g_value_text[i]), req->tgt_value_text);
        copy_text(req->g_device_name[i], sizeof(req->g_device_name[i]), req->tgt_device_name);
        if (!read_target_u32(vptr + EXP3_ISIS_COMPONENT_GETBOX_SLOT, &getter_fn) ||
            ((getter_fn - req->isis_module != EXP3_ISIS_RVA_COMPONENT_GETBOX) &&
             (req->g_vtable_rva[i] != EXP3_ISIS_RVA_ACTIVE_VTABLE)) ||
            !read_target_u32(getter_fn, &prologue)) {
            req->g_count = 0;
            return 0;
        }
        /*
         * The active-device getbounds slot may be an override; only call it
         * when it is the already analyzed getter entry.  Otherwise keep the
         * raw fields and let the report clearly show that fact.  All six
         * original passive/gate objects use the analyzed getter.
         */
        if (getter_fn - req->isis_module == EXP3_ISIS_RVA_COMPONENT_GETBOX) {
            if (prologue != 0x8bec8b55u) {
                req->g_count = 0;
                return 0;
            }
            get_box = (EXP3_COMPONENT_GETBOX_FN)(uintptr_t)getter_fn;
            (void)get_box((void *)(uintptr_t)obj, box, 0);
            req->g_box0[i] = box[0];
            req->g_box1[i] = box[1];
            req->g_box2[i] = box[2];
            req->g_box3[i] = box[3];
        } else {
            req->g_box0[i] = req->tgt_box0;
            req->g_box1[i] = req->tgt_box1;
            req->g_box2[i] = req->tgt_box2;
            req->g_box3[i] = req->tgt_box3;
        }
        if (!g_collect_pins(req, i, obj)) {
            req->g_count = 0;
            return 0;
        }
    }
    if (!g_read_wires(req)) {
        req->g_count = 0;
        return 0;
    }
    req->g_count = count;
    req->g_inspect_ok = 1;
    return 1;
}

static int g_inspect_readonly(EXP3_CTL_REQUEST *req) {
    if (!g_read_all(req)) {
        set_note(req, "v32 read-only snapshot failed while checking native objects/pins/wires; no write called");
        req->status = EXP3_STATUS_G_INSPECT_MISMATCH;
        return 0;
    }
    set_note(req, "read-only generic snapshot: native component fields/pins/links and WIRE list read into bounded report");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static int g_create_one(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_ONE_FN create_one = 0;
    uint32_t box[4] = {0, 0, 0, 0}, slot_fn = 0, prologue = 0;
    uint32_t pending = 0, pending_vptr = 0, before = 0, i = 0;
    int found = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "generic create requires a readable schematic; no creator call made");
        req->status = EXP3_STATUS_G_CREATE_MISMATCH;
        return 0;
    }
    before = req->g_count;
    req->g_wire_count_before = (int32_t)req->g_wire_count;
    if (req->g_in_device[0] == '\0' ||
        (!req->g_in_use_library_value && req->g_in_value[0] == '\0') ||
        req->g_in_z != 0u ||
        !read_target_u32(req->autodraw_vtable + 0x0cu, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "generic create inputs or creator slot/prologue invalid; no creator call made");
        req->status = EXP3_STATUS_G_CREATE_MISMATCH;
        return 0;
    }
    create_one = (EXP3_CREATE_ONE_FN)(uintptr_t)slot_fn;
    req->g_op_called = 1;
    create_one((void *)(uintptr_t)req->autodraw_ptr, box,
               req->g_in_ref[0] == '\0' ? (const char *)0 : req->g_in_ref,
               req->g_in_use_library_value ? (const char *)0 : req->g_in_value,
               req->g_in_device, (uint32_t)req->g_in_x, (uint32_t)req->g_in_y, 0u);
    req->g_create_box0 = box[0];
    req->g_create_box1 = box[1];
    req->g_create_box2 = box[2];
    req->g_create_box3 = box[3];
    if (read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending)) {
        req->g_new_pending = pending;
        if (pending != 0 && read_target_u32(pending, &pending_vptr)) {
            req->g_new_vtable_rva = pending_vptr - req->isis_module;
        }
    }
    if (!g_read_all(req) || req->g_count != before + 1u ||
        pending == 0 ||
        (req->g_new_vtable_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         req->g_new_vtable_rva != EXP3_ISIS_RVA_ACTIVE_VTABLE)) {
        set_note(req, "one native creator call returned, but subsequent native readback/count/class failed; stop, do not retry");
        req->status = EXP3_STATUS_G_CREATE_MISMATCH;
        return 0;
    }
    req->g_wire_count_after = (int32_t)req->g_wire_count;
    for (i = 0; i < req->g_count; ++i) {
        if (req->g_object[i] == pending) found = 1;
    }
    if (!found || req->g_wire_count_after != req->g_wire_count_before) {
        set_note(req, "new object/pending mismatch or WIRE count changed during creation; stop, inspect, do not retry");
        req->status = EXP3_STATUS_G_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one native ISISAUTODRAW creator call with explicit initial geometry; native getters and WIRE list re-read, no retry");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v70 isolated orientation probe.  Select one existing COMPONENT by its
 * zero-based index in the verified native snapshot and call that component's
 * own COMPONENT::map slot with the same sheet position and the requested
 * third CTS word.  No object field is written directly.  The caller obtains
 * the index and candidate word from a preceding read-only inspect; this
 * routine re-reads the complete native state after a single call.
 */
static int g_orient_once(EXP3_CTL_REQUEST *req) {
    uint32_t idx = 0, obj = 0, vptr = 0, fn = 0, prologue = 0;
    uint32_t before = 0, x = 0, y = 0;
    EXP3_COMPONENT_MAP_FN map_component = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "orientation probe requires readable native schematic; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    idx = (uint32_t)req->g_in_label_kind;
    if (idx >= req->g_count || req->g_in_ref[0] == '\0' ||
        strcmp(req->g_ref_text[idx], req->g_in_ref) != 0 ||
        (req->g_vtable_rva[idx] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         req->g_vtable_rva[idx] != EXP3_ISIS_RVA_ACTIVE_VTABLE)) {
        set_note(req, "orientation probe requires a uniquely named COMPONENT/ACTIVE index; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    obj = req->g_object[idx];
    before = req->g_cts2[idx];
    x = req->g_cts0[idx];
    y = req->g_cts1[idx];
    if (!read_target_u32(obj, &vptr) ||
        vptr != req->isis_module + req->g_vtable_rva[idx] ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &fn) ||
        ((fn - req->isis_module) > 0x200000u) ||
        !read_target_u32(fn, &prologue) ||
        prologue != 0xf3ec8b55u) {
        if (read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &fn)) {
            req->g_draw_result = fn - req->isis_module;
        }
        set_note(req, "COMPONENT/ACTIVE map slot/prologue differs; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    map_component = (EXP3_COMPONENT_MAP_FN)(uintptr_t)fn;
    req->g_draw_result = fn - req->isis_module;
    req->g_hide_before = before;
    req->g_op_called = 1;
    map_component((void *)(uintptr_t)obj, x, y, (uint32_t)req->g_in_z, 0u);
    if (!g_read_all(req) || idx >= req->g_count) {
        set_note(req, "native map returned, but readback failed; inspect only, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_hide_after = req->g_cts2[idx];
    req->g_hide_was_hidden = prologue;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native COMPONENT::map call returned with requested third CTS word; full snapshot re-read; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v84: move one uniquely named, currently unattached COMPONENT/ACTIVE by
 * calling its already-verified native COMPONENT::map slot once with a signed
 * x/y displacement and a zero rotation increment.  The two x/y map arguments
 * are displacements, not absolute CTS (reopened rotated R1 proved
 * new_cts = old_cts + requested_x/y); the third argument is likewise a
 * rotation delta.  This is a pure translation and does not change labels or
 * pin links.  The guard computes the checked target from old CTS + delta.
 * The guard refuses any target whose classified pin-link words are nonzero,
 * so an existing routed net cannot silently be corrupted by a move.  This
 * function never writes an object field; native map performs the transform
 * and the ordinary readback reports what happened.
 */
static int g_translate_once(EXP3_CTL_REQUEST *req) {
    uint32_t idx = 0, obj = 0, vptr = 0, fn = 0, prologue = 0;
    uint32_t oldx = 0, oldy = 0, oldz = 0;
    uint32_t i = 0;
    int64_t targetx = 0, targety = 0;
    EXP3_COMPONENT_MAP_FN map_component = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "translation probe requires readable native schematic; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    idx = (uint32_t)req->g_in_label_kind;
    if (idx >= req->g_count || req->g_in_ref[0] == '\0' ||
        strcmp(req->g_ref_text[idx], req->g_in_ref) != 0 ||
        (req->g_vtable_rva[idx] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         req->g_vtable_rva[idx] != EXP3_ISIS_RVA_ACTIVE_VTABLE)) {
        set_note(req, "translation probe requires a uniquely named COMPONENT/ACTIVE index; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    for (i = 0u; i < (uint32_t)req->g_pin_count[idx]; ++i) {
        if (req->g_pin_link[idx][i] != 0u) {
            set_note(req, "translation probe refuses a component/ACTIVE with an already attached pin; nothing called");
            req->status = EXP3_STATUS_G_HIDE_MISMATCH;
            return 0;
        }
    }
    obj = req->g_object[idx];
    oldx = req->g_cts0[idx];
    oldy = req->g_cts1[idx];
    oldz = req->g_cts2[idx];
    if (req->g_in_x == 0 && req->g_in_y == 0) {
        set_note(req, "translation probe displacement is zero; nothing called");
        req->status = EXP3_STATUS_MAP_NO_CHANGE;
        return 0;
    }
    targetx = (int64_t)(int32_t)oldx + (int64_t)req->g_in_x;
    targety = (int64_t)(int32_t)oldy + (int64_t)req->g_in_y;
    if (targetx < -2147483647LL - 1LL || targetx > 2147483647LL ||
        targety < -2147483647LL - 1LL || targety > 2147483647LL) {
        set_note(req, "translation displacement overflows signed CTS x/y; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    if (!read_target_u32(obj, &vptr) ||
        vptr != req->isis_module + req->g_vtable_rva[idx] ||
        !read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &fn) ||
        ((fn - req->isis_module) > 0x200000u) ||
        !read_target_u32(fn, &prologue) ||
        prologue != 0xf3ec8b55u) {
        if (read_target_u32(vptr + EXP3_ISIS_COMPONENT_MAP_SLOT, &fn)) {
            req->g_draw_result = fn - req->isis_module;
        }
        set_note(req, "COMPONENT/ACTIVE map slot/prologue differs; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    map_component = (EXP3_COMPONENT_MAP_FN)(uintptr_t)fn;
    req->g_draw_result = fn - req->isis_module;
    req->g_hide_before = oldz;
    req->g_op_called = 1;
    map_component((void *)(uintptr_t)obj, (uint32_t)req->g_in_x,
                  (uint32_t)req->g_in_y, 0u, 0u);
    if (!g_read_all(req) || idx >= req->g_count) {
        set_note(req, "native map returned, but translation readback failed; inspect only, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_hide_after = req->g_cts2[idx];
    if (req->g_object[idx] != obj ||
        (int32_t)req->g_cts0[idx] != (int32_t)targetx ||
        (int32_t)req->g_cts1[idx] != (int32_t)targety ||
        req->g_cts2[idx] != oldz) {
        set_note(req, "native map readback did not preserve object identity/rotation at old CTS + displacement");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native COMPONENT::map pure-translation call (signed x/y displacement, zero rotation increment) returned at old CTS + displacement with the prior rotation CTS word; full snapshot re-read; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v70d: set the same native READOUT property that the creator uses, on an
 * already reopened ACTIVE component.  The creator's inline property object at
 * COMPONENT+0xc exposes its setter through slot +4.  Only the observed call
 * shape is used; no memory inside the component/property object is written
 * directly.  The request is re-read through the normal native getters.
 */
typedef void (__attribute__((thiscall)) *EXP3_SET_READOUT_FN)(
    void *prop, uint32_t style, const char *name, const char *text, uint32_t flags);

static int g_set_readout_once(EXP3_CTL_REQUEST *req) {
    uint32_t idx = 0, obj = 0, pv = 0, fn = 0;
    EXP3_SET_READOUT_FN setter = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "READOUT probe requires readable schematic; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    idx = (uint32_t)req->g_in_label_kind;
    if (idx >= req->g_count || req->g_in_ref[0] == '\0' ||
        strcmp(req->g_device_name[idx], req->g_in_device) != 0 ||
        req->g_vtable_rva[idx] != EXP3_ISIS_RVA_ACTIVE_VTABLE ||
        req->g_ref_text[idx][0] != '\0') {
        set_note(req, "READOUT probe requires a uniquely indexed blank-ref ACTIVE of requested device; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    obj = req->g_object[idx];
    if (!read_target_u32(obj + 0xcu, &pv) || pv == 0 ||
        !read_target_u32(pv + 4u, &fn) || fn == 0 ||
        (fn - req->isis_module) > 0x200000u) {
        set_note(req, "READOUT property object/setter slot could not be verified; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_draw_result = fn - req->isis_module;
    setter = (EXP3_SET_READOUT_FN)(uintptr_t)fn;
    req->g_op_called = 1;
    setter((void *)(uintptr_t)(obj + 0xcu), 0u,
           req->g_in_value[0] ? req->g_in_value : "READOUT", req->g_in_ref, 0u);
    if (!g_read_all(req) || req->g_count <= idx) {
        set_note(req, "READOUT setter returned, but native readback failed; inspect only, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_hide_before = 0;
    req->g_hide_after = (req->g_ref_flags[idx] & 1u) ? 1u : 0u;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native READOUT property setter call returned on reopened ACTIVE; getters re-read; not saved");
    req->status = (strcmp(req->g_ref_text[idx], req->g_in_ref) == 0) ? EXP3_STATUS_OK : EXP3_STATUS_G_HIDE_MISMATCH;
    return req->status == EXP3_STATUS_OK;
}

/* v70e: after the READOUT property probe, also repopulate the embedded
 * reference LABEL with Proteus's exported LABEL::settext. */
typedef void (__attribute__((thiscall)) *EXP3_LABEL_SETTEXT_FN)(void *label, const char *text);

static int g_set_ref_text_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc = 0;
    EXP3_LABEL_SETTEXT_FN setter = 0;
    uint32_t idx = 0;
    const char *p = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "reference text probe requires readable schematic; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    idx = (uint32_t)req->g_in_label_kind;
    if (idx >= req->g_count || req->g_in_ref[0] == '\0' ||
        strcmp(req->g_device_name[idx], req->g_in_device) != 0 ||
        (req->g_vtable_rva[idx] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
         req->g_vtable_rva[idx] != EXP3_ISIS_RVA_ACTIVE_VTABLE)) {
        set_note(req, "reference text probe requires a uniquely indexed COMPONENT/ACTIVE of requested device; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    for (p = req->g_in_ref; *p != '\0'; ++p) {
        if ((unsigned char)*p < 0x20u || (unsigned char)*p > 0x7eu) {
            set_note(req, "reference text must be printable ASCII; nothing called");
            req->status = EXP3_STATUS_G_HIDE_MISMATCH;
            return 0;
        }
    }
    prims = GetModuleHandleA("PRIMS.dll");
    proc = GetProcAddress(prims, "?settext@LABEL@@QAEXPBD@Z");
    if (prims == 0 || proc == 0 ||
        (uint32_t)(uintptr_t)proc - (uint32_t)(uintptr_t)prims != EXP3_PRIMS_RVA_SETTEXT) {
        set_note(req, "PRIMS LABEL::settext export/RVA differs; nothing called");
        req->status = EXP3_STATUS_NO_ENTRY;
        return 0;
    }
    setter = (EXP3_LABEL_SETTEXT_FN)(uintptr_t)proc;
    req->g_draw_result = (uint32_t)(uintptr_t)proc - (uint32_t)(uintptr_t)prims;
    req->g_op_called = 1;
    setter((void *)(uintptr_t)(req->g_object[idx] + EXP3_COMPONENT_REF_OFFSET), req->g_in_ref);
    if (!g_read_all(req) || idx >= req->g_count) {
        set_note(req, "LABEL::settext returned, but native readback failed; inspect only, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_hide_after = (req->g_ref_flags[idx] & 1u) ? 1u : 0u;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native LABEL::settext call returned; getters re-read; not saved");
    req->status = (strcmp(req->g_ref_text[idx], req->g_in_ref) == 0) ? EXP3_STATUS_OK : EXP3_STATUS_G_HIDE_MISMATCH;
    return req->status == EXP3_STATUS_OK;
}

static int g_hide_label_once(EXP3_CTL_REQUEST *req) {
    HMODULE prims = 0;
    FARPROC proc_setvisible = 0, proc_ishidden = 0;
    EXP3_LABEL_SETVISIBLE_FN set_visible = 0;
    EXP3_LABEL_ISHIDDEN_FN is_hidden = 0;
    uint32_t i = 0, found = 0, obj = 0, label = 0, before = 0, after = 0;
    uint32_t hidden = 0, prologue = 0, hidden_prologue = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req) ||
        (req->g_in_label_kind != 0u && req->g_in_label_kind != 1u)) {
        set_note(req, "generic label hide requires readable object and label kind 0=VALUE or 1=SUBCKT; no label changed");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    for (i = 0; i < req->g_count; ++i) {
        if (strcmp(req->g_ref_text[i], req->g_in_ref) == 0 &&
            (req->g_in_device[0] == '\0' ||
             strcmp(req->g_device_name[i], req->g_in_device) == 0)) {
            found++; obj = req->g_object[i];
            before = req->g_in_label_kind == 0u ? req->g_value_flags[i] : req->g_sub_flags[i];
        }
    }
    if (found != 1u || obj == 0) {
        set_note(req, "generic hide label needs exactly one matching native reference/device; no label changed");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    label = obj + (req->g_in_label_kind == 0u ? EXP3_COMPONENT_VALUE_OFFSET : EXP3_COMPONENT_SUBCKT_OFFSET);
    prims = GetModuleHandleA("PRIMS.dll");
    proc_setvisible = GetProcAddress(prims, "?setvisible@LABEL@@QAEXH@Z");
    proc_ishidden = GetProcAddress(prims, "?ishidden@LABEL@@QAEHXZ");
    if (prims == 0 || proc_setvisible == 0 || proc_ishidden == 0 ||
        (uint32_t)(uintptr_t)proc_setvisible != (uint32_t)(uintptr_t)prims + EXP3_PRIMS_RVA_SETVISIBLE ||
        (uint32_t)(uintptr_t)proc_ishidden != (uint32_t)(uintptr_t)prims + EXP3_PRIMS_RVA_ISHIDDEN ||
        !read_target_u32((uint32_t)(uintptr_t)proc_setvisible, &prologue) ||
        !read_target_u32((uint32_t)(uintptr_t)proc_ishidden, &hidden_prologue) ||
        prologue != 0x6aec8b55u || hidden_prologue != 0xf776418bu) {
        set_note(req, "PRIMS label exports/address/prologue differ; no label changed");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    set_visible = (EXP3_LABEL_SETVISIBLE_FN)(uintptr_t)proc_setvisible;
    is_hidden = (EXP3_LABEL_ISHIDDEN_FN)(uintptr_t)proc_ishidden;
    hidden = (uint32_t)is_hidden((void *)(uintptr_t)label);
    req->g_hide_before = before;
    req->g_hide_was_hidden = hidden;
    if ((before & 1u) == 0 || hidden != 0) {
        set_note(req, "target label is not visible according to native flags/getter; no label changed");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->g_op_called = 1;
    set_visible((void *)(uintptr_t)label, 0);
    if (!g_read_all(req)) {
        set_note(req, "one native setvisible call returned, but readback failed; stop, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    for (i = 0; i < req->g_count; ++i) {
        if (req->g_object[i] == obj) {
            after = req->g_in_label_kind == 0u ? req->g_value_flags[i] : req->g_sub_flags[i];
        }
    }
    req->g_hide_after = after;
    if ((after & 1u) != 0) {
        set_note(req, "native setvisible returned but target LABEL flag is still visible; stop, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native LABEL::setvisible(label,0) hid the requested label; text data and geometry preserved; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static int g_draw_once(EXP3_CTL_REQUEST *req) {
    uint32_t function = 0, rva = 0, prologue = 0, i = 0;
    uint32_t *route_arg = 0;
    EXP3_AUTODRAW_DRAW_WIRE_FN draw_wire = 0;
    req->g_op_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "generic draw requires valid read-only baseline; drawWire not called");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    if (req->g_in_route_count == 1u || req->g_in_route_count > EXP3_G_MAX_ROUTE_POINTS) {
        set_note(req, "route_count must be zero or at least two, within bounded array; drawWire not called");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    if (req->g_in_route_count >= 2u &&
        (req->g_in_route_xy[0] != req->g_in_x1 || req->g_in_route_xy[1] != req->g_in_y1 ||
         req->g_in_route_xy[2u * (req->g_in_route_count - 1u)] != req->g_in_x2 ||
         req->g_in_route_xy[2u * (req->g_in_route_count - 1u) + 1u] != req->g_in_y2)) {
        set_note(req, "explicit route endpoints do not match x1/y1/x2/y2; drawWire not called");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    if (!verify_draw_wire_entry(req, &function, &rva, &prologue)) {
        set_note(req, "current drawWire slot/function/prologue differs; drawWire not called");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    req->g_wire_count_before = (int32_t)req->g_wire_count;
    req->draw_wire_function = function;
    req->draw_wire_function_rva = rva;
    req->draw_wire_prologue = prologue;
    req->draw_wire_x1 = req->g_in_x1;
    req->draw_wire_y1 = req->g_in_y1;
    req->draw_wire_x2 = req->g_in_x2;
    req->draw_wire_y2 = req->g_in_y2;
    if (req->g_in_route_count != 0u) {
        route_arg = (uint32_t *)(void *)req->g_in_route_xy;
    }
    draw_wire = (EXP3_AUTODRAW_DRAW_WIRE_FN)(uintptr_t)function;
    req->g_op_called = 1;
    req->draw_wire_called = 1;
    req->g_draw_result = (uint32_t)(int32_t)
        draw_wire((void *)(uintptr_t)req->autodraw_ptr,
                  req->g_in_x1, req->g_in_y1, req->g_in_x2, req->g_in_y2,
                  route_arg, req->g_in_route_count, req->g_in_bus_flag, (void *)0);
    req->draw_wire_result = req->g_draw_result;
    if (!g_read_all(req)) {
        set_note(req, "one native drawWire returned, but post-call native readback failed; stop, do not retry or save");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    req->g_wire_count_after = (int32_t)req->g_wire_count;
    if (req->g_draw_result == 0u || req->g_wire_count_after <= req->g_wire_count_before) {
        set_note(req, "one native drawWire returned but no new native WIRE was obtained; stop, do not retry or save");
        req->status = EXP3_STATUS_G_DRAW_MISMATCH;
        return 0;
    }
    for (i = 0; i < req->g_count; ++i) {
        if (req->g_vtable_rva[i] != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
            req->g_vtable_rva[i] != EXP3_ISIS_RVA_ACTIVE_VTABLE) {
            req->status = EXP3_STATUS_G_DRAW_MISMATCH;
            return 0;
        }
    }
    set_note(req, "one native drawWire call; component/pin/WIRE list re-read through native getters; no retry and not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * Read the real TERMINAL allocation using only fields confirmed in Ghidra:
 * base GRAPHIC flags/CTS at +0x28..+0x37, SYMBOL* at +0x3c, terminal type
 * enum at +0x40, and the embedded LABEL whose text/flags/position are at
 * +0x48/+0xba/+0x7c/+0x80.  No native method is called here.
 */
static int t_read_terminal_fields(EXP3_CTL_REQUEST *req, uint32_t obj) {
    uint32_t vptr = 0;
    if (obj == 0 || !read_target_u32(obj, &vptr) ||
        vptr - req->isis_module != EXP3_ISIS_RVA_TERMINAL_VTABLE ||
        !read_target_u32(obj + 0x28u, &req->t_new_flags) ||
        !read_target_u32(obj + 0x2cu, &req->t_new_cts0) ||
        !read_target_u32(obj + 0x30u, &req->t_new_cts1) ||
        !read_target_u32(obj + 0x34u, &req->t_new_cts2) ||
        !read_target_u32(obj + 0x3cu, &req->t_new_symbol_ptr) ||
        !read_target_u32(obj + 0x40u, &req->t_new_type_id) ||
        !read_target_u32(obj + 0xd4u, &req->t_new_marker_ptr) ||
        !read_target_u32(obj + 0xbau, &req->t_new_label_flags) ||
        !read_target_u32(obj + 0x7cu, (uint32_t *)&req->t_new_label_x) ||
        !read_target_u32(obj + 0x80u, (uint32_t *)&req->t_new_label_y) ||
        !read_target_cstr(obj + 0x48u, req->t_new_label,
                          sizeof(req->t_new_label))) {
        return 0;
    }
    req->t_new_object = obj;
    req->t_new_vtable_rva = vptr - req->isis_module;
    req->t_inspect_fields_ok = 1;
    return 1;
}

/*
 * Walk the real object list and locate exactly one object with the verified
 * TERMINAL vtable.  The list pointer was already obtained by inspection.
 */
static int t_find_one_terminal(EXP3_CTL_REQUEST *req) {
    uint32_t node = 0, next = 0, vptr = 0, found = 0, terminal_count = 0;
    uint32_t steps = 0;
    if (!read_target_u32(req->object_list_head, &node)) return 0;
    while (node != 0 && node != req->object_list_head && steps < EXP3_OBJECT_WALK_LIMIT) {
        if (node < 0x10010u || (node & 3u) != 0 ||
            !read_target_u32(node, &next) || !read_target_u32(node - 0x10u, &vptr)) {
            return 0;
        }
        if (vptr - req->isis_module == EXP3_ISIS_RVA_TERMINAL_VTABLE) {
            terminal_count++;
            found = node - 0x10u;
        }
        node = next;
        steps++;
    }
    if (terminal_count != 1u || found == 0) return 0;
    req->t_new_object_in_list = 1;
    return t_read_terminal_fields(req, found);
}

static void t_clear_fields(EXP3_CTL_REQUEST *req) {
    memset((char *)req + offsetof(EXP3_CTL_REQUEST, t_requested), 0,
           sizeof(*req) - offsetof(EXP3_CTL_REQUEST, t_requested));
}

/*
 * Read-only terminal verification for a freshly reopened native file.
 * g_read_all was extended only to count the independently confirmed TERMINAL
 * vtable as a non-component native object; it still reads only COMPONENT pins
 * and WIRE records through the already proven read-only paths.
 */
static int t_inspect_readonly(EXP3_CTL_REQUEST *req) {
    t_clear_fields(req);
    req->t_requested = 2;
    if (!g_read_all(req) || req->g_noncomponent_count != 1u ||
        !t_find_one_terminal(req)) {
        set_note(req, "terminal read-only inspection did not find exactly one native TERMINAL beside the readable schematic; nothing changed");
        req->status = EXP3_STATUS_T_INSPECT_MISMATCH;
        return 0;
    }
    req->t_object_count_before = req->object_count;
    req->t_count_before = req->g_count;
    req->t_noncomponent_after = req->g_noncomponent_count;
    req->t_wire_count_before = req->g_wire_count;
    /* On a fresh reopen do not infer GROUND/POWER from the shared type id 13.
     * t_type_name is echoed only by the creation command from its input. */
    set_note(req, "read-only TERMINAL RTTI/vtable and raw terminal fields found in native list; no write called");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v36d read-only geometry.  After locating the one linked TERMINAL by its
 * verified RTTI vtable, call three fixed native getters and verify their
 * runtime slots before any call:
 *   +0x1c -> RVA 0x64370, BOX*(this, BOX* out, int mode), RET 8
 *   +0x8c -> RVA 0x65330, int(this), RET 0 (disassembly returns 1)
 *   +0x94 -> RVA 0x664d0, POINT*(this, POINT* out, int index), RET 8
 * The last one obtains $MKRNODE from the terminal source symbol and
 * transforms it with this object's CTS at +0x2c.  All three are getters;
 * this command does not create/draw/save or write target memory.
 */
static int t_geometry_readonly(EXP3_CTL_REQUEST *req) {
    uint32_t obj = 0, vptr = 0;
    uint32_t box_fn = 0, count_fn = 0, point_fn = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    EXP3_POINT32 point = {0, 0};
    int count = 0;
    t_clear_fields(req);
    req->tg_requested = 1;
    if (!g_read_all(req) || req->g_noncomponent_count != 1u ||
        !t_find_one_terminal(req) || req->t_new_object == 0 ||
        !read_target_u32(req->t_new_object, &vptr) ||
        vptr - req->isis_module != EXP3_ISIS_RVA_TERMINAL_VTABLE) {
        set_note(req, "terminal geometry requires the verified single TERMINAL in a readable native schematic; nothing called");
        req->status = EXP3_STATUS_T_GEOMETRY_MISMATCH;
        return 0;
    }
    obj = req->t_new_object;
    if (!read_target_u32(vptr + 0x1cu, &box_fn) ||
        !read_target_u32(vptr + 0x8cu, &count_fn) ||
        !read_target_u32(vptr + 0x94u, &point_fn) ||
        box_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_GETBOX ||
        count_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_PINCOUNT ||
        point_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_GETPOINT) {
        set_note(req, "terminal getter vtable slots differ from analyzed RVAs; no getter called");
        req->status = EXP3_STATUS_T_GEOMETRY_MISMATCH;
        return 0;
    }
    req->tg_box_function = box_fn;
    req->tg_box_function_rva = box_fn - req->isis_module;
    req->tg_count_function = count_fn;
    req->tg_count_function_rva = count_fn - req->isis_module;
    req->tg_point_function = point_fn;
    req->tg_point_function_rva = point_fn - req->isis_module;
    req->tg_guard_checks = 1;
    req->tg_count_called = 1;
    count = ((EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn)((void *)(uintptr_t)obj);
    req->tg_pin_count = (int32_t)count;
    if (count != 1) {
        set_note(req, "terminal pin-count getter did not return one; box/point getters not called");
        req->status = EXP3_STATUS_T_GEOMETRY_MISMATCH;
        return 0;
    }
    req->tg_box_called = 1;
    if (((EXP3_COMPONENT_GETBOX_FN)(uintptr_t)box_fn)((void *)(uintptr_t)obj, box, 0) != box) {
        set_note(req, "terminal bounds getter return differed from supplied BOX; stop after one call, do not retry");
        req->status = EXP3_STATUS_T_GEOMETRY_MISMATCH;
        return 0;
    }
    req->tg_box0 = box[0];
    req->tg_box1 = box[1];
    req->tg_box2 = box[2];
    req->tg_box3 = box[3];
    req->tg_point_called = 1;
    if (((EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn)(
            (void *)(uintptr_t)obj, &point, 0) != &point) {
        set_note(req, "terminal connection-point getter return differed from supplied POINT; stop after one call, do not retry");
        req->status = EXP3_STATUS_T_GEOMETRY_MISMATCH;
        return 0;
    }
    req->tg_pin_x = point.x;
    req->tg_pin_y = point.y;
    req->tg_guard_checks = 2;
    set_note(req, "three native TERMINAL getters read one connection point and bounds; read-only, no wire or save");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v68 generic terminal catalogue and multi-terminal read-only inventory.
 *
 * The type names are the exact entries observed in ISIS.DLL's TERMINALS
 * selector.  The native creator itself prepends "$TER".  Keeping the list
 * explicit rejects arbitrary library lookups before a native call.
 */
static int tt_type_allowed(const char *name) {
    static const char *allowed[] = {
        "DEFAULT", "INPUT", "OUTPUT", "BIDIR", "POWER", "GROUND",
        "CHASSIS", "RETURN", "DYNAMIC", "BUS", "TESTPOINT", "NC"
    };
    size_t i;
    if (name == 0 || name[0] == '\0') return 0;
    for (i = 0; i < sizeof(allowed) / sizeof(allowed[0]); ++i) {
        if (strcmp(name, allowed[i]) == 0) return 1;
    }
    return 0;
}

static void tt_clear_fields(EXP3_CTL_REQUEST *req) {
    memset((char *)req + offsetof(EXP3_CTL_REQUEST, tt_requested), 0,
           sizeof(*req) - offsetof(EXP3_CTL_REQUEST, tt_requested));
}

/*
 * Walk the verified native object list.  With fill!=0 read every TERMINAL's
 * raw fields and remember its object pointer; no methods are called here.
 * COMPONENT/ACTIVE and DOT are counted only to reject unexpected classes.
 */
static int tt_scan_terminals(EXP3_CTL_REQUEST *req, int fill) {
    uint32_t node = 0, next = 0, vptr = 0, steps = 0, total = 0;
    uint32_t terminals = 0, dots = 0, class_rva = 0, raw = 0;
    uint32_t obj = 0, i = 0;
    if (!read_target_u32(req->object_list_head, &node)) return 0;
    while (node != 0 && node != req->object_list_head &&
           steps < EXP3_OBJECT_WALK_LIMIT) {
        if (node < 0x10010u || (node & 3u) != 0 ||
            !read_target_u32(node, &next) || !read_target_u32(node - 0x10u, &vptr)) {
            return 0;
        }
        obj = node - 0x10u;
        class_rva = vptr - req->isis_module;
        if (class_rva == EXP3_ISIS_RVA_TERMINAL_VTABLE) {
            if (fill && terminals < EXP3_TT_MAX_TERMINALS) {
                i = terminals;
                req->tt_object[i] = obj;
                req->tt_vtable_rva[i] = class_rva;
                if (!read_target_u32(obj + 0x28u, &req->tt_flags[i]) ||
                    !read_target_u32(obj + 0x2cu, &raw) ||
                    !read_target_u32(obj + 0x30u, &raw) ||
                    !read_target_u32(obj + 0x34u, &raw) ||
                    !read_target_u32(obj + 0x3cu, &req->tt_symbol_ptr[i]) ||
                    !read_target_u32(obj + 0x40u, &req->tt_type_id[i]) ||
                    !read_target_u32(obj + 0xd4u, &req->tt_marker_ptr[i]) ||
                    !read_target_u32(obj + 0xbau, &req->tt_label_flags[i]) ||
                    !read_target_u32(obj + 0x2cu, (uint32_t *)&req->tt_cts0[i]) ||
                    !read_target_u32(obj + 0x30u, (uint32_t *)&req->tt_cts1[i]) ||
                    !read_target_u32(obj + 0x34u, (uint32_t *)&req->tt_cts2[i]) ||
                    !read_target_u32(obj + 0x7cu, (uint32_t *)&req->tt_label_x[i]) ||
                    !read_target_u32(obj + 0x80u, (uint32_t *)&req->tt_label_y[i]) ||
                    !read_target_cstr(obj + 0x48u, req->tt_label[i],
                                      sizeof(req->tt_label[i]))) {
                    return 0;
                }
            }
            terminals++;
        } else if (class_rva == EXP3_ISIS_RVA_DOT_VTABLE) {
            dots++;
        } else if (class_rva == EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            /* v83: the v82 g_read_all accepts the verified named DCLOCK as a
             * noncomponent object.  Terminal inventory/create walks the same
             * graph list; accept that same class here without counting it as
             * a terminal or DOT.  No writer or terminal guard is widened. */
        } else if (class_rva != EXP3_ISIS_RVA_COMPONENT_VTABLE &&
                   class_rva != EXP3_ISIS_RVA_ACTIVE_VTABLE) {
            return 0;
        }
        total++;
        node = next;
        steps++;
    }
    if (total + 1u != req->object_count) return 0;
    req->tt_terminal_count = terminals;
    req->tt_dot_count = dots;
    req->tt_overflow = terminals > EXP3_TT_MAX_TERMINALS ? 1u : 0u;
    return 1;
}

/*
 * Call the three already-analyzed TERMINAL getters for every object found by
 * tt_scan_terminals(fill=1).  +0x1c box, +0x8c pin count, +0x94 point(index).
 * All vtable slots are verified before the first native getter is called.
 * One point per terminal is captured here; types whose native pin count is
 * not exactly one are still reported (tt_all_counts_ok=0), never hidden.
 */
static int tt_geometry_inventory(EXP3_CTL_REQUEST *req) {
    uint32_t i = 0, obj = 0, vptr = 0, box_fn = 0, count_fn = 0, point_fn = 0;
    uint32_t box[4] = {0, 0, 0, 0};
    EXP3_POINT32 point = {0, 0};
    int count = 0;
    req->tt_all_boxes_ok = 0;
    req->tt_all_counts_ok = 0;
    req->tt_all_points_ok = 0;
    req->tt_box_calls = 0;
    req->tt_count_calls = 0;
    req->tt_point_calls = 0;
    if (req->tt_terminal_count == 0 || req->tt_terminal_count > EXP3_TT_MAX_TERMINALS)
        return 0;
    for (i = 0; i < req->tt_terminal_count; ++i) {
        obj = req->tt_object[i];
        if (obj == 0 || !read_target_u32(obj, &vptr) ||
            vptr - req->isis_module != EXP3_ISIS_RVA_TERMINAL_VTABLE)
            return 0;
        if (!read_target_u32(vptr + 0x1cu, &box_fn) ||
            !read_target_u32(vptr + 0x8cu, &count_fn) ||
            !read_target_u32(vptr + 0x94u, &point_fn) ||
            box_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_GETBOX ||
            count_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_PINCOUNT ||
            point_fn - req->isis_module != EXP3_ISIS_RVA_TERMINAL_GETPOINT)
            return 0;
    }
    req->tt_all_boxes_ok = 1;
    req->tt_all_counts_ok = 1;
    req->tt_all_points_ok = 1;
    for (i = 0; i < req->tt_terminal_count; ++i) {
        obj = req->tt_object[i];
        read_target_u32(obj, &vptr);
        read_target_u32(vptr + 0x8cu, &count_fn);
        read_target_u32(vptr + 0x94u, &point_fn);
        read_target_u32(vptr + 0x1cu, &box_fn);
        req->tt_count_calls++;
        count = ((EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_fn)((void *)(uintptr_t)obj);
        req->tt_pin_count[i] = (int32_t)count;
        if (count != 1) req->tt_all_counts_ok = 0;
        box[0] = box[1] = box[2] = box[3] = 0;
        req->tt_box_calls++;
        if (((EXP3_COMPONENT_GETBOX_FN)(uintptr_t)box_fn)((void *)(uintptr_t)obj, box, 0) != box) {
            req->tt_all_boxes_ok = 0;
        } else {
            req->tt_box0[i] = (int32_t)box[0];
            req->tt_box1[i] = (int32_t)box[1];
            req->tt_box2[i] = (int32_t)box[2];
            req->tt_box3[i] = (int32_t)box[3];
        }
        if (count > 0) {
            point.x = point.y = 0;
            req->tt_point_calls++;
            if (((EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_fn)(
                    (void *)(uintptr_t)obj, &point, 0) != &point) {
                req->tt_all_points_ok = 0;
            } else {
                req->tt_pin_x[i] = point.x;
                req->tt_pin_y[i] = point.y;
            }
        }
    }
    return req->tt_all_boxes_ok;
}

static int tt_inventory_readonly(EXP3_CTL_REQUEST *req) {
    tt_clear_fields(req);
    req->tt_requested = 1;
    req->tt_guard_checks = 1;
    if (!g_read_all(req)) {
        set_note(req, "multi-terminal inventory could not read native components/WIREs; nothing called");
        req->status = EXP3_STATUS_TT_INVENTORY_MISMATCH;
        return 0;
    }
    if (!tt_scan_terminals(req, 1) || req->tt_overflow ||
        (req->tt_terminal_count != 0u && !tt_geometry_inventory(req))) {
        set_note(req, "multi-terminal inventory rejected terminal list/getter contract; nothing changed");
        req->status = EXP3_STATUS_TT_INVENTORY_MISMATCH;
        return 0;
    }
    req->tt_guard_checks = 2;
    req->tt_ok = 1;
    set_note(req, "read-only typed TERMINAL inventory: every terminal box and first connection point read through checked native getters; no write");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v68 generic typed terminal creation.  Unlike the historical six-gate
 * command 41 this accepts a schematic already containing components, WIREs
 * and terminals.  It still calls the one analyzed ISISAUTODRAW +0x14 creator
 * exactly once, only for an exact type from the TERMINALS catalogue, on grid,
 * rotation 0 and with no pending object.  The independent raw reader and
 * DB-first layer verify old objects/WIREs and persistence after this returns.
 */
static int tt_create_typed_once(EXP3_CTL_REQUEST *req) {
    EXP3_AUTODRAW_CREATE_TERMINAL_FN create_terminal = 0;
    uint32_t box[4] = {0, 0, 0, 0}, slot_fn = 0, prologue = 0, pending = 0;
    uint32_t terminals_before = 0, dots_before = 0, objects_before = 0;
    uint32_t comps_before = 0, wires_before = 0, i = 0, found = 0, pending_before = 0;
    const char *p;
    tt_clear_fields(req);
    req->tt_requested = 1;
    req->t_requested = 1;
    req->g_op_requested = 1;
    if (!tt_type_allowed(req->g_in_device) || req->g_in_value[0] == '\0' ||
        req->g_in_z != 0u ||
        req->g_in_x % 254000 != 0 || req->g_in_y % 254000 != 0 ||
        req->g_in_x < -22000000 || req->g_in_x > 5500000 ||
        req->g_in_y < -3400000 || req->g_in_y > 12600000) {
        set_note(req, "typed terminal creation requires an exact catalogue type, nonempty label, rotation 0 and bounded grid coordinates; nothing called");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    for (p = req->g_in_value; *p != '\0'; ++p) {
        if ((unsigned char)*p < 0x20u || (unsigned char)*p > 0x7eu) {
            set_note(req, "typed terminal label must be printable ASCII; nothing called");
            req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
            return 0;
        }
    }
    if (!g_read_all(req) || !req->g_inspect_ok ||
        !tt_scan_terminals(req, 1) || req->tt_overflow) {
        set_note(req, "typed terminal creation requires readable native schematic and bounded terminal count; nothing called");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    pending_before = req->pending_component;
    if (pending_before != 0u) {
        /* Consecutive additions in one ordinary editor session leave the
         * native autodraw pointer at the previous created object.  Accept
         * that state only when the pointer is a linked TERMINAL already
         * present in the verified inventory; no other pending state is. */
        for (i = 0; i < req->tt_terminal_count; ++i) {
            if (req->tt_object[i] == pending_before) break;
        }
        if (i >= req->tt_terminal_count) {
            set_note(req, "only an existing verified TERMINAL may remain pending before the next typed terminal create; nothing called");
            req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
            return 0;
        }
    }
    terminals_before = req->tt_terminal_count;
    dots_before = req->tt_dot_count;
    objects_before = req->object_count;
    comps_before = req->g_count;
    wires_before = req->g_wire_count;
    req->t_count_before = comps_before;
    req->t_wire_count_before = wires_before;
    req->t_object_count_before = objects_before;
    req->t_pending_before = pending_before;
    req->t_noncomponent_after = 0;
    copy_text(req->t_type_name, sizeof(req->t_type_name), req->g_in_device);
    if (req->autodraw_ptr == 0 ||
        req->autodraw_vtable - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_VTABLE ||
        !read_target_u32(req->autodraw_vtable + 0x14u, &slot_fn) || slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE_GROUND ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "ISISAUTODRAW +0x14 terminal creator slot/RVA/prologue guard failed; nothing called");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    req->tt_guard_checks = 1;
    req->t_guard_checks = 1;
    req->t_slot_offset = 0x14u;
    req->t_function = slot_fn;
    req->t_function_rva = slot_fn - req->isis_module;
    req->t_prologue = prologue;
    create_terminal = (EXP3_AUTODRAW_CREATE_TERMINAL_FN)(uintptr_t)slot_fn;
    req->t_called = 1;
    req->g_op_called = 1;
    create_terminal((void *)(uintptr_t)req->autodraw_ptr, box,
                    req->g_in_device, req->g_in_value,
                    req->g_in_x, req->g_in_y, req->g_in_z, 0u);
    req->t_box0 = box[0];
    req->t_box1 = box[1];
    req->t_box2 = box[2];
    req->t_box3 = box[3];
    if (!read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET, &pending) ||
        pending == 0 || pending == pending_before) {
        set_note(req, "typed terminal creator returned without a new distinct pending object; stop, do not retry or save");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    req->t_pending_after = pending;
    if (!g_read_all(req) || req->pending_component != pending ||
        !tt_scan_terminals(req, 1) || req->tt_overflow ||
        req->tt_terminal_count != terminals_before + 1u ||
        req->tt_dot_count != dots_before ||
        req->g_count != comps_before || req->g_wire_count != wires_before ||
        req->object_count != objects_before + 1u) {
        set_note(req, "typed terminal creation returned but native readback did not confirm exactly one added TERMINAL and unchanged components/WIREs; stop, do not retry or save");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    for (i = 0; i < req->tt_terminal_count; ++i) {
        if (req->tt_object[i] == pending) {
            found = i;
            break;
        }
    }
    if (i >= req->tt_terminal_count ||
        req->tt_vtable_rva[found] != EXP3_ISIS_RVA_TERMINAL_VTABLE ||
        req->tt_cts0[found] != req->g_in_x ||
        req->tt_cts1[found] != req->g_in_y || req->tt_cts2[found] != 0u ||
        strcmp(req->tt_label[found], req->g_in_value) != 0 ||
        req->tt_flags[found] == 0u || req->tt_type_id[found] == 0u ||
        req->tt_symbol_ptr[found] == 0u) {
        set_note(req, "new pending TERMINAL failed RTTI/type/CTS/label/field readback; stop, do not retry or save");
        req->status = EXP3_STATUS_TT_CREATE_MISMATCH;
        return 0;
    }
    req->t_count_after = req->g_count;
    req->t_noncomponent_after = req->g_noncomponent_count;
    req->t_wire_count_after = req->g_wire_count;
    req->t_object_count_after = req->object_count;
    req->t_pending_after = pending;
    req->t_new_object = pending;
    req->t_new_vtable_rva = req->tt_vtable_rva[found];
    req->t_new_flags = req->tt_flags[found];
    req->t_new_cts0 = (uint32_t)req->tt_cts0[found];
    req->t_new_cts1 = (uint32_t)req->tt_cts1[found];
    req->t_new_cts2 = (uint32_t)req->tt_cts2[found];
    req->t_new_type_id = req->tt_type_id[found];
    req->t_new_symbol_ptr = req->tt_symbol_ptr[found];
    req->t_new_marker_ptr = req->tt_marker_ptr[found];
    req->t_new_label_flags = req->tt_label_flags[found];
    req->t_new_label_x = req->tt_label_x[found];
    req->t_new_label_y = req->tt_label_y[found];
    req->t_new_object_in_list = 1;
    req->t_inspect_fields_ok = 1;
    copy_text(req->t_new_label, sizeof(req->t_new_label), req->tt_label[found]);
    req->tt_ok = 1;
    req->tt_guard_checks = 2;
    req->t_guard_checks = 2;
    set_note(req, "one native ISISAUTODRAW+0x14 call created whitelisted typed TERMINAL; old components/WIREs and terminal count read back; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v36b: one and only one guarded call to ISISAUTODRAW vtable +0x14 (ISIS RVA
 * 0xc120), passing a 16-byte BOX output, "$TER"+"GROUND" symbol lookup key,
 * or "$TER"+"POWER" for the separate power test, a label, the three initial
 * CTS dwords, and selector 0.  The fresh-process command is deliberately
 * narrower than the signature: either GROUND or POWER, nonempty label,
 * grid-aligned x/y within a bounded blank layout range, no wires, six gates.
 * There is no retry, direct target write, map, delete, or save in this call.
 */
static int t_create_ground_once(EXP3_CTL_REQUEST *req) {
    EXP3_AUTODRAW_CREATE_TERMINAL_FN create_terminal = 0;
    uint32_t box[4] = {0, 0, 0, 0}, slot_fn = 0, prologue = 0;
    uint32_t pending = 0;
    int after_ok = 0;
    t_clear_fields(req);
    req->t_requested = 1;
    req->g_op_requested = 1;
    if (!g_read_all(req) || !req->g_inspect_ok ||
        req->g_count != 6u || req->g_noncomponent_count != 0u ||
        req->g_wire_count != 0u || req->pending_component != 0u ||
        req->object_count != 7u ||
        (strcmp(req->g_in_device, "GROUND") != 0 &&
         strcmp(req->g_in_device, "POWER") != 0) ||
        req->g_in_value[0] == '\0' || req->g_in_z != 0u ||
        req->g_in_x % 254000 != 0 || req->g_in_y % 254000 != 0 ||
        req->g_in_x < -10160000 || req->g_in_x > 10160000 ||
        req->g_in_y < -5080000 || req->g_in_y > 10160000) {
        set_note(req, "v36b terminal probe requires clean six-gate/zero-wire state, type GROUND or POWER, nonempty label and bounded grid-aligned CTS; nothing called");
        req->status = EXP3_STATUS_T_CREATE_MISMATCH;
        return 0;
    }
    req->t_guard_checks++;
    req->t_count_before = req->g_count;
    req->t_wire_count_before = req->g_wire_count;
    req->t_object_count_before = req->object_count;
    req->t_walk_before = req->object_walk_result;
    req->t_pending_before = req->pending_component;
    copy_text(req->t_type_name, sizeof(req->t_type_name), req->g_in_device);
    if (req->autodraw_ptr == 0 ||
        req->autodraw_vtable - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_VTABLE ||
        !read_target_u32(req->autodraw_vtable + 0x14u, &slot_fn) ||
        slot_fn == 0 ||
        slot_fn - req->isis_module != EXP3_ISIS_RVA_AUTODRAW_CREATE_GROUND ||
        !read_target_u32(slot_fn, &prologue) || prologue != 0x6aec8b55u) {
        set_note(req, "ISISAUTODRAW +0x14 slot/RVA/prologue guard failed; nothing called");
        req->status = EXP3_STATUS_T_CREATE_MISMATCH;
        return 0;
    }
    req->t_guard_checks++;
    req->t_slot_offset = 0x14u;
    req->t_function = slot_fn;
    req->t_function_rva = slot_fn - req->isis_module;
    req->t_prologue = prologue;
    create_terminal =
        (EXP3_AUTODRAW_CREATE_TERMINAL_FN)(uintptr_t)slot_fn;
    req->t_called = 1;
    req->g_op_called = 1;
    create_terminal((void *)(uintptr_t)req->autodraw_ptr, box,
                    req->g_in_device, req->g_in_value,
                    req->g_in_x, req->g_in_y, req->g_in_z, 0u);
    req->t_box0 = box[0];
    req->t_box1 = box[1];
    req->t_box2 = box[2];
    req->t_box3 = box[3];
    (void)read_target_u32(req->autodraw_ptr + EXP3_ISIS_AUTODRAW_PENDING_OFFSET,
                         &pending);
    req->t_pending_after = pending;
    after_ok = g_read_all(req);
    req->t_count_after = req->g_count;
    req->t_noncomponent_after = req->g_noncomponent_count;
    req->t_wire_count_after = req->g_wire_count;
    req->t_object_count_after = req->object_count;
    req->t_walk_after = req->object_walk_result;
    if (!after_ok || pending == 0 || req->pending_component != pending ||
        req->t_new_object_in_list != 0u) {
        set_note(req, "one native terminal creation call returned, but linked native readback did not confirm a new TERMINAL; stop, do not retry or save");
        req->status = EXP3_STATUS_T_CREATE_MISMATCH;
        return 0;
    }
    if (!t_find_one_terminal(req) ||
        req->t_new_object != pending ||
        req->t_inspect_fields_ok != 1u ||
        req->t_new_cts0 != (uint32_t)req->g_in_x ||
        req->t_new_cts1 != (uint32_t)req->g_in_y ||
        req->t_new_cts2 != req->g_in_z ||
        req->t_count_after != 6u || req->t_noncomponent_after != 1u ||
        req->t_wire_count_after != 0u || req->t_object_count_after != 8u) {
        set_note(req, "terminal creation returned but native RTTI/fields/list/count checks failed; stop, do not retry or save");
        req->status = EXP3_STATUS_T_CREATE_MISMATCH;
        return 0;
    }
    set_note(req, "one native ISISAUTODRAW+0x14 call created a linked real TERMINAL (vtable RVA 0xa11a0), type/label/CTS readback matched, six gates and zero wires unchanged; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static int g_save_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    if (!g_read_all(req)) {
        set_note(req, "generic save refused: native snapshot failed; nothing saved");
        req->status = EXP3_STATUS_G_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "generic save requires absolute new .pdsprj path; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "generic save path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0) {
        set_note(req, "refusing to overwrite existing output; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0) {
        set_note(req, "generic save could not isolate output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    *last_sep = '\0';
    if (!SetCurrentDirectoryA(dir)) {
        req->last_error = GetLastError();
        set_note(req, "generic save SetCurrentDirectory failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) return 0;
    req->g_op_requested = 1;
    req->g_op_called = 1;
    req->mg_save_attempted = 1;
    req->save_attempted = 1;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0u || req->file_exists_after == 0u) {
        set_note(req, "generic native save returned 0 or output missing; stop, do not retry");
        req->status = req->save_result == 0u ? EXP3_STATUS_SAVE_FAILED : EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "one native PDSPROJECT::save call wrote a new project from the current verified native state");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v71 isolated experiment: add DEVICE/PREFIX to the in-memory RLIB device
 * entry of one existing ACTIVE instance through the already imported native
 * LXLCORE PROPTEXT::add method.  This does not edit a library file or write
 * process fields directly.  It only proves what Proteus' own property object
 * serializes and reloads.
 */
typedef void (__attribute__((thiscall)) *EXP3_PROPTEXT_ADD_FN)(
    void *prop, const char *section, const char *key, const char *value, uint32_t flags);
typedef char *(__attribute__((thiscall)) *EXP3_PROPTEXT_GET_FN)(
    void *prop, const char *section, const char *key);

static int g_add_device_prefix_once(EXP3_CTL_REQUEST *req) {
    HMODULE core = 0;
    uint32_t idx = 0, device = 0, dvptr = 0, fn_add = 0, fn_get = 0, prologue = 0;
    EXP3_PROPTEXT_ADD_FN add_prop = 0;
    EXP3_PROPTEXT_GET_FN get_prop = 0;
    const char *found = 0;
    void *props = 0;
    req->g_op_requested = 1;
    req->px_requested = 1;
    if (!g_read_all(req)) {
        set_note(req, "device-prefix experiment requires readable native schematic; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    idx = (uint32_t)req->g_in_label_kind;
    if (idx >= req->g_count ||
        req->g_vtable_rva[idx] != EXP3_ISIS_RVA_ACTIVE_VTABLE ||
        req->g_in_value[0] == '\0' || strlen(req->g_in_value) >= 32u ||
        strcmp(req->g_device_name[idx], req->g_in_device) != 0) {
        set_note(req, "device-prefix experiment requires an ACTIVE index/device and short prefix; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    device = req->g_device_ptr[idx];
    if (device == 0 || !read_target_u32(device, &dvptr) ||
        dvptr - req->isis_module != EXP3_ISIS_RVA_DEVICE_VTABLE) {
        set_note(req, "device-prefix experiment could not verify the target DEVICE; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    core = GetModuleHandleA("LXLCORE.dll");
    if (core == 0) {
        set_note(req, "device-prefix experiment could not find loaded LXLCORE.dll; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    fn_add = (uint32_t)(uintptr_t)GetProcAddress(core, "?add@PROPTEXT@@QAEXPBD00G@Z");
    fn_get = (uint32_t)(uintptr_t)GetProcAddress(core, "?get@PROPTEXT@@QAEPADPBD0@Z");
    if (fn_add == 0 || fn_get == 0 ||
        fn_add - (uint32_t)(uintptr_t)core != 0x31170u ||
        fn_get - (uint32_t)(uintptr_t)core != 0x30480u ||
        !read_target_u32(fn_add, &prologue) || prologue != 0x6aec8b55u ||
        !read_target_u32(fn_get, &prologue) || prologue != 0x6aec8b55u) {
        req->px_add_rva = fn_add ? fn_add - (uint32_t)(uintptr_t)core : 0;
        req->px_get_rva = fn_get ? fn_get - (uint32_t)(uintptr_t)core : 0;
        set_note(req, "device-prefix experiment PROPTEXT exports/addresses/prologues differ; nothing called");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    req->px_add_rva = fn_add - (uint32_t)(uintptr_t)core;
    req->px_get_rva = fn_get - (uint32_t)(uintptr_t)core;
    add_prop = (EXP3_PROPTEXT_ADD_FN)(uintptr_t)fn_add;
    get_prop = (EXP3_PROPTEXT_GET_FN)(uintptr_t)fn_get;
    props = (void *)(uintptr_t)(device + 0xb4u);
    found = get_prop(props, "DEVICE", "PREFIX");
    if (found != 0) {
        copy_text(req->px_before, sizeof(req->px_before), found);
        req->px_before_exists = 1;
        if (strcmp(found, req->g_in_value) != 0) {
            set_note(req, "target device already has a different DEVICE/PREFIX; nothing called or overwritten");
            req->status = EXP3_STATUS_G_HIDE_MISMATCH;
            return 0;
        }
        copy_text(req->px_after, sizeof(req->px_after), found);
        req->px_after_exists = 1;
        if (!g_read_all(req) || idx >= req->g_count) {
            set_note(req, "device prefix already matches, but native readback failed; inspect only, do not retry");
            req->status = EXP3_STATUS_G_HIDE_MISMATCH;
            return 0;
        }
        set_note(req, "target DEVICE/PREFIX already matches; no property add called");
        req->status = EXP3_STATUS_OK;
        return 1;
    }
    req->g_op_called = 1;
    add_prop(props, "DEVICE", "PREFIX", req->g_in_value, 0u);
    found = get_prop(props, "DEVICE", "PREFIX");
    if (found != 0) {
        copy_text(req->px_after, sizeof(req->px_after), found);
        req->px_after_exists = 1;
    }
    if (!g_read_all(req) || idx >= req->g_count) {
        set_note(req, "device PROPTEXT::add/get returned, but native readback failed; inspect only, do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    if (found == 0 || strcmp(req->px_after, req->g_in_value) != 0) {
        set_note(req, "device PROPTEXT::add returned, but DEVICE/PREFIX does not read back as requested; do not retry");
        req->status = EXP3_STATUS_G_HIDE_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native PROPTEXT::add(DEVICE,PREFIX) call returned and read back; in-memory device property only; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v72: create the actual DCLOCK GENERATOR object (not CLOCK, not a LOGICSTATE).
 * The object layout size, type id, primary vtable and the three native callees
 * were established from the installed ISIS.DLL build and an official sample:
 *   - operator new(size) at ISIS+0x8daea is the allocator the loader uses;
 *   - named GENERATOR constructor at ISIS+0x7a130 (the fresh-object path,
 *     which loads the selector type's default name/properties); keyword
 *     "DCLOCK" maps to type_id 0xbb;
 *   - virtual map(CTS, flags) through primary vtable+0x54 (ISIS+0x7bd70);
 *   - DLIST_BASE::add(object, tail) = ISIS+0x5ff40 (this = object-list header).
 * A fresh blank schematic and all function identities/prologues are checked
 * before the single construction attempt.  No retries and no rollback method.
 */
static int gg_create_dclock_once(EXP3_CTL_REQUEST *req) {
    uint32_t isis = 0, word = 0, ctor_pro = 0, map_fn = 0, map_pro = 0;
    uint32_t add_fn = 0, add_pro = 0, obj = 0, vptr = 0, type_id = 0;
    uint32_t before_x = 0, before_y = 0, before_z = 0, flags_before = 0;
    uint32_t after_x = 0, after_y = 0, after_z = 0, flags_after = 0;
    uint32_t header = 0, first = 0, last = 0, next = 0;
    EXP3_NATIVE_ALLOC_FN alloc_fn = 0;
    EXP3_GENERATOR_NEW_FN ctor = 0;
    EXP3_GENERATOR_INSTANCE_FN instance_getter = 0;
    EXP3_GENERATOR_MAP_FN map_fn_ptr = 0;
    EXP3_OBJECT_LIST_ADD_FN add_fn_ptr = 0;
    EXP3_LABEL_SETTEXT_FN set_label_text = 0;
    HMODULE prims = 0;
    FARPROC set_label_proc = 0;
    char instance_text[32];
    int32_t x = req->g_in_x, y = req->g_in_y;
    const int32_t kGrid = 254000;
    const uint32_t initial_cts[3] = {0u, 0u, 0u};
    const char *label = req->g_in_ref[0] ? req->g_in_ref : "CLOCK";

    req->gg_requested = 1u;
    req->g_op_requested = 1u;
    if (!inspect_placement_state(req)) {
        return 0;
    }
    isis = req->isis_module;
    /* v85: allow appending a DCLOCK to a settled, non-empty verified schematic
     * as well as creating the first one in a fresh blank.  No pending autodraw
     * operation may exist while the native list is modified. */
    if (req->pending_component != 0u || req->object_count == 0u) {
        set_note(req, "DCLOCK creation requires a settled schematic with no pending object; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (req->g_in_z != 0u || x % kGrid != 0 || y % kGrid != 0 ||
        x < -22000000 || x > 5500000 || y < -3000000 || y > 12500000) {
        set_note(req, "DCLOCK position must be an in-range whole grid and rotation 0; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (strlen(label) > 15u) {
        set_note(req, "DCLOCK label must be at most 15 printable ASCII characters; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    for (word = 0u; label[word] != '\0'; ++word) {
        if ((unsigned char)label[word] < 0x20u || (unsigned char)label[word] > 0x7eu) {
            set_note(req, "DCLOCK label must be short printable ASCII; no call made");
            req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
            return 0;
        }
    }
    prims = GetModuleHandleA("PRIMS.dll");
    set_label_proc = prims ? GetProcAddress(prims, "?settext@LABEL@@QAEXPBD@Z") : 0;
    if (prims == 0 || set_label_proc == 0 ||
        (uint32_t)(uintptr_t)set_label_proc - (uint32_t)(uintptr_t)prims != EXP3_PRIMS_RVA_SETTEXT) {
        set_note(req, "PRIMS label setter identity differs; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (!read_target_u32(isis + EXP3_ISIS_RVA_GENERATOR_INSTANCE, &word) ||
        word != 0x83ec8b55u) {
        set_note(req, "GENERATOR INSTANCE getter identity differs; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (!read_target_u32(isis + EXP3_ISIS_RVA_OPERATOR_NEW, &word) ||
        (word & 0xffffu) != 0x25ffu ||
        !read_target_u32(isis + EXP3_ISIS_RVA_GENERATOR_NEW, &ctor_pro) ||
        ctor_pro != 0x6aec8b55u ||
        !read_target_u32(isis + EXP3_ISIS_RVA_GENERATOR_VTABLE + EXP3_GENERATOR_MAP_SLOT,
                         &map_fn) ||
        map_fn != isis + EXP3_ISIS_RVA_GENERATOR_MAP ||
        !read_target_u32(map_fn, &map_pro) || map_pro != 0x83ec8b55u ||
        !read_target_u32(isis + EXP3_ISIS_RVA_OBJECT_LIST_ADD, &add_pro) ||
        add_pro != 0x83ec8b55u) {
        set_note(req, "DCLOCK callee identities/prologues differ from analyzed build; no call made");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    alloc_fn = (EXP3_NATIVE_ALLOC_FN)(uintptr_t)(isis + EXP3_ISIS_RVA_OPERATOR_NEW);
    ctor = (EXP3_GENERATOR_NEW_FN)(uintptr_t)(isis + EXP3_ISIS_RVA_GENERATOR_NEW);
    instance_getter = (EXP3_GENERATOR_INSTANCE_FN)(uintptr_t)(isis + EXP3_ISIS_RVA_GENERATOR_INSTANCE);
    map_fn_ptr = (EXP3_GENERATOR_MAP_FN)(uintptr_t)map_fn;
    add_fn = isis + EXP3_ISIS_RVA_OBJECT_LIST_ADD;
    add_fn_ptr = (EXP3_OBJECT_LIST_ADD_FN)(uintptr_t)add_fn;
    set_label_text = (EXP3_LABEL_SETTEXT_FN)(uintptr_t)set_label_proc;

    obj = (uint32_t)(uintptr_t)alloc_fn(EXP3_GENERATOR_SIZE);
    req->gg_object = obj;
    if (obj == 0u || (obj & 3u) != 0u) {
        set_note(req, "native allocator returned no usable GENERATOR storage; no constructor called");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    req->g_op_called = 1u;
    req->gg_ctor_called = 1u;
    req->create_function = (uint32_t)(uintptr_t)ctor;
    req->create_function_rva = EXP3_ISIS_RVA_GENERATOR_NEW;
    if ((uint32_t)(uintptr_t)ctor((void *)(uintptr_t)obj, initial_cts, "DCLOCK") != obj ||
        !read_target_u32(obj, &vptr) ||
        vptr != isis + EXP3_ISIS_RVA_GENERATOR_VTABLE ||
        !read_target_u32(obj + 0x3cu, &type_id) ||
        type_id != EXP3_GENERATOR_TYPE_DCLOCK ||
        !read_target_u32(obj + 0x2cu, &before_x) ||
        !read_target_u32(obj + 0x30u, &before_y) ||
        !read_target_u32(obj + 0x34u, &before_z) ||
        !read_target_u32(obj + 0x28u, &flags_before)) {
        set_note(req, "one native GENERATOR constructor returned, but DCLOCK class/type/CTS verification failed; stop, do not retry");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    req->gg_vtable_rva = vptr - isis;
    req->gg_type_id = type_id;
    req->gg_cts_before_x = (int32_t)before_x;
    req->gg_cts_before_y = (int32_t)before_y;
    req->gg_cts_before_z = before_z;
    req->gg_list_flags_before = flags_before;
    req->g_new_pending = obj;
    req->g_new_vtable_rva = vptr - isis;

    set_label_text((void *)(uintptr_t)(obj + 0x44u), label);
    req->gg_map_called = 1u;
    map_fn_ptr((void *)(uintptr_t)obj, (uint32_t)x, (uint32_t)y, 0u, 1u);
    if (!read_target_u32(obj + 0x2cu, &after_x) ||
        !read_target_u32(obj + 0x30u, &after_y) ||
        !read_target_u32(obj + 0x34u, &after_z) ||
        after_x != (uint32_t)x || after_y != (uint32_t)y || after_z != 0u) {
        set_note(req, "DCLOCK native map returned, but requested CTS did not read back; stop, do not retry");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    req->gg_cts_after_x = (int32_t)after_x;
    req->gg_cts_after_y = (int32_t)after_y;
    req->gg_cts_after_z = after_z;

    if (!read_target_u32(isis + EXP3_ISIS_RVA_OBJECT_LIST_GLOBAL, &header) ||
        header == 0u || header != req->object_list_head ||
        !read_target_u32(header, &first) || !read_target_u32(header + 4u, &last)) {
        set_note(req, "DCLOCK object-list header unreadable after construction; stop, do not retry");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (first == 0u && last == 0u) {
        req->gg_list_add_called = 1u;
        add_fn_ptr((void *)(uintptr_t)header, obj, 1u);
        if (!read_target_u32(header, &first) || !read_target_u32(header + 4u, &last)) {
            set_note(req, "DCLOCK list-add returned, but list header cannot be re-read; stop, do not retry");
            req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
            return 0;
        }
        if (first != obj + 0x10u || last != obj + 0x10u) {
            set_note(req, "DCLOCK is not the sole linked list member after list-add; stop, do not retry");
            req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
            return 0;
        }
    } else if (first != 0u && last != 0u) {
        uint32_t previous_last = last, next_after_previous = 0;
        req->gg_list_add_called = 1u;
        add_fn_ptr((void *)(uintptr_t)header, obj, 1u);
        if (!read_target_u32(header, &first) || !read_target_u32(header + 4u, &last) ||
            !read_target_u32(previous_last, &next_after_previous)) {
            set_note(req, "DCLOCK list-append returned, but list links cannot be re-read; stop, do not retry");
            req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
            return 0;
        }
        if (first == 0u || last != obj + 0x10u || next_after_previous != obj + 0x10u) {
            set_note(req, "DCLOCK was not appended at the verified tail of the object list; stop, do not retry");
            req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
            return 0;
        }
    } else {
        set_note(req, "object list has exactly one nonzero endpoint; refusing to modify the list");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    if (!read_target_u32(obj + 0x10u, &next) || next != 0u ||
        !read_target_u32(obj + 0x28u, &flags_after)) {
        set_note(req, "DCLOCK object is not a correctly linked list tail; stop, do not retry");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    req->gg_list_count_after = 1u;
    req->gg_list_first = first;
    req->gg_list_last = last;
    req->gg_list_flags_after = flags_after;
    memset(instance_text, 0, sizeof(instance_text));
    (void)instance_getter((void *)(uintptr_t)(obj + 0x0cu), "INSTANCE");
    if (!read_target_cstr(obj + 0x178u, instance_text, sizeof(instance_text)) ||
        instance_text[0] != 'P' || instance_text[1] == '\0') {
        set_note(req, "GENERATOR INSTANCE getter returned, but persistent UID did not read back; stop, do not retry");
        req->status = EXP3_STATUS_GG_CREATE_MISMATCH;
        return 0;
    }
    copy_text(req->px_after, sizeof(req->px_after), instance_text);
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one native named GENERATOR ctor(DCLOCK,0xbb) -> map -> list-add created and verified DCLOCK; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v73 scratch-only experiment: feed a NAME=<value> PROPTOOL to the generator's
 * own primary-vtable+0x68 name-assignment method.  This uses the installed
 * PRIMS PROPTOOL constructor/parser and ISIS's normal generator method, rather
 * than writing the generator's validity field or label storage directly.
 */
typedef void (__attribute__((thiscall)) *EXP3_PROPTOOL_CTOR_FN)(void *self);
typedef int (__attribute__((thiscall)) *EXP3_PROPTOOL_EDIT_FN)(void *self, int *mode);
typedef int (__attribute__((thiscall)) *EXP3_PROPTOOL_TEST_FN)(
    void *self, int action, const char *name);
typedef char *(__attribute__((thiscall)) *EXP3_PROPTOOL_NEXTVALUE_FN)(void *self);
typedef int (__attribute__((thiscall)) *EXP3_GG_NAME_ASSIGN_FN)(void *obj, void *prop);

static int gg_assign_dclock_name_once(EXP3_CTL_REQUEST *req) {
    uint32_t isis = 0, first = 0, last = 0, obj = 0, vptr = 0, type_id = 0;
    uint32_t fn = 0, pro = 0, flags_before = 0, flags_after = 0, valid_after = 0;
    uint32_t prims = 0;
    HMODULE prims_module = 0;
    FARPROC proc = 0;
    EXP3_PROPTOOL_CTOR_FN pt_ctor = 0;
    EXP3_PROPTOOL_EDIT_FN pt_edit = 0;
    EXP3_PROPTOOL_TEST_FN pt_test = 0;
    EXP3_PROPTOOL_NEXTVALUE_FN pt_next = 0;
    EXP3_GG_NAME_ASSIGN_FN assign_name = 0;
    unsigned char prop[0x200];
    char label_before[32];
    char label_after[32];
    int assign_ret = 0;
    size_t name_len = 0;
    char input[32];

    req->gg_requested = 1u;
    req->g_op_requested = 1u;
    req->px_requested = 1u;
    if (!inspect_placement_state(req)) return 0;
    isis = req->isis_module;
    if (req->object_count != 2u || req->first_object != req->object_list_head ||
        !read_target_u32(req->object_list_head, &first) ||
        !read_target_u32(req->object_list_head + 4u, &last) ||
        first == 0u || first != last || first == req->object_list_head ||
        (first & 3u) != 0u) {
        set_note(req, "DCLOCK name assignment requires exactly one linked object; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    obj = first - 0x10u;
    if (!read_target_u32(obj, &vptr) ||
        vptr != isis + EXP3_ISIS_RVA_GENERATOR_VTABLE ||
        !read_target_u32(obj + 0x3cu, &type_id) ||
        type_id != EXP3_GENERATOR_TYPE_DCLOCK ||
        !read_target_u32(obj + 0x28u, &flags_before) ||
        !read_target_cstr(obj + 0x48u, label_before, sizeof(label_before))) {
        set_note(req, "DCLOCK name assignment could not verify the sole GENERATOR; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    req->gg_object = obj;
    req->gg_type_id = type_id;
    req->gg_list_flags_before = flags_before;
    copy_text(req->px_before, sizeof(req->px_before), label_before);
    req->px_before_exists = 1;
    name_len = strlen(req->g_in_ref);
    if (name_len == 0u || name_len > 15u || strlen(req->g_in_ref) > 15u) {
        set_note(req, "DCLOCK name assignment requires a 1..15 character ASCII name; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    for (pro = 0u; pro < (uint32_t)name_len; ++pro) {
        unsigned char c = (unsigned char)req->g_in_ref[pro];
        if (c < 0x20u || c > 0x7eu || c == '=' || c == '{' || c == '}') {
            set_note(req, "DCLOCK name contains a character not accepted by this NAME=... probe; no call made");
            req->status = EXP3_STATUS_GG_NAME_MISMATCH;
            return 0;
        }
    }
    if (name_len + 6u > sizeof(input)) {
        set_note(req, "DCLOCK NAME probe buffer would overflow; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    strcpy(input, "NAME=");
    strcat(input, req->g_in_ref);
    prims_module = GetModuleHandleA("PRIMS.dll");
    prims = (uint32_t)(uintptr_t)prims_module;
    if (prims_module == 0 || prims == 0u) {
        set_note(req, "DCLOCK name assignment could not find loaded PRIMS.dll; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    if (!read_target_u32(isis + EXP3_ISIS_RVA_GENERATOR_VTABLE + 0x68u, &fn) ||
        fn != isis + 0x7ab10u ||
        !read_target_u32(fn, &pro) || pro != 0x56ec8b55u) {
        set_note(req, "generator name-assignment method identity/prologue differs from analyzed build; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    assign_name = (EXP3_GG_NAME_ASSIGN_FN)(uintptr_t)fn;
    proc = GetProcAddress(prims_module, "??0PROPTOOL@@QAE@XZ");
    if (proc == 0 || (uint32_t)(uintptr_t)proc - prims != 0xec90u ||
        !read_target_u32((uint32_t)(uintptr_t)proc, &pro) || pro != 0x057e0ff3u) {
        set_note(req, "PRIMS PROPTOOL constructor identity differs; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    pt_ctor = (EXP3_PROPTOOL_CTOR_FN)(uintptr_t)proc;
    proc = GetProcAddress(prims_module, "?edit@PROPTOOL@@QAEHPAW4PATAPPMODES@@@Z");
    if (proc == 0 || (uint32_t)(uintptr_t)proc - prims != 0xed30u ||
        !read_target_u32((uint32_t)(uintptr_t)proc, &pro) || pro != 0x53ec8b55u) {
        set_note(req, "PRIMS PROPTOOL::edit identity differs; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    pt_edit = (EXP3_PROPTOOL_EDIT_FN)(uintptr_t)proc;
    proc = GetProcAddress(prims_module, "?test@PROPTOOL@@QAEHW4PATACTIONS@@PAD@Z");
    if (proc == 0 || (uint32_t)(uintptr_t)proc - prims != 0xee90u) {
        set_note(req, "PRIMS PROPTOOL::test identity differs; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    pt_test = (EXP3_PROPTOOL_TEST_FN)(uintptr_t)proc;
    proc = GetProcAddress(prims_module, "?nextvalue@PROPTOOL@@QAEPADXZ");
    if (proc == 0 || (uint32_t)(uintptr_t)proc - prims != 0xeed0u ||
        !read_target_u32((uint32_t)(uintptr_t)proc, &pro) || pro != 0x83ec8b55u) {
        set_note(req, "PRIMS PROPTOOL::nextvalue identity differs; no call made");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    pt_next = (EXP3_PROPTOOL_NEXTVALUE_FN)(uintptr_t)proc;

    /* Build the native value object on our own stack.  Static analysis of the
     * PRIMS PROPTOOL (0xec90..0xefd2) shows that PROPTOOL::edit is a dialog
     * wrapper (rm_get("pat_edit")), not a string parser.  A populated tool
     * value consists of: normalized text at +0x33, property name at +0x66,
     * PATACTIONS set-value mode 0 at +0xd8.  These fields belong to our own
     * local input object, never to the generator. */
    memset(prop, 0, sizeof(prop));
    pt_ctor(prop);
    strcpy((char *)(prop + 0x33), input);
    strcpy((char *)(prop + 0x66), "NAME");
    *(int *)(prop + 0xd8) = 0;
    req->gg_ctor_called = 1u;
    if (pt_test(prop, 0, "NAME") == 0 ||
        pt_next(prop) == 0 || strcmp((char *)pt_next(prop), req->g_in_ref) != 0) {
        set_note(req, "PRIMS PROPTOOL local value self-test did not yield NAME=<requested name>; generator method NOT called");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    req->g_op_called = 1u;
    assign_ret = assign_name((void *)(uintptr_t)obj, prop);
    req->gg_ctor_called = (uint32_t)assign_ret;
    if (!read_target_u32(obj + 0x28u, &flags_after) ||
        !read_target_u32(obj + 0x1b4u, &valid_after) ||
        !read_target_cstr(obj + 0x48u, label_after, sizeof(label_after))) {
        set_note(req, "generator name-assignment method returned, but native readback failed; stop, do not retry");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    copy_text(req->px_after, sizeof(req->px_after), label_after);
    req->px_after_exists = 1;
    req->gg_list_flags_after = flags_after;
    req->gg_list_count_after = valid_after;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    if (assign_name == 0 || assign_ret == 0 || valid_after != 1u ||
        strcmp(label_after, req->g_in_ref) != 0) {
        set_note(req, "generator name-assignment returned but name/validity did not verify; inspect only, do not retry");
        req->status = EXP3_STATUS_GG_NAME_MISMATCH;
        return 0;
    }
    set_note(req, "one native generator NAME assignment returned; name and validity read back; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * Save a document whose sole object is the created DCLOCK GENERATOR.  This
 * intentionally does not call the COMPONENT-only g_read_all.  Save is native
 * PDSPROJECT::save to a new absolute path and is never retried here.
 */
static int gg_save_copy(EXP3_CTL_REQUEST *req) {
    EXP3_CREATE_DESIGN_PROJECT_FN ignored_create = 0;
    EXP3_SAVE_PROJECT_FN save_project = 0;
    char normalized[EXP3_PATH_CHARS], dir[EXP3_PATH_CHARS];
    DWORD normalized_len = 0;
    char *last_sep = 0;
    WIN32_FILE_ATTRIBUTE_DATA before, after;
    uint32_t vptr = 0, type_id = 0, first = 0, last = 0, obj = 0;

    if (!inspect_placement_state(req)) return 0;
    if (req->object_count < 2u || req->first_object != req->object_list_head ||
        !read_target_u32(req->object_list_head, &first) ||
        !read_target_u32(req->object_list_head + 4u, &last) ||
        first == 0u || last == 0u || first == req->object_list_head) {
        set_note(req, "DCLOCK save requires a non-empty verified object list; nothing saved");
        req->status = EXP3_STATUS_GG_SAVE_MISMATCH;
        return 0;
    }
    obj = first - 0x10u;
    if ((first & 3u) != 0u ||
        !read_target_u32(obj, &vptr) ||
        vptr != req->isis_module + EXP3_ISIS_RVA_GENERATOR_VTABLE ||
        !read_target_u32(obj + 0x3cu, &type_id) ||
        type_id != EXP3_GENERATOR_TYPE_DCLOCK) {
        set_note(req, "DCLOCK save requires the first linked object to verify as GENERATOR type 0xbb; nothing saved");
        req->status = EXP3_STATUS_GG_SAVE_MISMATCH;
        return 0;
    }
    if (req->path[0] == '\0' || !(req->path[1] == ':' && req->path[2] == '\\')) {
        set_note(req, "DCLOCK save requires an absolute new .pdsprj path; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    normalized_len = GetFullPathNameA(req->path, EXP3_PATH_CHARS, normalized, 0);
    if (normalized_len == 0 || normalized_len >= EXP3_PATH_CHARS ||
        !text_ends_with_pdsprj(normalized)) {
        set_note(req, "DCLOCK save path normalization failed; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    copy_text(req->path, EXP3_PATH_CHARS, normalized);
    memset(&before, 0, sizeof(before));
    req->file_exists_before = GetFileAttributesExA(req->path, GetFileExInfoStandard, &before) ? 1u : 0u;
    req->saved_path_exists_before = req->file_exists_before;
    if (req->file_exists_before != 0u) {
        set_note(req, "refusing to overwrite existing DCLOCK output; nothing saved");
        req->status = EXP3_STATUS_TARGET_EXISTS;
        return 0;
    }
    copy_text(dir, sizeof(dir), req->path);
    last_sep = strrchr(dir, '\\');
    if (last_sep == 0 || !SetCurrentDirectoryA((*last_sep = '\0', dir))) {
        req->last_error = GetLastError();
        set_note(req, "DCLOCK save could not enter output directory; nothing saved");
        req->status = EXP3_STATUS_BAD_PATH;
        return 0;
    }
    if (!resolve_project_symbols(req, &ignored_create, &save_project)) return 0;
    req->save_attempted = 1u;
    req->save_result = (uint32_t)(unsigned int)
        save_project((void *)(uintptr_t)(req->project + 0x644), req->path);
    memset(&after, 0, sizeof(after));
    req->file_exists_after = GetFileAttributesExA(req->path, GetFileExInfoStandard, &after) ? 1u : 0u;
    req->saved_path_exists_after = req->file_exists_after;
    if (req->file_exists_after != 0u) {
        req->file_size_low = after.nFileSizeLow;
        req->file_size_high = after.nFileSizeHigh;
    }
    if (req->save_result == 0u || req->file_exists_after == 0u) {
        set_note(req, "native DCLOCK save returned 0 or output missing; stop, do not retry");
        req->status = req->save_result == 0u ? EXP3_STATUS_SAVE_FAILED : EXP3_STATUS_FILE_MISSING;
        return 0;
    }
    set_note(req, "one native PDSPROJECT::save wrote the DCLOCK GENERATOR project to a new file");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v79: enter the already-confirmed normal property-assignment handler ONCE.
 * The editor pointer comes from the validated ISISAPP primary object; the
 * handler's single this argument is checked against its live machine code
 * (prologue and plain ret), and the embedded editor PROPTOOL is addressed as
 * editor+0x2028. The actual property text is obtained by the native dialog in
 * PROPTOOL::edit. This function never writes a target object field directly and
 * never retries. It requires the sole DCLOCK to be selected by the user.
 */
typedef int (__attribute__((thiscall)) *EXP3_PROPERTY_TOOL_HANDLER_FN)(void *editor);

static __attribute__((noinline)) int gp_property_tool_once(EXP3_CTL_REQUEST *req) {
    uint32_t isis = 0, base = 0, fn = 0, pro = 0, prop = 0;
    uint32_t header = 0, node = 0, next = 0, obj = 0, vptr = 0, type_id = 0;
    uint32_t flags = 0, valid = 0, state = 0, word = 0;
    uint32_t seen[EXP3_OBJECT_WALK_LIMIT];
    uint32_t count = 0, dc_count = 0, selected_dc = 0;
    EXP3_PROPERTY_TOOL_HANDLER_FN handler = 0;
    int handler_return = 0;

    req->gp_requested = 1u;
    if (!inspect_placement_state(req)) {
        set_note(req, "Property Assignment guard could not validate the current project; handler not called");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    isis = req->isis_module;
    base = req->isisapp_base;
    if (base == 0u || req->design_before != base + EXP3_ISIS_ISISAPP_SECONDARY_OFFSET ||
        req->isisapp_primary_vtable_rva != EXP3_ISIS_RVA_ISISAPP_VTABLE) {
        set_note(req, "Property Assignment guard: editor pointer/vtable is not the verified ISISAPP object; no call");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    fn = isis + 0x15a40u;
    if (!read_target_u32(fn, &pro) || pro != 0x51ec8b55u) {
        set_note(req, "Property Assignment guard: command-50 handler prologue differs; no call");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    prop = base + 0x2028u;
    if (!read_target_u32(prop + 0xd4u, &req->gp_prop_d4_before) ||
        !read_target_u32(prop + 0xd8u, &req->gp_prop_d8_before) ||
        !read_target_u32(prop + 0xe0u, &req->gp_prop_e0_before)) {
        set_note(req, "Property Assignment guard: embedded editor PROPTOOL state is unreadable; no call");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    req->gp_editor_ptr = base;
    req->gp_handler_ptr = fn;
    req->gp_handler_prologue = pro;
    req->gp_prop_ptr = prop;

    header = req->object_list_head;
    if (!read_target_u32(header, &node)) {
        set_note(req, "Property Assignment guard: graph object list is unreadable; no call");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    while (node != 0u && node != 0x10u) {
        if (count >= EXP3_OBJECT_WALK_LIMIT || node < 0x10000u || (node & 3u) != 0u) {
            set_note(req, "Property Assignment guard: object walk is not clean; no call");
            req->status = EXP3_STATUS_GP_NOT_READY;
            return 0;
        }
        for (word = 0u; word < count; ++word) {
            if (seen[word] == node) {
                set_note(req, "Property Assignment guard: object walk found a cycle; no call");
                req->status = EXP3_STATUS_GP_NOT_READY;
                return 0;
            }
        }
        seen[count++] = node;
        obj = node - 0x10u;
        if (!read_target_u32(obj, &vptr)) {
            set_note(req, "Property Assignment guard: a graph object vtable is unreadable; no call");
            req->status = EXP3_STATUS_GP_NOT_READY;
            return 0;
        }
        if (vptr == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            if (!read_target_u32(obj + 0x3cu, &type_id)) {
                set_note(req, "Property Assignment guard: a generator type could not be read; no call");
                req->status = EXP3_STATUS_GP_NOT_READY;
                return 0;
            }
            if (type_id == EXP3_GENERATOR_TYPE_DCLOCK) {
                ++dc_count;
                if (!read_target_u32(obj + 0x28u, &flags) ||
                    !read_target_u32(obj + 0x1b4u, &valid) ||
                    !read_target_u32(obj + 0x1b8u, &state)) {
                    set_note(req, "Property Assignment guard: DCLOCK state is unreadable; no call");
                    req->status = EXP3_STATUS_GP_NOT_READY;
                    return 0;
                }
                if ((flags & 0x800u) != 0u) {
                    ++selected_dc;
                }
                if (dc_count == 1u) {
                    req->gp_object = obj;
                    req->gp_flags_before = flags;
                    req->gp_valid_before = valid;
                    req->gp_state_before = state;
                    req->gp_label_before[0] = '\0';
                    req->gp_text_before[0] = '\0';
                    if (!read_target_cstr(obj + 0x48u, req->gp_label_before,
                                          sizeof(req->gp_label_before)) ||
                        !read_target_cstr(obj + 0xc0u, req->gp_text_before,
                                          sizeof(req->gp_text_before))) {
                        set_note(req, "Property Assignment guard: DCLOCK text storage is unreadable; no call");
                        req->status = EXP3_STATUS_GP_NOT_READY;
                        return 0;
                    }
                }
            }
        }
        if (!read_target_u32(node, &next) || next == node) {
            set_note(req, "Property Assignment guard: graph list next pointer is invalid; no call");
            req->status = EXP3_STATUS_GP_NOT_READY;
            return 0;
        }
        node = next;
    }
    req->gp_dclock_count = dc_count;
    req->gp_selected_dclock_count = selected_dc;
    if (dc_count != 1u || selected_dc != 1u || (req->gp_flags_before & 0x800u) == 0u) {
        set_note(req, "Property Assignment guard: exactly one selected DCLOCK is required; handler NOT called");
        req->status = EXP3_STATUS_GP_NOT_READY;
        return 0;
    }
    req->gp_guard_ok = 1u;
    req->gp_called = 1u;
    handler = (EXP3_PROPERTY_TOOL_HANDLER_FN)(uintptr_t)fn;
    handler_return = handler((void *)(uintptr_t)base);
    req->gp_return = (int32_t)handler_return;

    obj = req->gp_object;
    if (!read_target_u32(obj + 0x28u, &req->gp_flags_after) ||
        !read_target_u32(obj + 0x1b4u, &req->gp_valid_after) ||
        !read_target_u32(obj + 0x1b8u, &req->gp_state_after) ||
        !read_target_cstr(obj + 0x48u, req->gp_label_after, sizeof(req->gp_label_after)) ||
        !read_target_cstr(obj + 0xc0u, req->gp_text_after, sizeof(req->gp_text_after)) ||
        !read_target_u32(prop + 0xd4u, &req->gp_prop_d4_after) ||
        !read_target_u32(prop + 0xd8u, &req->gp_prop_d8_after) ||
        !read_target_u32(prop + 0xe0u, &req->gp_prop_e0_after)) {
        set_note(req, "Property Assignment handler returned, but post-call DCLOCK readback failed; stop, do not retry");
        req->status = EXP3_STATUS_GP_RESULT_MISMATCH;
        return 0;
    }
    if (strcmp(req->gp_label_after, "CLK1") != 0 || req->gp_valid_after != 1u) {
        set_note(req, "Property Assignment handler returned but NAME/CLK1 validity did not verify; stop, do not retry");
        req->status = EXP3_STATUS_GP_RESULT_MISMATCH;
        return 0;
    }
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one Property Assignment Tool dialog call returned and NAME=CLK1/valid read back; not saved by this command");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v80: pure read-only inspection of the one reopened DCLOCK generator.
 * The four virtual methods are the ones already used by the installed
 * GENERATOR's own mapping/get-bounds paths: +0x8c pin count, +0x94 pin point,
 * +0x98 pin label, +0x1c bounds.  +0x18 returns the placement/CTS fields.
 * Only caller-owned buffers and response fields are written.  In particular
 * this function never calls map, the property handler, draw or save.
 */
static int gi_inspect_dclock_readonly(EXP3_CTL_REQUEST *req) {
    uint32_t isis = 0, node = 0, next = 0, obj = 0, vptr = 0;
    uint32_t walk_count = 0, dclock_count = 0, dclock_index = 0;
    uint32_t type_id = 0, flags = 0, valid = 0, state = 0;
    uint32_t slots[2] = {0}, getcts_addr = 0, count_addr = 0;
    uint32_t point_addr = 0, label_addr = 0, box_addr = 0, word = 0;
    uint32_t i = 0, mode = 0;
    int32_t count = 0;
    char object_label[64];
    EXP3_GENERATOR_CTS_OBS cts;
    EXP3_GENERATOR_GETCTS_FN get_cts = 0;
    EXP3_COMPONENT_PINCOUNT_FN count_fn = 0;
    EXP3_COMPONENT_GETPOINT_FN point_fn = 0;
    EXP3_COMPONENT_PINLABEL_FN label_fn = 0;
    EXP3_GENERATOR_GETBOX_FN box_fn = 0;
    const uint32_t box_modes[3] = {0u, 1u, 2u};

    req->gi_requested = 1u;
    /* v85: g_in_label_kind selects the 0-based DCLOCK ordinal in list order. */
    dclock_index = (uint32_t)req->g_in_label_kind;
    req->gi_label0[0] = '\0';
    req->gi_label1[0] = '\0';
    req->gi_text[0] = '\0';
    if (!inspect_placement_state(req)) {
        set_note(req, "DCLOCK inspection could not validate the active schematic; no virtual method called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    isis = req->isis_module;
    if (req->pending_component != 0u ||
        !read_target_u32(req->object_list_head, &node)) {
        set_note(req, "DCLOCK inspection requires a settled graph list and no pending object; nothing called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    /* v82: a wired schematic also contains the probe and a native junction.
     * Walk the whole verified graph list and require exactly one DCLOCK. */
    while (node != 0u && node != 0x10u) {
        if (walk_count >= EXP3_OBJECT_WALK_LIMIT || node < 0x10010u ||
            (node & 3u) != 0u || node == req->object_list_head ||
            !read_target_u32(node, &next) || !read_target_u32(node - 0x10u, &vptr)) {
            set_note(req, "DCLOCK inspection found an invalid graph list walk; nothing called");
            req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
            return 0;
        }
        ++walk_count;
        if (vptr == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            if (!read_target_u32(node - 0x10u + 0x3cu, &type_id) ||
                type_id != EXP3_GENERATOR_TYPE_DCLOCK) {
                set_note(req, "DCLOCK inspection found an unsupported generator type; nothing called");
                req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
                return 0;
            }
            if (dclock_count == dclock_index) {
                obj = node - 0x10u;
            }
            ++dclock_count;
        }
        node = next;
    }
    if (dclock_count == 0u || dclock_index >= dclock_count ||
        req->object_count != walk_count + 1u || obj == 0u) {
        set_note(req, "DCLOCK inspection could not find the requested DCLOCK ordinal in the complete graph list; nothing called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    if (!read_target_u32(obj, &vptr) ||
        vptr != isis + EXP3_ISIS_RVA_GENERATOR_VTABLE ||
        !read_target_u32(obj + 0x3cu, &type_id) || type_id != EXP3_GENERATOR_TYPE_DCLOCK ||
        !read_target_u32(obj + 0x28u, &flags) ||
        !read_target_u32(obj + 0x1b4u, &valid) ||
        !read_target_u32(obj + 0x1b8u, &state) ||
        !read_target_cstr(obj + 0x48u, object_label, sizeof(object_label)) ||
        valid > 1u || (valid == 1u && strcmp(object_label, "CLK1") != 0) ||
        !read_target_u32(obj + 0x18cu, &slots[0]) ||
        !read_target_u32(obj + 0x198u, &slots[1]) ||
        !read_target_cstr(obj + 0xc4u, req->gi_text, sizeof(req->gi_text))) {
        set_note(req, "DCLOCK inspection requires a valid DCLOCK generator (unnamed valid=0 or verified CLK1/valid=1) and readable stimulus text; nothing called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    req->gi_object = obj;
    req->gi_vtable_rva = vptr - isis;
    req->gi_type_id = type_id;
    req->gi_flags = flags;
    req->gi_valid = valid;
    req->gi_state = state;
    req->gi_pin_slot0 = slots[0];
    req->gi_pin_slot1 = slots[1];
    if (!read_target_u32(vptr + 0x18u, &getcts_addr) ||
        !read_target_u32(vptr + 0x8cu, &count_addr) ||
        !read_target_u32(vptr + 0x94u, &point_addr) ||
        !read_target_u32(vptr + 0x98u, &label_addr) ||
        !read_target_u32(vptr + 0x1cu, &box_addr) ||
        getcts_addr != isis + 0x7bbd0u ||
        count_addr != isis + 0x7c4c0u ||
        point_addr != isis + 0x664b0u ||
        label_addr != isis + 0x607a0u ||
        box_addr != isis + 0x7b8d0u ||
        !read_target_u32(getcts_addr, &word) || word != 0x8bec8b55u ||
        !read_target_u32(count_addr, &word) || word != 0x000002b8u ||
        !read_target_u32(point_addr, &word) || word != 0x8bec8b55u ||
        !read_target_u32(label_addr, &word) || word != 0x04c2c033u ||
        !read_target_u32(box_addr, &word) || word != 0x83ec8b55u) {
        set_note(req, "DCLOCK inspection refused: installed GENERATOR read-only method identities/prologues differ; nothing called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    req->gi_guard_ok = 1u;
    get_cts = (EXP3_GENERATOR_GETCTS_FN)(uintptr_t)getcts_addr;
    count_fn = (EXP3_COMPONENT_PINCOUNT_FN)(uintptr_t)count_addr;
    point_fn = (EXP3_COMPONENT_GETPOINT_FN)(uintptr_t)point_addr;
    label_fn = (EXP3_COMPONENT_PINLABEL_FN)(uintptr_t)label_addr;
    box_fn = (EXP3_GENERATOR_GETBOX_FN)(uintptr_t)box_addr;

    memset(&cts, 0, sizeof(cts));
    if (get_cts((void *)(uintptr_t)obj, &cts) != 1) {
        set_note(req, "GENERATOR placement getter returned an unexpected result; no other getter called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    req->gi_cts_x = (int32_t)cts.x;
    req->gi_cts_y = (int32_t)cts.y;
    req->gi_cts_z = (uint32_t)cts.z | ((uint32_t)cts.z_high << 16);

    req->gi_count_called++;
    count = count_fn((const void *)(uintptr_t)obj);
    req->gi_pin_count = count;
    if (count != 2) {
        set_note(req, "GENERATOR native pin-count getter did not return two; no point/label/box getter called");
        req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
        return 0;
    }
    for (i = 0u; i < 2u; ++i) {
        EXP3_POINT32 point;
        EXP3_POINT32 *returned_point;
        const char *native_label = 0;
        memset(&point, 0, sizeof(point));
        req->gi_point_calls++;
        returned_point = point_fn((void *)(uintptr_t)obj, &point, (int)i);
        if (returned_point != &point) {
            set_note(req, "GENERATOR native pin-point getter did not return its caller buffer; stop read-only inspection");
            req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
            return 0;
        }
        req->gi_point_returns_ok++;
        if (i == 0u) {
            req->gi_point0_x = point.x;
            req->gi_point0_y = point.y;
        } else {
            req->gi_point1_x = point.x;
            req->gi_point1_y = point.y;
        }
        req->gi_label_calls++;
        native_label = label_fn((void *)(uintptr_t)obj, (int)i);
        if (i == 0u) {
            req->gi_label0_returned = (uint32_t)(uintptr_t)native_label;
        } else {
            req->gi_label1_returned = (uint32_t)(uintptr_t)native_label;
        }
        if (native_label != 0) {
            if (!read_target_cstr((uint32_t)(uintptr_t)native_label,
                                  i == 0u ? req->gi_label0 : req->gi_label1,
                                  sizeof(req->gi_label0))) {
                set_note(req, "GENERATOR native pin-label getter returned an unreadable pointer; stop read-only inspection");
                req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
                return 0;
            }
        }
    }
    for (i = 0u; i < 3u; ++i) {
        int32_t box[4] = {0, 0, 0, 0};
        int32_t *returned_box;
        req->gi_box_calls++;
        mode = box_modes[i];
        returned_box = box_fn((void *)(uintptr_t)obj, box, (int)mode);
        if (returned_box != box) {
            set_note(req, "GENERATOR native bounds getter did not return its caller buffer; stop read-only inspection");
            req->status = EXP3_STATUS_GI_INSPECT_MISMATCH;
            return 0;
        }
        req->gi_box_returns_ok++;
        if (mode == 0u) {
            memcpy(req->gi_box0, box, sizeof(box));
        } else if (mode == 1u) {
            memcpy(req->gi_box1, box, sizeof(box));
        } else {
            memcpy(req->gi_box2, box, sizeof(box));
        }
    }
    set_note(req, "read-only: native DCLOCK placement, two pin points, pin labels, three bounds modes and persisted stimulus text read; no write method called");
    req->status = EXP3_STATUS_OK;
    return 1;
}

/*
 * v86: replace the persisted DCLOCK stimulus text for one ordinal.
 * The text is an inline C string at obj+0xc4, before the verified pin slots
 * at +0x18c/+0x198; the new text is bounded to 48 characters.  The command
 * validates the settled schematic, the DCLOCK ordinal and the script shape
 * {INIT=LOW}\n{START=0}\n{COUNT=-1}\n{CLOCK=<digits>[.<digits>]}\n, writes
 * exactly that string, then verifies readback plus unchanged flags, label
 * validity, state and both pin slots.  No other object field is written.
 */
static int gi_set_dclock_text_once(EXP3_CTL_REQUEST *req) {
    uint32_t isis = 0, node = 0, next = 0, obj = 0, vptr = 0, type_id = 0;
    uint32_t walk_count = 0, dclock_count = 0, dclock_index = 0;
    uint32_t flags_before = 0, flags_after = 0, valid_before = 0, valid_after = 0;
    uint32_t state_before = 0, state_after = 0;
    uint32_t slot0_before = 0, slot1_before = 0, slot0_after = 0, slot1_after = 0;
    char old_text[256], new_text[EXP3_G_VALUE_CHARS], after[256];
    SIZE_T written = 0;
    size_t len = 0, prefix_len = 0, i = 0;
    int seen_dot = 0, digits = 0;
    static const char prefix[] = "{INIT=LOW}\n{START=0}\n{COUNT=-1}\n{CLOCK=";

    req->gs_requested = 1u;
    memset(old_text, 0, sizeof(old_text));
    memset(new_text, 0, sizeof(new_text));
    memset(after, 0, sizeof(after));
    copy_text(new_text, sizeof(new_text), req->g_in_value);
    len = strlen(new_text);
    prefix_len = strlen(prefix);
    if (!inspect_placement_state(req)) {
        /* A freshly created component can leave the autodraw pending pointer
         * nonzero.  The text write only touches obj+0xc4 of a listed DCLOCK,
         * so accept the identified schematic when only that pending bit is
         * missing, exactly like the generic read-only inventory does. */
        if (req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
        } else {
            set_note(req, "DCLOCK stimulus update: active schematic identification failed; nothing written");
            req->status = EXP3_STATUS_GI_SET_MISMATCH;
            return 0;
        }
    }
    isis = req->isis_module;
    if (req->object_count < 2u ||
        len < prefix_len + 3u || len > 48u ||
        strncmp(new_text, prefix, prefix_len) != 0 ||
        new_text[len - 2u] != '}' || new_text[len - 1u] != '\n') {
        set_note(req, "DCLOCK stimulus update requires a settled schematic and the full {INIT=LOW}{START=0}{COUNT=-1}{CLOCK=...} text; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    for (i = prefix_len; i + 2u < len; ++i) {
        char c = new_text[i];
        if (c == '.') {
            if (seen_dot) { digits = -1; break; }
            seen_dot = 1;
            continue;
        }
        if (c >= '0' && c <= '9') { digits++; continue; }
        digits = -1;
        break;
    }
    if (digits <= 0) {
        set_note(req, "DCLOCK stimulus update requires a decimal CLOCK number without sign or exponent; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    dclock_index = (uint32_t)req->g_in_label_kind;
    if (!read_target_u32(req->object_list_head, &node)) {
        set_note(req, "DCLOCK stimulus update: object list header unreadable; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    while (node != 0u) {
        if (walk_count >= EXP3_OBJECT_WALK_LIMIT || node < 0x10010u ||
            (node & 3u) != 0u || node == req->object_list_head ||
            !read_target_u32(node, &next) || !read_target_u32(node - 0x10u, &vptr)) {
            set_note(req, "DCLOCK stimulus update found an invalid graph list walk; nothing written");
            req->status = EXP3_STATUS_GI_SET_MISMATCH;
            return 0;
        }
        ++walk_count;
        if (vptr == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            if (!read_target_u32(node - 0x10u + 0x3cu, &type_id) ||
                type_id != EXP3_GENERATOR_TYPE_DCLOCK) {
                set_note(req, "DCLOCK stimulus update found an unsupported generator type; nothing written");
                req->status = EXP3_STATUS_GI_SET_MISMATCH;
                return 0;
            }
            if (dclock_count == dclock_index) { obj = node - 0x10u; }
            ++dclock_count;
        }
        node = next;
    }
    if (obj == 0u || dclock_count == 0u || dclock_index >= dclock_count ||
        req->object_count != walk_count + 1u) {
        set_note(req, "DCLOCK stimulus update could not find the requested DCLOCK ordinal in the complete graph list; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    if (!read_target_u32(obj, &vptr) ||
        vptr != isis + EXP3_ISIS_RVA_GENERATOR_VTABLE ||
        !read_target_u32(obj + 0x3cu, &type_id) || type_id != EXP3_GENERATOR_TYPE_DCLOCK ||
        !read_target_u32(obj + 0x28u, &flags_before) ||
        !read_target_u32(obj + 0x1b4u, &valid_before) ||
        !read_target_u32(obj + 0x1b8u, &state_before) ||
        !read_target_u32(obj + 0x18cu, &slot0_before) ||
        !read_target_u32(obj + 0x198u, &slot1_before) ||
        !read_target_cstr(obj + 0xc4u, old_text, sizeof(old_text))) {
        set_note(req, "DCLOCK stimulus update: DCLOCK object guard unreadable; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    if (valid_before > 1u || strlen(old_text) < prefix_len + 3u ||
        strncmp(old_text, prefix, prefix_len) != 0) {
        set_note(req, "DCLOCK stimulus update: existing stimulus text does not have the expected {CLOCK=...} script form; nothing written");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    req->gs_object = obj;
    req->gs_flags_before = flags_before;
    req->gs_valid_before = valid_before;
    req->gs_state_before = state_before;
    req->gs_len = (uint32_t)len;
    copy_text(req->gs_text_before, sizeof(req->gs_text_before), old_text);
    if (strcmp(old_text, new_text) == 0) {
        copy_text(req->gs_text_after, sizeof(req->gs_text_after), old_text);
        req->gs_flags_after = flags_before;
        req->gs_valid_after = valid_before;
        req->gs_state_after = state_before;
        req->gs_guard_ok = 1u;
        set_note(req, "DCLOCK stimulus text already equals the requested text; nothing written");
        req->status = EXP3_STATUS_OK;
        return 1;
    }
    if (!WriteProcessMemory(GetCurrentProcess(), (LPVOID)(uintptr_t)(obj + 0xc4u),
                            new_text, (SIZE_T)(len + 1u), &written) ||
        written != (SIZE_T)(len + 1u)) {
        set_note(req, "DCLOCK stimulus update: text write failed; stop, do not retry blindly");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    req->gs_called = 1u;
    if (!read_target_cstr(obj + 0xc4u, after, sizeof(after)) ||
        !read_target_u32(obj + 0x28u, &flags_after) ||
        !read_target_u32(obj + 0x1b4u, &valid_after) ||
        !read_target_u32(obj + 0x1b8u, &state_after) ||
        !read_target_u32(obj + 0x18cu, &slot0_after) ||
        !read_target_u32(obj + 0x198u, &slot1_after)) {
        set_note(req, "DCLOCK stimulus update: readback failed after the write; stop, do not retry blindly");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    req->gs_flags_after = flags_after;
    req->gs_valid_after = valid_after;
    req->gs_state_after = state_after;
    copy_text(req->gs_text_after, sizeof(req->gs_text_after), after);
    if (strcmp(after, new_text) != 0 || flags_after != flags_before ||
        valid_after != valid_before || state_after != state_before ||
        slot0_after != slot0_before || slot1_after != slot1_before) {
        set_note(req, "DCLOCK stimulus update: readback differs from the requested text or adjacent object fields changed; stop");
        req->status = EXP3_STATUS_GI_SET_MISMATCH;
        return 0;
    }
    req->gs_guard_ok = 1u;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one direct write replaced the DCLOCK stimulus text and verified readback with unchanged flags/valid/state/pin slots; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

typedef void (__attribute__((thiscall)) *EXP3_DLIST_REMOVE_FN)(void *list, uint32_t node);

/*
 * v86: resolve LXLCORE's DLIST_BASE::remove(DLINK_BASE*) export and verify
 * its module offset and prologue before any unlink.  The simple overload
 * unlinks one embedded node (object+0x10) from list header {first,last}.
 */
static int lxlcore_remove_fn(EXP3_DLIST_REMOVE_FN *out) {
    HMODULE module = GetModuleHandleA("LXLCORE.dll");
    FARPROC proc = 0;
    uint32_t word = 0;
    if (module == 0 || out == 0) { return 0; }
    proc = GetProcAddress(module, "?remove@DLIST_BASE@@QAEXPAVDLINK_BASE@@@Z");
    if (proc == 0) { return 0; }
    if ((uint32_t)(uintptr_t)proc != (uint32_t)(uintptr_t)module + 0x20870u) { return 0; }
    if (!read_target_u32((uint32_t)(uintptr_t)proc, &word) || word != 0x0424548bu) { return 0; }
    *out = (EXP3_DLIST_REMOVE_FN)(uintptr_t)proc;
    return 1;
}

static int gr_walk_object_list(
    EXP3_CTL_REQUEST *req, uint32_t target, uint32_t *count_out,
    int *found_out, uint32_t *vtable_out) {
    uint32_t node = 0, next = 0, vptr = 0, count = 0;
    int found = 0;
    uint32_t found_vptr = 0;
    if (!read_target_u32(req->object_list_head, &node)) { return 0; }
    while (node != 0u) {
        if (count >= EXP3_OBJECT_WALK_LIMIT || node < 0x10010u || (node & 3u) != 0u ||
            node == req->object_list_head || !read_target_u32(node, &next) ||
            !read_target_u32(node - 0x10u, &vptr)) {
            return 0;
        }
        ++count;
        if (target != 0u && node - 0x10u == target) {
            found = 1;
            found_vptr = vptr;
        }
        node = next;
    }
    *count_out = count;
    *found_out = found;
    *vtable_out = found_vptr;
    return 1;
}

static int gr_is_pin_object_vtable(EXP3_CTL_REQUEST *req, uint32_t vptr) {
    uint32_t isis = req->isis_module;
    return vptr == isis + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
           vptr == isis + EXP3_ISIS_RVA_ACTIVE_VTABLE ||
           vptr == isis + EXP3_ISIS_RVA_TERMINAL_VTABLE ||
           vptr == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE;
}

/*
 * v86: remove one unwired object from the main object list, or one direct
 * pin-to-pin WIRE from the wire list.
 *  - kind 0 (object): COMPONENT/ACTIVE/TERMINAL/unwired DCLOCK only; refuses
 *    DOT, unknown classes and any object still named as a wire owner.
 *    COMPONENT/ACTIVE additionally require every native pin link == 0.
 *  - kind 1 (wire): refuses any end whose owner is a DOT junction or unknown
 *    class; verifies both endpoint link fields point to this WIRE, clears
 *    them to 0, then unlinks the WIRE node.
 * Uses the installed LXLCORE DLIST remove; no object memory is freed or
 * overwritten (other than the two cleared pin-slot link words for a wire).
 */
static int g_remove_once(EXP3_CTL_REQUEST *req) {
    EXP3_DLIST_REMOVE_FN remove_fn = 0;
    uint32_t isis = 0, kind = 0, target = 0, vptr = 0, type_id = 0;
    uint32_t obj_count_before = 0, obj_count_after = 0, obj_vtable = 0;
    int obj_found = 0, obj_after_found = 0;
    uint32_t obj_after_count = 0, obj_after_vtable = 0;
    uint32_t wires[EXP3_G_MAX_WIRES];
    uint32_t wire_count_before = 0, wire_first = 0, wire_last = 0;
    uint32_t wire_count_after = 0, wire_after_first = 0, wire_after_last = 0;
    uint32_t target_index = 0xffffffffu, i = 0;
    uint32_t header = 0, wire_header = 0, link_cleared = 0;

    req->gr_requested = 1u;
    kind = req->gr_in_kind;
    target = req->gr_in_target;
    req->gr_kind = kind;
    req->gr_target = target;
    if (!inspect_placement_state(req)) {
        if (req->checks == (EXP3_INSPECT_EXPECTED_CHECKS & ~EXP3_INSPECT_PENDING_EMPTY)) {
            req->status = EXP3_STATUS_OK;
        } else {
            set_note(req, "remove: active schematic identification failed; nothing removed");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
    }
    isis = req->isis_module;
    if (target == 0u || (kind != 0u && kind != 1u)) {
        set_note(req, "remove requires a settled schematic, kind 0/1 and a nonzero native target; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    if (kind == 0u && req->pending_component == target) {
        set_note(req, "remove: target is the current pending autodraw object; save and reopen (or settle) before removing it; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    if (!lxlcore_remove_fn(&remove_fn)) {
        set_note(req, "remove: LXLCORE DLIST_BASE::remove export/module offset/prologue differs; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    if (!gr_walk_object_list(req, target, &obj_count_before, &obj_found, &obj_vtable) ||
        !collect_wire_list(req, wires, EXP3_G_MAX_WIRES, &wire_count_before, &wire_first, &wire_last)) {
        set_note(req, "remove: schematic object or wire list unreadable; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    req->gr_object_count_before = obj_count_before;
    req->gr_wire_count_before = wire_count_before;

    if (kind == 0u) {
        uint32_t node = 0;
        if (!obj_found) {
            set_note(req, "remove: target object is not present in the main object list; nothing removed");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
        if (obj_vtable == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            if (!read_target_u32(target + 0x3cu, &type_id) ||
                type_id != EXP3_GENERATOR_TYPE_DCLOCK) {
                set_note(req, "remove: generator target is not the verified DCLOCK type; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            if (!read_target_u32(target + 0x18cu, &link_cleared) ||
                !read_target_u32(target + 0x198u, &type_id) ||
                link_cleared != 0u || type_id != 0u) {
                set_note(req, "remove: DCLOCK target is not unwired (pin slots not both zero); nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
        } else if (!gr_is_pin_object_vtable(req, obj_vtable) ||
                   obj_vtable == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE) {
            set_note(req, "remove: object class is not COMPONENT/ACTIVE/TERMINAL/DCLOCK (DOT and unknown classes are refused); nothing removed");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
        for (i = 0; i < wire_count_before; ++i) {
            uint32_t o1 = 0, o2 = 0;
            if (!read_target_u32(wires[i] + EXP3_WIRE_OWNER1_OFFSET, &o1) ||
                !read_target_u32(wires[i] + EXP3_WIRE_OWNER2_OFFSET, &o2)) {
                set_note(req, "remove: wire owner unreadable; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            if (o1 == target || o2 == target) {
                set_note(req, "remove: target object still owns or receives a native WIRE; remove the wire first; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
        }
        if (obj_vtable == isis + EXP3_ISIS_RVA_COMPONENT_VTABLE ||
            obj_vtable == isis + EXP3_ISIS_RVA_ACTIVE_VTABLE) {
            uint32_t ci = 0, ki = 0;
            int matched = 0;
            if (!g_read_all(req)) {
                set_note(req, "remove: component pin-link readback failed; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            for (ci = 0; ci < req->g_count; ++ci) {
                if (req->g_object[ci] != target) { continue; }
                matched = 1;
                for (ki = 0; ki < req->g_pin_count[ci]; ++ki) {
                    if (req->g_pin_link[ci][ki] != 0u) {
                        set_note(req, "remove: component has a nonzero native pin link; nothing removed");
                        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                        return 0;
                    }
                }
            }
            if (!matched) {
                set_note(req, "remove: component target not found in the full native component read; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
        }
        header = req->object_list_head;
        node = target + 0x10u;
        req->gr_called = 1u;
        remove_fn((void *)(uintptr_t)header, node);
        if (!gr_walk_object_list(req, target, &obj_count_after, &obj_after_found, &obj_after_vtable) ||
            !collect_wire_list(req, wires, EXP3_G_MAX_WIRES, &wire_count_after, &wire_after_first, &wire_after_last)) {
            set_note(req, "remove: list readback failed after DLIST remove; stop, do not retry blindly");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
        req->gr_object_count_after = obj_count_after;
        req->gr_wire_count_after = wire_count_after;
        req->gr_still_listed = obj_after_found ? 1u : 0u;
        if (obj_after_found || obj_count_after + 1u != obj_count_before ||
            wire_count_after != wire_count_before) {
            set_note(req, "remove: object is still listed or counts changed unexpectedly after DLIST remove; stop");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
        req->gr_guard_ok = 1u;
        (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
            set_note(req, "one LXLCORE DLIST_BASE::remove unlinked the unwired object; object count -1, wire count unchanged; not saved");
        req->status = EXP3_STATUS_OK;
        return 1;
    }

    /* kind == 1: direct WIRE removal. */
    for (i = 0; i < wire_count_before; ++i) {
        if (wires[i] == target) { target_index = i; }
    }
    if (target_index == 0xffffffffu) {
        set_note(req, "remove: target wire is not present in the native wire list; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    if (!read_target_u32(target, &vptr) || vptr != isis + EXP3_ISIS_RVA_WIRE_VTABLE) {
        set_note(req, "remove: target is not a verified native WIRE object; nothing removed");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    {
        uint32_t owners[2] = {0, 0}, refs[2] = {0, 0};
        uint32_t off_owner[2] = {EXP3_WIRE_OWNER1_OFFSET, EXP3_WIRE_OWNER2_OFFSET};
        uint32_t off_ref[2] = {EXP3_WIRE_REF1_OFFSET, EXP3_WIRE_REF2_OFFSET};
        uint32_t e = 0;
        for (e = 0; e < 2u; ++e) {
            uint32_t ovptr = 0, link_value = 0;
            if (!read_target_u32(target + off_owner[e], &owners[e]) ||
                !read_target_u32(target + off_ref[e], &refs[e])) {
                set_note(req, "remove: wire endpoint fields unreadable; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            if (owners[e] == 0u) {
                if (refs[e] != 0u) {
                    set_note(req, "remove: free wire end has an unexpected link address; nothing removed");
                    req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                    return 0;
                }
                continue;
            }
            if (refs[e] == 0u ||
                !read_target_u32(owners[e], &ovptr) ||
                !gr_is_pin_object_vtable(req, ovptr)) {
                set_note(req, "remove: wire endpoint owner is a DOT junction or unknown class; only direct pin-to-pin wires can be removed; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            if (ovptr == isis + EXP3_ISIS_RVA_GENERATOR_VTABLE &&
                (!read_target_u32(owners[e] + 0x3cu, &type_id) ||
                 type_id != EXP3_GENERATOR_TYPE_DCLOCK)) {
                set_note(req, "remove: wire endpoint generator is not the verified DCLOCK type; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            if (!read_target_u32(refs[e], &link_value) || link_value != target) {
                set_note(req, "remove: endpoint link field does not point to this WIRE; nothing removed");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
        }
        req->gr_called = 1u;
        for (e = 0; e < 2u; ++e) {
            uint32_t zero = 0, after_link = 1;
            SIZE_T written = 0;
            if (refs[e] == 0u) { continue; }
            if (!WriteProcessMemory(GetCurrentProcess(), (LPVOID)(uintptr_t)refs[e],
                                    &zero, sizeof(zero), &written) ||
                written != sizeof(zero) ||
                !read_target_u32(refs[e], &after_link) || after_link != 0u) {
                set_note(req, "remove: wire endpoint link could not be cleared; stop, do not retry blindly");
                req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
                return 0;
            }
            ++link_cleared;
        }
    }
    req->gr_links_cleared = link_cleared;
    if (!read_target_u32(isis + EXP3_ISIS_WIRE_LIST_GLOBAL, &wire_header) || wire_header == 0u) {
        set_note(req, "remove: wire list header unreadable after clearing links; stop, do not retry blindly");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    remove_fn((void *)(uintptr_t)wire_header, target + 0x10u);
    if (!collect_wire_list(req, wires, EXP3_G_MAX_WIRES, &wire_count_after, &wire_after_first, &wire_after_last)) {
        set_note(req, "remove: wire list readback failed after DLIST remove; stop, do not retry blindly");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    req->gr_wire_count_after = wire_count_after;
    for (i = 0; i < wire_count_after; ++i) {
        if (wires[i] == target) {
            set_note(req, "remove: wire is still listed after DLIST remove; stop");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
    }
    {
        int dummy_found = 0;
        uint32_t dummy_vptr = 0;
        if (!gr_walk_object_list(req, target, &obj_after_count, &dummy_found, &dummy_vptr)) {
            set_note(req, "remove: object list unreadable after wire removal; stop");
            req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
            return 0;
        }
    }
    if (wire_count_after + 1u != wire_count_before || obj_after_count != obj_count_before) {
        set_note(req, "remove: wire list count did not drop by exactly one or object count changed; stop");
        req->status = EXP3_STATUS_G_REMOVE_MISMATCH;
        return 0;
    }
    req->gr_object_count_after = obj_after_count;
    req->gr_still_listed = 0u;
    req->gr_guard_ok = 1u;
    (void)InvalidateRect((HWND)(uintptr_t)req->hwnd, (const RECT *)0, TRUE);
    set_note(req, "one direct pin-to-pin WIRE: both endpoint links cleared, LXLCORE DLIST remove unlinked it; wire count -1, object count unchanged; not saved");
    req->status = EXP3_STATUS_OK;
    return 1;
}

static void execute_request(EXP3_CTL_REQUEST *req) {
    req->api_thread_tid = (uint32_t)GetCurrentThreadId();
    if (req->api_thread_tid != req->gui_tid) {
        req->last_error = GetLastError();
        set_note(req, "request did not execute on the recorded GUI thread");
        req->status = EXP3_STATUS_WRONG_THREAD;
        return;
    }
    if (req->command == EXP3_CMD_STATE) {
        read_project(req);
    } else if (req->command == EXP3_CMD_CREATE_SCHEMATIC) {
        create_blank_schematic(req);
    } else if (req->command == EXP3_CMD_INSPECT_PLACEMENT) {
        inspect_placement_state(req);
    } else if (req->command == EXP3_CMD_CREATE_ONE) {
        create_one_and_maybe_save(req);
    } else if (req->command == EXP3_CMD_HIDE_VALUE) {
        hide_value_visibility(req);
    } else if (req->command == EXP3_CMD_SAVE_COPY) {
        save_copy_to_new_path(req);
    } else if (req->command == EXP3_CMD_MAP_ONE) {
        map_one_component_translate(req);
    } else if (req->command == EXP3_CMD_CREATE_R2) {
        create_r2_once(req);
    } else if (req->command == EXP3_CMD_HIDE_R2_VALUE) {
        hide_r2_value(req);
    } else if (req->command == EXP3_CMD_SAVE_TWO_COPY) {
        save_two_copy_to_new_path(req);
    } else if (req->command == EXP3_CMD_READ_RES_PINS) {
        read_res_pins(req);
    } else if (req->command == EXP3_CMD_DRAW_WIRE_ONCE) {
        draw_wire_once(req);
    } else if (req->command == EXP3_CMD_CREATE_TARGET_ONCE) {
        create_one_and_maybe_save(req);
    } else if (req->command == EXP3_CMD_INSPECT_TARGET) {
        inspect_target_once(req);
    } else if (req->command == EXP3_CMD_READ_TARGET_PINS) {
        read_target_pins(req);
    } else if (req->command == EXP3_CMD_HIDE_TARGET_VALUE) {
        hide_target_value_once(req);
    } else if (req->command == EXP3_CMD_SAVE_TARGET_COPY) {
        save_target_refonly_copy(req);
    } else if (req->command == EXP3_CMD_MULTI_INSPECT) {
        mg_inspect(req);
    } else if (req->command == EXP3_CMD_ADD_NEXT_GATE_AUTO_ONCE) {
        mg_add_next_gate_auto_once(req);
    } else if (req->command == EXP3_CMD_HIDE_NEW_GATE_VALUE) {
        mg_hide_new_gate_value_once(req);
    } else if (req->command == EXP3_CMD_SAVE_TWO_GATES_COPY) {
        mg_save_two_gates_copy(req);
    } else if (req->command == EXP3_CMD_MOVE_SECOND_GATE_ONCE) {
        mg_move_second_gate_translate(req);
    } else if (req->command == EXP3_CMD_MOVE_SINGLE_GATE_ONCE) {
        mg_move_single_gate_translate(req);
    } else if (req->command == EXP3_CMD_ADD_NEXT_GATE_INITIAL_XY_ONCE) {
        mg_add_next_gate_initial_xy_once(req);
    } else if (req->command == EXP3_CMD_ADD_LAYOUT_GATE_INITIAL_ONCE) {
        mg_add_layout_gate_initial_once(req);
    } else if (req->command == EXP3_CMD_HIDE_SOLE_VISIBLE_VALUE_ONCE) {
        mg_hide_sole_visible_value_once(req);
    } else if (req->command == EXP3_CMD_INSPECT_LAYOUT_READONLY) {
        mg_inspect_layout_readonly(req);
    } else if (req->command == EXP3_CMD_SAVE_LAYOUT_COPY) {
        mg_save_layout_copy(req);
    } else if (req->command == EXP3_CMD_ADD_RES_INITIAL_ONCE) {
        rg_add_res_initial_once(req);
    } else if (req->command == EXP3_CMD_HIDE_NEW_RES_VALUE_ONCE) {
        rg_hide_new_res_value_once(req);
    } else if (req->command == EXP3_CMD_INSPECT_RES_LAYOUT_READONLY) {
        rg_inspect_res_layout_readonly(req);
    } else if (req->command == EXP3_CMD_SAVE_RES_LAYOUT_COPY) {
        rg_save_res_layout_copy(req);
    } else if (req->command == EXP3_CMD_DRAW_FIRST_GATE_WIRE_ONCE) {
        rg_draw_first_gate_wire_once(req);
    } else if (req->command == EXP3_CMD_INSPECT_FIRST_WIRE_READONLY) {
        rg_inspect_first_wire_readonly(req);
    } else if (req->command == EXP3_CMD_SAVE_FIRST_WIRE_COPY) {
        rg_save_first_wire_copy(req);
    } else if (req->command == EXP3_CMD_G_INSPECT) {
        g_inspect_readonly(req);
    } else if (req->command == EXP3_CMD_G_CREATE_ONE) {
        g_create_one(req);
    } else if (req->command == EXP3_CMD_G_HIDE_LABEL_ONCE) {
        g_hide_label_once(req);
    } else if (req->command == EXP3_CMD_G_DRAW_ONCE) {
        g_draw_once(req);
    } else if (req->command == EXP3_CMD_G_SAVE_COPY) {
        g_save_copy(req);
    } else if (req->command == EXP3_CMD_T_CREATE_ONCE) {
        t_create_ground_once(req);
    } else if (req->command == EXP3_CMD_T_INSPECT_READONLY) {
        t_inspect_readonly(req);
    } else if (req->command == EXP3_CMD_T_GEOMETRY_READONLY) {
        t_geometry_readonly(req);
    } else if (req->command == EXP3_CMD_T_CREATE_TYPED_ONCE) {
        tt_create_typed_once(req);
    } else if (req->command == EXP3_CMD_T_INVENTORY_READONLY) {
        tt_inventory_readonly(req);
    } else if (req->command == EXP3_CMD_G_ORIENT_ONCE) {
        g_orient_once(req);
    } else if (req->command == EXP3_CMD_G_TRANSLATE_ONCE) {
        g_translate_once(req);
    } else if (req->command == EXP3_CMD_G_SET_READOUT_ONCE) {
        g_set_readout_once(req);
    } else if (req->command == EXP3_CMD_G_SET_REF_TEXT_ONCE) {
        g_set_ref_text_once(req);
    } else if (req->command == EXP3_CMD_G_SET_PROP_ONCE) {
        g_set_readout_once(req);
    } else if (req->command == EXP3_CMD_G_ADD_DEVICE_PREFIX_ONCE) {
        g_add_device_prefix_once(req);
    } else if (req->command == EXP3_CMD_GG_CREATE_DCLOCK_ONCE) {
        gg_create_dclock_once(req);
    } else if (req->command == EXP3_CMD_GG_SAVE_COPY) {
        gg_save_copy(req);
    } else if (req->command == EXP3_CMD_GG_ASSIGN_NAME_ONCE) {
        gg_assign_dclock_name_once(req);
    } else if (req->command == EXP3_CMD_GP_PROPERTY_TOOL_ONCE) {
        gp_property_tool_once(req);
    } else if (req->command == EXP3_CMD_GI_INSPECT_DCLOCK_READONLY) {
        gi_inspect_dclock_readonly(req);
    } else if (req->command == EXP3_CMD_GI_SET_DCLOCK_TEXT_ONCE) {
        gi_set_dclock_text_once(req);
    } else if (req->command == EXP3_CMD_G_REMOVE_ONCE) {
        g_remove_once(req);
    } else {
        set_note(req, "unknown command");
        req->status = EXP3_STATUS_UNKNOWN_COMMAND;
    }
}

static LRESULT CALLBACK exp3_control_wndproc(
    HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam) {
    EXP3_CTL_REQUEST *req = g_request;
    WNDPROC old_proc = g_old_wndproc;

    if (message == g_control_msg && req != 0 && old_proc != 0) {
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)old_proc);
        InterlockedExchange(&g_was_restored, 1);
        execute_request(req);
        SetEvent(g_done_event);
        return 0;
    }
    return CallWindowProcW(old_proc, hwnd, message, wparam, lparam);
}

typedef struct _EXP3_FIND_WINDOW_CONTEXT {
    DWORD pid;
    HWND best;
    unsigned long long best_area;
    uint32_t gui_tid;
    char *title;
    size_t title_cap;
} EXP3_FIND_WINDOW_CONTEXT;

static BOOL CALLBACK exp3_find_window_callback(HWND cursor, LPARAM parameter) {
    EXP3_FIND_WINDOW_CONTEXT *context = (EXP3_FIND_WINDOW_CONTEXT *)parameter;
    DWORD owner_pid = 0;
    DWORD tid = GetWindowThreadProcessId(cursor, &owner_pid);
    RECT rect;
    unsigned long long area;
    wchar_t wide_title[512];

    if (owner_pid != context->pid || tid == 0 || !IsWindowVisible(cursor)) {
        return TRUE;
    }
    if (GetWindowTextW(cursor, wide_title, 512) == 0) {
        return TRUE;
    }
    if (!GetWindowRect(cursor, &rect) || rect.right <= rect.left || rect.bottom <= rect.top) {
        return TRUE;
    }
    area = (unsigned long long)(rect.right - rect.left) *
           (unsigned long long)(rect.bottom - rect.top);
    if (area > context->best_area) {
        context->best_area = area;
        context->best = cursor;
        context->gui_tid = (uint32_t)tid;
        if (context->title != 0) {
            WideCharToMultiByte(CP_ACP, 0, wide_title, -1, context->title,
                                (int)context->title_cap, 0, 0);
        }
    }
    return TRUE;
}

static HWND find_main_window(DWORD pid, uint32_t *gui_tid_out, char *title, size_t title_cap) {
    EXP3_FIND_WINDOW_CONTEXT context;
    context.pid = pid;
    context.best = 0;
    context.best_area = 0;
    context.gui_tid = 0;
    context.title = title;
    context.title_cap = title_cap;
    EnumWindows(exp3_find_window_callback, (LPARAM)&context);
    *gui_tid_out = context.gui_tid;
    return context.best;
}

__declspec(dllexport) DWORD WINAPI Exp3NativeRun(LPVOID parameter) {
    EXP3_CTL_REQUEST *req = (EXP3_CTL_REQUEST *)parameter;
    DWORD process_id = GetCurrentProcessId();
    DWORD wait_result;

    if (InterlockedCompareExchange(&g_busy, 1, 0) != 0) {
        if (req != 0 && !IsBadWritePtr(req, sizeof(*req))) {
            req->status = EXP3_STATUS_BUSY;
        }
        return EXP3_STATUS_BUSY;
    }
    if (req == 0 || req->abi != EXP3_CTL_ABI || req->timeout_ms < 1000 ||
        req->timeout_ms > 120000 || IsBadWritePtr(req, sizeof(*req))) {
        if (req != 0 && !IsBadWritePtr(req, sizeof(*req))) {
            req->status = EXP3_STATUS_UNKNOWN_COMMAND;
        }
        InterlockedExchange(&g_busy, 0);
        return EXP3_STATUS_UNKNOWN_COMMAND;
    }
    req->worker_tid = (uint32_t)GetCurrentThreadId();
    req->status = EXP3_STATUS_OK;
    g_request = req;
    g_target_hwnd = find_main_window(process_id, &req->gui_tid, req->title, sizeof(req->title));
    if (g_target_hwnd == 0) {
        set_note(req, "no visible titled top-level window for this PID");
        req->status = EXP3_STATUS_NO_WINDOW;
        goto done;
    }
    req->hwnd = (uint32_t)(uintptr_t)g_target_hwnd;
    if ((int)GetCurrentProcessId() != (int)process_id) {
        req->status = EXP3_STATUS_NOT_PDS;
        goto done;
    }
    g_control_msg = RegisterWindowMessageW(L"EXP3_NATIVE_CONTROL_MESSAGE");
    g_done_event = CreateEventW(0, TRUE, FALSE, 0);
    if (g_control_msg == 0 || g_done_event == 0) {
        req->last_error = GetLastError();
        set_note(req, "RegisterWindowMessage or CreateEvent failed");
        req->status = EXP3_STATUS_SUBCLASS_FAILED;
        goto done;
    }

    InterlockedExchange(&g_was_restored, 0);
    SetLastError(0);
    g_old_wndproc = (WNDPROC)SetWindowLongPtrW(g_target_hwnd, GWLP_WNDPROC,
                                               (LONG_PTR)exp3_control_wndproc);
    if (g_old_wndproc == 0 && GetLastError() != 0) {
        req->last_error = GetLastError();
        set_note(req, "SetWindowLongPtrW(GWLP_WNDPROC) failed");
        req->status = EXP3_STATUS_SUBCLASS_FAILED;
        goto done;
    }
    if (!PostMessageW(g_target_hwnd, g_control_msg, 0, 0)) {
        req->last_error = GetLastError();
        SetWindowLongPtrW(g_target_hwnd, GWLP_WNDPROC, (LONG_PTR)g_old_wndproc);
        set_note(req, "PostMessageW(control) failed");
        req->status = EXP3_STATUS_SUBCLASS_FAILED;
        goto done;
    }
    wait_result = WaitForSingleObject(g_done_event, req->timeout_ms);
    if (wait_result != WAIT_OBJECT_0) {
        if (g_was_restored) {
            /*
             * The GUI callback has already started using the request memory.
             * Do not return (and let the host free that memory) underneath it.
             * The outer host timeout is the final safety net if this hangs.
             */
            WaitForSingleObject(g_done_event, INFINITE);
        } else {
            SetWindowLongPtrW(g_target_hwnd, GWLP_WNDPROC, (LONG_PTR)g_old_wndproc);
            set_note(req, "timed out before the GUI-thread callback started");
            req->status = EXP3_STATUS_TIMEOUT;
            goto done;
        }
    }

done:
    if (g_done_event != 0) {
        CloseHandle(g_done_event);
        g_done_event = 0;
    }
    g_old_wndproc = 0;
    g_target_hwnd = 0;
    g_request = 0;
    InterlockedExchange(&g_busy, 0);
    return req->status;
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
