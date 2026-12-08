// Fuzz-input-backed stand-in for the hidapi C library (mocks the USB/HID environment, not project
// code). The headset is a device whose identity and every reply come from the fuzz input:
//   [vid:2 LE][pid:2 LE][interface:1][usage_page:2 LE][usage:2 LE][product string: len:1 + bytes]
//   then a stream of replies, each [len:1][len bytes], consumed by hid_read_timeout /
//   hid_get_feature_report / hid_get_input_report / hid_get_*_string in call order.
// When the stream runs out, reads return 0 (= hidapi "timeout") and never block.
#pragma once
#include <cstddef>
#include <cstdint>

namespace fakehid {
// Resets all fake-device state for one input. Returns false when the header is incomplete.
bool begin(const uint8_t* data, size_t size, const uint16_t* pinned_vids, size_t n_pinned);
// Takes one byte from the reply stream (0 when exhausted); for harness-side parameters.
uint8_t take_byte();
size_t remaining();
const uint8_t* take_bytes(size_t n, size_t* got);
}
