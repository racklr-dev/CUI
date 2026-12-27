/* The wire protocol between a CUI app and an out-of-process accessibility
 * adapter (tools/cui-atspi-adapter). Small and binary, on an AF_UNIX socket:
 * the app is the server, the adapter connects. Every frame the app writes one
 * SNAP frame; the adapter writes ACT frames back. All integers little-endian.
 *
 *   frame  : u32 magic 'C','U','I','1' | u8 type | u32 payload_len | payload
 *   types  : 1 SNAP (app -> adapter), 2 ACT (adapter -> app)
 *   SNAP   : u32 count, then count nodes:
 *            u64 id | u64 parent | u32 role | u8 state | 4 x f32 bounds
 *            u16 name_len | name | u16 value_len | value | u16 test_len | test_id
 *            (strings UTF-8, lengths in bytes, no NUL)
 *   ACT    : u64 id | u32 action | f64 value | u16 text_len | text
 *
 * The Rust adapter mirrors these offsets in tools/cui-atspi-adapter/src/main.rs. */
#ifndef CUI_A11Y_WIRE_H
#define CUI_A11Y_WIRE_H

#define CUI_A11Y_MAGIC 0x31495543u   /* 'C','U','I','1' read as little-endian */
#define CUI_A11Y_SNAP  1u
#define CUI_A11Y_ACT   2u

#endif
