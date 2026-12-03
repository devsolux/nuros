#pragma once

// Embedded catalog of the Adhan recordings published as GitHub release
// assets, one release per region. Generated from docs/adhan/links.json by
// tools/generate_adhan_catalog.py; the firmware never parses the listing or
// calls the GitHub API. Independent of the SDK and covered by host tests.
//
// A selection is stored by file name, which is unique across regions. The
// card copy is named after the content digest, so identical audio listed
// under several titles is stored once. Source selection: docs/AUDIO.md

#include <cstddef>
#include <cstdint>

namespace nuros {

constexpr size_t kAdhanFileCapacity = 48;  // Longest asset name plus terminator
constexpr uint32_t kAdhanMaxBytes = 16u * 1024 * 1024;
constexpr size_t kAdhanDigestBytes = 32;
constexpr size_t kAdhanUrlCapacity = 192;
// "nuros/" + 64 hex digits + the longest suffix (".part") + terminator.
constexpr size_t kAdhanCardPathCapacity = 80;
constexpr unsigned kAdhanMaxRedirects = 3;

// Selections of a new device, by the same muezzin: a general Adhan for
// Dhuhr, Asr, Maghrib and Isha, and a Fajr Adhan, which adds "as-salatu
// khayrun min an-nawm". Macros because they initialize character arrays in
// Preferences. Host tests keep both listed and correctly labelled.
// docs/AUDIO.md#defaults-and-consent
#define NUROS_DEFAULT_ADHAN "mishary-rashid-alafasy-1-kuwait.mp3"
#define NUROS_DEFAULT_FAJR_ADHAN "mishary-rashid-alafasy-3-fajr-kuwait.mp3"

struct AdhanRegion {
    const char *id;     // "arabian-peninsula"
    const char *title;  // English release title, used when no translation exists
    const char *tag;    // Release tag, "adhan-arabian-peninsula"
    uint16_t first;     // First recording in the table
    uint16_t count;
};

struct AdhanRecording {
    const char *file;      // Release asset name and selection key
    const char *title;     // Latin title
    const char *title_ar;  // Arabic title; may be empty
    uint32_t bytes;        // Exact asset size
    uint8_t region;        // Index into the region table
    uint8_t sha256[kAdhanDigestBytes];
};

size_t adhan_region_count();
const AdhanRegion *adhan_region_at(size_t index);
size_t adhan_recording_count();
const AdhanRecording *adhan_recording_at(size_t index);

// Catalog entry for a stored selection; nullptr for "" or a name this
// firmware does not list (the selection then behaves as "none").
const AdhanRecording *adhan_find(const char *file);
// Table index of a catalog entry, or -1.
int adhan_index(const AdhanRecording *recording);
// True for a recording labelled as a Fajr Adhan: "fajr" is a hyphen-separated
// word of its asset name, which the catalog derives from the title.
bool adhan_is_fajr(const AdhanRecording &recording);
// Syntax check for a persisted selection: terminated within `capacity` and
// empty or an asset name ([a-z0-9-] followed by ".mp3").
bool adhan_selection_valid(const char *file, size_t capacity);

// "https://github.com/<repo>/releases/download/<tag>/<file>"
bool adhan_url(char *out, size_t size, const AdhanRecording &recording);
// Card path relative to the volume root: "nuros/<sha256>" + suffix.
bool adhan_card_path(char *out, size_t size, const AdhanRecording &recording, const char *suffix);
// Size in binary megabytes with one decimal, rounded: "0.8 MiB", "11.2 MiB".
void adhan_size_text(char *out, size_t size, uint32_t bytes);

// True when a stream starts with an ID3v2 tag or an MPEG audio frame header.
// Applied to the user's adhan.mp3 before decoding; catalog copies and streams
// are checked by exact size and digest (copies) or TLS and length (streams).
bool adhan_mp3_signature(const uint8_t *data, size_t size);
// A redirect of a release download may only lead to GitHub's own hosts over
// HTTPS: github.com and its release asset storage.
bool adhan_redirect_allowed(const char *location);

}  // namespace nuros
