// libFuzzer harness: HeadsetControl's public C API (lib/headsetcontrol_c.h) driving a headset whose
// HID replies come from the fuzz input (fake hidapi, mayhem/harness/fake_hidapi.cpp).
// hsc_discover() matches the fake device against the real device registry; then every read
// getter (battery, chatmix, sidetone status, mic status, volume, equalizer info/presets) parses
// replies from the input, and finally a sequence of setters picked by input bytes runs (their
// replies are parsed too). Build with -DHSC_FUZZ_PINNED_VIDS=0x1038,... to pin the vendor to one
// family so no bytes are spent on picking it.
//
// State kept across inputs: the device registry singleton (read-only after init) and the device
// timeout set once in LLVMFuzzerInitialize. Headsets and their connections are freed per input.
#include "fake_hidapi.h"

#include <headsetcontrol_c.h>

#include <cstddef>
#include <cstdint>

#ifdef HSC_FUZZ_PINNED_VIDS
static const uint16_t kPinned[] = { HSC_FUZZ_PINNED_VIDS };
static const size_t kNPinned = sizeof(kPinned) / sizeof(kPinned[0]);
#else
static const uint16_t* const kPinned = nullptr;
static const size_t kNPinned = 0;
#endif

static float small_float() { return (float)((int)fakehid::take_byte() - 128) / 4.0f; }

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    // Replies never block (the fake returns 0 = timeout when exhausted); keep poll loops short.
    hsc_set_device_timeout(10);
    // Warm up the one-time process state (device registry singleton, its function-local statics and
    // guards) with a header that matches no device, so that setup never runs inside a fuzz input.
    static const uint8_t kNoDevice[10] = { 0 };
    if (fakehid::begin(kNoDevice, sizeof(kNoDevice), nullptr, 0)) {
        hsc_headset_t* hs = nullptr;
        int n = hsc_discover(&hs);
        if (hs)
            hsc_free_headsets(hs, n > 0 ? n : 0);
    }
    (void)hsc_supported_device_count();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if (!fakehid::begin(data, size, kPinned, kNPinned))
        return -1;

    hsc_headset_t* headsets = nullptr;
    int count = hsc_discover(&headsets);
    if (count <= 0 || !headsets) {
        if (headsets)
            hsc_free_headsets(headsets, count > 0 ? count : 0);
        return 0;
    }
    hsc_headset_t h = headsets[0];

    (void)hsc_get_name(h);
    (void)hsc_get_product_name(h);
    (void)hsc_get_vendor_name(h);
    (void)hsc_get_capabilities(h);

    hsc_battery_t battery;
    (void)hsc_get_battery(h, &battery);
    hsc_chatmix_t chatmix;
    (void)hsc_get_chatmix(h, &chatmix);
    hsc_sidetone_status_t sidetone;
    (void)hsc_get_sidetone(h, &sidetone);
    hsc_mic_mute_status_t mute;
    (void)hsc_get_mic_mute_status(h, &mute);
    hsc_mic_attachment_status_t attach;
    (void)hsc_get_mic_attachment_status(h, &attach);
    hsc_headset_volume_t volume;
    (void)hsc_get_headset_volume(h, &volume);
    hsc_equalizer_info_t eq;
    bool have_eq = hsc_get_equalizer_info(h, &eq) == HSC_RESULT_OK;
    hsc_parametric_equalizer_info_t peq;
    (void)hsc_get_parametric_equalizer_info(h, &peq);
    int presets = hsc_get_equalizer_presets_count(h);
    for (int p = 0; p < presets && p < 8; p++) {
        (void)hsc_get_equalizer_preset_name(h, p);
        float bands[64];
        int n = hsc_get_equalizer_preset_band_count(h, p);
        if (n > 0 && n <= 64)
            (void)hsc_get_equalizer_preset_bands(h, p, bands, n);
    }

    // Setters, chosen by the input. At most 8 per input.
    for (int i = 0; i < 8 && fakehid::remaining() > 0; i++) {
        uint8_t op = fakehid::take_byte();
        uint8_t a = fakehid::take_byte();
        switch (op % 22) {
        case 0: { hsc_sidetone_t r; (void)hsc_set_sidetone(h, a, &r); break; }
        case 1: (void)hsc_set_volume_limiter(h, a & 1); break;
        case 2: { hsc_headset_volume_t r; (void)hsc_set_headset_volume(h, a, &r); break; }
        case 3: (void)hsc_set_equalizer_preset(h, a); break;
        case 4: {
            float bands[32];
            int n = have_eq && eq.bands_count > 0 && eq.bands_count <= 32 ? eq.bands_count : (a % 32) + 1;
            for (int b = 0; b < n; b++)
                bands[b] = small_float();
            (void)hsc_set_equalizer(h, bands, n);
            break;
        }
        case 5: {
            hsc_parametric_band_t bands[16];
            int n = (a % 16) + 1;
            for (int b = 0; b < n; b++) {
                bands[b].frequency = 20.0f + fakehid::take_byte() * 80.0f;
                bands[b].gain = small_float();
                bands[b].q_factor = 0.1f + fakehid::take_byte() / 16.0f;
                bands[b].type = (hsc_eq_filter_type_t)(fakehid::take_byte() % 6);
            }
            (void)hsc_set_parametric_equalizer(h, bands, n);
            break;
        }
        case 6: (void)hsc_set_mic_volume(h, a); break;
        case 7: (void)hsc_set_mic_mute_led_brightness(h, a); break;
        case 8: (void)hsc_set_noise_filter(h, a); break;
        case 9: (void)hsc_set_rotate_to_mute(h, a & 1); break;
        case 10: (void)hsc_set_lights(h, a & 1); break;
        case 11: (void)hsc_set_light_color(h, a, fakehid::take_byte(), fakehid::take_byte()); break;
        case 12: (void)hsc_set_voice_prompts(h, a & 1); break;
        case 13: (void)hsc_play_notification_sound(h, a); break;
        case 14: { hsc_inactive_time_t r; (void)hsc_set_inactive_time(h, a, &r); break; }
        case 15: (void)hsc_set_bluetooth_when_powered_on(h, a & 1); break;
        case 16: (void)hsc_set_bluetooth_call_volume(h, a); break;
        case 17: (void)hsc_set_anc(h, a); break;
        case 18: (void)hsc_set_anc_startup_mode(h, a); break;
        case 19: {
            hsc_anc_button_modes_t m { (a & 1) != 0, (a & 2) != 0, (a & 4) != 0 };
            (void)hsc_set_anc_button_modes(h, &m);
            break;
        }
        case 20: { hsc_battery_t b; (void)hsc_get_battery(h, &b); break; }
        case 21: { hsc_sidetone_status_t s; (void)hsc_get_sidetone(h, &s); break; }
        }
    }

    hsc_free_headsets(headsets, count);
    return 0;
}
