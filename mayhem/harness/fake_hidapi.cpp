// See fake_hidapi.h. Implements every hidapi symbol HeadsetControl links against.
#include "fake_hidapi.h"

#include <hidapi.h>

#include <cstdlib>
#include <cstring>
#include <cwchar>

struct hid_device_ {
    int dummy;
};

namespace {
const uint8_t* g_data = nullptr;
size_t g_size = 0;
size_t g_pos = 0;
uint16_t g_vid = 0, g_pid = 0, g_upage = 0, g_usage = 0;
int g_iface = 0;
wchar_t g_product[256];
wchar_t g_manufacturer[] = L"FuzzVendor";
char g_path[] = "fuzz-hid-path";
hid_device_ g_dev;

size_t take_reply(unsigned char* buf, size_t cap)
{
    if (g_pos >= g_size)
        return 0;
    size_t len = g_data[g_pos++];
    size_t avail = g_size - g_pos;
    if (len > avail)
        len = avail;
    size_t n = len < cap ? len : cap;
    if (n)
        memcpy(buf, g_data + g_pos, n);
    g_pos += len;
    return n;
}

void fill_wstr(wchar_t* out, size_t maxlen)
{
    if (!out || maxlen == 0)
        return;
    unsigned char tmp[255];
    size_t n = take_reply(tmp, sizeof(tmp));
    if (n >= maxlen)
        n = maxlen - 1;
    for (size_t i = 0; i < n; i++)
        out[i] = (wchar_t)tmp[i];
    out[n] = 0;
}
} // namespace

namespace fakehid {
bool begin(const uint8_t* data, size_t size, const uint16_t* pinned, size_t n_pinned)
{
    if (size < 9)
        return false;
    g_data = data;
    g_size = size;
    g_vid = (uint16_t)(data[0] | (data[1] << 8));
    if (n_pinned)
        g_vid = pinned[g_vid % n_pinned];
    g_pid = (uint16_t)(data[2] | (data[3] << 8));
    g_iface = data[4];
    g_upage = (uint16_t)(data[5] | (data[6] << 8));
    g_usage = (uint16_t)(data[7] | (data[8] << 8));
    g_pos = 9;
    fill_wstr(g_product, 256);
    return true;
}
uint8_t take_byte() { return g_pos < g_size ? g_data[g_pos++] : 0; }
size_t remaining() { return g_size - g_pos; }
const uint8_t* take_bytes(size_t n, size_t* got)
{
    const uint8_t* p = g_data + g_pos;
    size_t avail = g_size - g_pos;
    *got = n < avail ? n : avail;
    g_pos += *got;
    return p;
}
} // namespace fakehid

extern "C" {
int HID_API_EXPORT hid_init(void) { return 0; }
int HID_API_EXPORT hid_exit(void) { return 0; }

struct hid_device_info* HID_API_EXPORT hid_enumerate(unsigned short vendor_id, unsigned short product_id)
{
    if ((vendor_id && vendor_id != g_vid) || (product_id && product_id != g_pid))
        return nullptr;
    auto* info = (struct hid_device_info*)calloc(1, sizeof(struct hid_device_info));
    info->path = strdup(g_path);
    info->vendor_id = g_vid;
    info->product_id = g_pid;
    info->serial_number = wcsdup(L"0001");
    info->manufacturer_string = wcsdup(g_manufacturer);
    info->product_string = wcsdup(g_product);
    info->usage_page = g_upage;
    info->usage = g_usage;
    info->interface_number = g_iface;
    return info;
}

void HID_API_EXPORT hid_free_enumeration(struct hid_device_info* devs)
{
    while (devs) {
        auto* next = devs->next;
        free(devs->path);
        free(devs->serial_number);
        free(devs->manufacturer_string);
        free(devs->product_string);
        free(devs);
        devs = next;
    }
}

hid_device* HID_API_EXPORT hid_open(unsigned short, unsigned short, const wchar_t*) { return &g_dev; }
hid_device* HID_API_EXPORT hid_open_path(const char* path)
{
    return (path && strcmp(path, g_path) == 0) ? &g_dev : nullptr;
}
void HID_API_EXPORT hid_close(hid_device*) { }

int HID_API_EXPORT hid_write(hid_device*, const unsigned char*, size_t length) { return (int)length; }
int HID_API_EXPORT hid_send_feature_report(hid_device*, const unsigned char*, size_t length) { return (int)length; }
int HID_API_EXPORT hid_read_timeout(hid_device*, unsigned char* data, size_t length, int)
{
    return (int)take_reply(data, length);
}
int HID_API_EXPORT hid_read(hid_device* d, unsigned char* data, size_t length) { return hid_read_timeout(d, data, length, 0); }
int HID_API_EXPORT hid_get_feature_report(hid_device*, unsigned char* data, size_t length)
{
    // hidapi contract: data[0] is the report id on entry and the reply keeps it in data[0].
    if (length == 0)
        return -1;
    size_t n = take_reply(data + 1, length - 1);
    return n ? (int)(n + 1) : -1;
}
int HID_API_EXPORT hid_get_input_report(hid_device*, unsigned char* data, size_t length)
{
    if (length == 0)
        return -1;
    size_t n = take_reply(data + 1, length - 1);
    return n ? (int)(n + 1) : -1;
}
int HID_API_EXPORT hid_set_nonblocking(hid_device*, int) { return 0; }
int HID_API_EXPORT hid_get_manufacturer_string(hid_device*, wchar_t* s, size_t maxlen)
{
    fill_wstr(s, maxlen);
    return 0;
}
int HID_API_EXPORT hid_get_product_string(hid_device*, wchar_t* s, size_t maxlen)
{
    fill_wstr(s, maxlen);
    return 0;
}
int HID_API_EXPORT hid_get_serial_number_string(hid_device*, wchar_t* s, size_t maxlen)
{
    fill_wstr(s, maxlen);
    return 0;
}
const wchar_t* HID_API_EXPORT hid_error(hid_device*) { return L"fake hid error"; }
const char* HID_API_EXPORT hid_version_str(void) { return "0.14.0-fuzz"; }
}
