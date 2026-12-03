#include "adhan_catalog.h"

#include <cstdio>
#include <cstring>

namespace nuros {
namespace {

#include "adhan_catalog.inc"

constexpr size_t kRegionCount = sizeof(kRegions) / sizeof(kRegions[0]);
constexpr size_t kRecordingCount = sizeof(kRecordings) / sizeof(kRecordings[0]);
static_assert(kRegionCount <= 255, "region index is stored in one byte");
static_assert(kRecordingCount <= 0xFFFF, "recording ranges use 16-bit indices");

bool asset_char(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

bool starts_with(const char *text, const char *prefix) { return std::strncmp(text, prefix, std::strlen(prefix)) == 0; }

}  // namespace

size_t adhan_region_count() { return kRegionCount; }

const AdhanRegion *adhan_region_at(size_t index) { return index < kRegionCount ? &kRegions[index] : nullptr; }

size_t adhan_recording_count() { return kRecordingCount; }

const AdhanRecording *adhan_recording_at(size_t index)
{
    return index < kRecordingCount ? &kRecordings[index] : nullptr;
}

const AdhanRecording *adhan_find(const char *file)
{
    if (!file || !file[0]) return nullptr;
    for (const AdhanRecording &recording : kRecordings) {
        if (std::strcmp(recording.file, file) == 0) return &recording;
    }
    return nullptr;
}

int adhan_index(const AdhanRecording *recording)
{
    // Equality only: ordering unrelated pointers is unspecified.
    for (size_t i = 0; recording && i < kRecordingCount; ++i) {
        if (&kRecordings[i] == recording) return int(i);
    }
    return -1;
}

bool adhan_is_fajr(const AdhanRecording &recording)
{
    constexpr char kWord[] = "fajr";
    constexpr size_t kLength = sizeof(kWord) - 1;
    for (const char *at = std::strstr(recording.file, kWord); at; at = std::strstr(at + 1, kWord)) {
        const bool starts = at == recording.file || at[-1] == '-';
        const bool ends = at[kLength] == '-' || at[kLength] == '.';
        if (starts && ends) return true;
    }
    return false;
}

bool adhan_selection_valid(const char *file, size_t capacity)
{
    size_t length = 0;
    while (length < capacity && file[length]) ++length;
    if (length == capacity) return false;
    if (length == 0) return true;
    if (length < 5 || std::strcmp(file + length - 4, ".mp3") != 0) return false;
    for (size_t i = 0; i + 4 < length; ++i) {
        if (!asset_char(file[i])) return false;
    }
    return true;
}

bool adhan_url(char *out, size_t size, const AdhanRecording &recording)
{
    const AdhanRegion *region = adhan_region_at(recording.region);
    if (!region) return false;
    const int n = snprintf(out, size, "%s%s/%s", kSourcePrefix, region->tag, recording.file);
    return n > 0 && size_t(n) < size;
}

bool adhan_card_path(char *out, size_t size, const AdhanRecording &recording, const char *suffix)
{
    constexpr char digits[] = "0123456789abcdef";
    char hex[2 * kAdhanDigestBytes + 1];
    for (size_t i = 0; i < kAdhanDigestBytes; ++i) {
        hex[2 * i] = digits[recording.sha256[i] >> 4];
        hex[2 * i + 1] = digits[recording.sha256[i] & 15];
    }
    hex[sizeof(hex) - 1] = 0;
    const int n = snprintf(out, size, "nuros/%s%s", hex, suffix);
    return n > 0 && size_t(n) < size;
}

void adhan_size_text(char *out, size_t size, uint32_t bytes)
{
    const uint64_t tenths = (uint64_t(bytes) * 10 + (1u << 19)) >> 20;
    snprintf(out, size, "%u.%u MiB", unsigned(tenths / 10), unsigned(tenths % 10));
}

bool adhan_mp3_signature(const uint8_t *data, size_t size)
{
    if (size >= 10 && data[0] == 'I' && data[1] == 'D' && data[2] == '3') {
        // ID3v2.2-2.4 with synchsafe size bytes.
        return data[3] >= 2 && data[3] <= 4 && data[4] != 0xFF &&
               ((data[6] | data[7] | data[8] | data[9]) & 0x80) == 0;
    }
    if (size < 4 || data[0] != 0xFF || (data[1] & 0xE0) != 0xE0) return false;
    const unsigned version = (data[1] >> 3) & 3;   // 1 is reserved
    const unsigned layer = (data[1] >> 1) & 3;     // 0 is reserved
    const unsigned bitrate = data[2] >> 4;         // 15 is invalid
    const unsigned rate = (data[2] >> 2) & 3;      // 3 is reserved
    return version != 1 && layer != 0 && bitrate != 15 && rate != 3;
}

bool adhan_redirect_allowed(const char *location)
{
    // The trailing slash pins the host: no port, user info or suffix domain.
    static const char *const kHosts[] = {
        "https://github.com/",
        "https://release-assets.githubusercontent.com/",
        "https://objects.githubusercontent.com/",
    };
    if (!location || std::strlen(location) >= 2048) return false;
    for (const char *host : kHosts) {
        if (starts_with(location, host)) {
            // Reject whitespace and control characters anywhere in the target.
            for (const char *p = location; *p; ++p) {
                if (static_cast<unsigned char>(*p) <= 0x20 || *p == 0x7F) return false;
            }
            return true;
        }
    }
    return false;
}

}  // namespace nuros
