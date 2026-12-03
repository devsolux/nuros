// Embedded Adhan catalog: table integrity, lookups, URLs, card paths and the
// checks applied to downloads and redirects.

#include <cstring>
#include "audio/adhan_catalog.h"
#include "harness.h"

using namespace nuros;

namespace {

bool equals(const char *a, const char *b) { return std::strcmp(a, b) == 0; }

}  // namespace

TEST_CASE(adhan_catalog_regions_partition_the_recordings)
{
    CHECK(adhan_region_count() > 0);
    CHECK(adhan_recording_count() > 0);
    size_t next = 0;
    for (size_t r = 0; r < adhan_region_count(); ++r) {
        const AdhanRegion *region = adhan_region_at(r);
        CHECK(region != nullptr);
        if (!region) return;
        CHECK(size_t(region->first) == next);
        CHECK(region->count > 0);
        CHECK(std::strncmp(region->tag, "adhan-", 6) == 0 && equals(region->tag + 6, region->id));
        for (size_t i = region->first; i < size_t(region->first) + region->count; ++i) {
            const AdhanRecording *recording = adhan_recording_at(i);
            CHECK(recording != nullptr);
            if (!recording) return;
            CHECK(size_t(recording->region) == r);
            CHECK(recording->bytes > 0 && recording->bytes <= kAdhanMaxBytes);
            CHECK(recording->title[0] != 0);
            CHECK(adhan_selection_valid(recording->file, kAdhanFileCapacity) && recording->file[0]);
            CHECK(adhan_find(recording->file) == recording);  // File names are unique.
            CHECK(adhan_index(recording) == int(i));
        }
        next += region->count;
    }
    CHECK(next == adhan_recording_count());
    CHECK(adhan_region_at(adhan_region_count()) == nullptr);
    CHECK(adhan_recording_at(adhan_recording_count()) == nullptr);
}

TEST_CASE(adhan_defaults_are_listed_and_labelled)
{
    static_assert(sizeof(NUROS_DEFAULT_ADHAN) <= kAdhanFileCapacity, "fits a stored selection");
    static_assert(sizeof(NUROS_DEFAULT_FAJR_ADHAN) <= kAdhanFileCapacity, "fits a stored selection");
    // Removing a default from the catalog needs a new default.
    const AdhanRecording *general = adhan_find(NUROS_DEFAULT_ADHAN);
    const AdhanRecording *fajr = adhan_find(NUROS_DEFAULT_FAJR_ADHAN);
    CHECK(general != nullptr && fajr != nullptr);
    if (general) CHECK(!adhan_is_fajr(*general));  // Dhuhr through Isha
    if (fajr) CHECK(adhan_is_fajr(*fajr));
}

TEST_CASE(adhan_fajr_label_is_a_whole_word_of_the_name)
{
    size_t fajr = 0;
    for (size_t i = 0; i < adhan_recording_count(); ++i) fajr += adhan_is_fajr(*adhan_recording_at(i)) ? 1 : 0;
    CHECK(fajr > 0 && fajr < adhan_recording_count());
    AdhanRecording sample{};
    const char *const labelled[] = {"fajr-adhan.mp3", "adhan-fajr-cairo.mp3", "kuwait-fajr.mp3"};
    for (const char *name : labelled) {
        sample.file = name;
        CHECK(adhan_is_fajr(sample));
    }
    const char *const unlabelled[] = {"adhan.mp3", "fajri-1.mp3", "al-fajrah.mp3", "nofajr.mp3"};
    for (const char *name : unlabelled) {
        sample.file = name;
        CHECK(!adhan_is_fajr(sample));
    }
}

TEST_CASE(adhan_find_resolves_only_listed_names)
{
    const AdhanRecording *kenya = adhan_find("adhan-kenya.mp3");
    CHECK(kenya != nullptr);
    if (kenya) {
        CHECK(kenya->bytes == 3366832u);
        CHECK(kenya->sha256[0] == 0x9f && kenya->sha256[31] == 0x67);
        CHECK(equals(adhan_region_at(kenya->region)->id, "east-africa"));
    }
    CHECK(adhan_find("") == nullptr);
    CHECK(adhan_find(nullptr) == nullptr);
    CHECK(adhan_find("unknown.mp3") == nullptr);
    CHECK(adhan_index(nullptr) == -1);
}

TEST_CASE(adhan_duplicate_audio_shares_one_card_file)
{
    const AdhanRecording *a = adhan_find("ahmd-at-trablsy-5.mp3");
    const AdhanRecording *b = adhan_find("ahmd-at-trablsy-fajr-kuwait.mp3");
    CHECK(a && b && a != b);
    if (!a || !b) return;
    char path_a[kAdhanCardPathCapacity], path_b[kAdhanCardPathCapacity];
    CHECK(adhan_card_path(path_a, sizeof(path_a), *a, ".mp3"));
    CHECK(adhan_card_path(path_b, sizeof(path_b), *b, ".mp3"));
    CHECK(equals(path_a, path_b));
}

TEST_CASE(adhan_url_and_card_path_follow_the_release_layout)
{
    const AdhanRecording *kenya = adhan_find("adhan-kenya.mp3");
    CHECK(kenya != nullptr);
    if (!kenya) return;
    char url[kAdhanUrlCapacity];
    CHECK(adhan_url(url, sizeof(url), *kenya));
    CHECK(equals(url, "https://github.com/devsolux/nuros/releases/download/adhan-east-africa/adhan-kenya.mp3"));
    char small[16];
    CHECK(!adhan_url(small, sizeof(small), *kenya));
    char path[kAdhanCardPathCapacity];
    CHECK(adhan_card_path(path, sizeof(path), *kenya, ".part"));
    CHECK(equals(path, "nuros/9f591c8a1d7d3ffd862d353ea2bcd5fdb1d01e9aaa9448a71340f7f9d1c3a567.part"));
    CHECK(!adhan_card_path(small, sizeof(small), *kenya, ".mp3"));
    // Every entry fits the fixed buffers used by the media task.
    for (size_t i = 0; i < adhan_recording_count(); ++i) {
        CHECK(adhan_url(url, sizeof(url), *adhan_recording_at(i)));
        CHECK(adhan_card_path(path, sizeof(path), *adhan_recording_at(i), ".part"));
    }
}

TEST_CASE(adhan_size_text_rounds_to_tenths_of_a_mebibyte)
{
    char out[16];
    adhan_size_text(out, sizeof(out), 828962);
    CHECK(equals(out, "0.8 MiB"));
    adhan_size_text(out, sizeof(out), 1048576);
    CHECK(equals(out, "1.0 MiB"));
    adhan_size_text(out, sizeof(out), 1101005);  // 1.05 MiB rounds up
    CHECK(equals(out, "1.1 MiB"));
    adhan_size_text(out, sizeof(out), 11744593);
    CHECK(equals(out, "11.2 MiB"));
    adhan_size_text(out, sizeof(out), kAdhanMaxBytes);
    CHECK(equals(out, "16.0 MiB"));
    adhan_size_text(out, sizeof(out), 98792);
    CHECK(equals(out, "0.1 MiB"));
}

TEST_CASE(adhan_selection_accepts_only_asset_names)
{
    char value[kAdhanFileCapacity] = {};
    CHECK(adhan_selection_valid(value, sizeof(value)));  // Chime only
    CHECK(adhan_selection_valid("adhan-kenya.mp3", sizeof(value)));
    CHECK(adhan_selection_valid("future-recording-2.mp3", sizeof(value)));  // Unlisted but well formed
    CHECK(!adhan_selection_valid(".mp3", sizeof(value)));
    CHECK(!adhan_selection_valid("Adhan.mp3", sizeof(value)));
    CHECK(!adhan_selection_valid("adhan kenya.mp3", sizeof(value)));
    CHECK(!adhan_selection_valid("../adhan.mp3", sizeof(value)));
    CHECK(!adhan_selection_valid("nuros/adhan.mp3", sizeof(value)));
    CHECK(!adhan_selection_valid("adhan.wav", sizeof(value)));
    std::memset(value, 'a', sizeof(value));  // No terminator within the field
    CHECK(!adhan_selection_valid(value, sizeof(value)));
}

TEST_CASE(adhan_mp3_signature_recognizes_tags_and_frames)
{
    const uint8_t id3[] = {'I', 'D', '3', 4, 0, 0, 0, 0, 0x10, 0x7f};
    CHECK(adhan_mp3_signature(id3, sizeof(id3)));
    const uint8_t id3_bad_size[] = {'I', 'D', '3', 3, 0, 0, 0x80, 0, 0, 0};
    CHECK(!adhan_mp3_signature(id3_bad_size, sizeof(id3_bad_size)));
    const uint8_t mpeg1_layer3[] = {0xFF, 0xFB, 0x90, 0x64};
    CHECK(adhan_mp3_signature(mpeg1_layer3, sizeof(mpeg1_layer3)));
    const uint8_t mpeg2_layer3[] = {0xFF, 0xF3, 0x48, 0xC4};
    CHECK(adhan_mp3_signature(mpeg2_layer3, sizeof(mpeg2_layer3)));
    const uint8_t bad_bitrate[] = {0xFF, 0xFB, 0xF0, 0x64};
    CHECK(!adhan_mp3_signature(bad_bitrate, sizeof(bad_bitrate)));
    const uint8_t reserved_version[] = {0xFF, 0xEB, 0x90, 0x64};
    CHECK(!adhan_mp3_signature(reserved_version, sizeof(reserved_version)));
    const uint8_t wav[] = {'R', 'I', 'F', 'F', 0, 0, 0, 0};
    CHECK(!adhan_mp3_signature(wav, sizeof(wav)));
    const uint8_t html[] = {'<', '!', 'D', 'O'};
    CHECK(!adhan_mp3_signature(html, sizeof(html)));
    CHECK(!adhan_mp3_signature(mpeg1_layer3, 3));
}

TEST_CASE(adhan_redirects_stay_on_github_over_https)
{
    CHECK(adhan_redirect_allowed(
        "https://release-assets.githubusercontent.com/github-production-release-asset/1/x?sp=r&sig=a%2Bb"));
    CHECK(adhan_redirect_allowed("https://objects.githubusercontent.com/github-production-release-asset-2e65be/1"));
    CHECK(adhan_redirect_allowed("https://github.com/devsolux/nuros/releases/download/adhan-east-africa/a.mp3"));
    CHECK(!adhan_redirect_allowed("http://release-assets.githubusercontent.com/x"));
    CHECK(!adhan_redirect_allowed("https://release-assets.githubusercontent.com.example.net/x"));
    CHECK(!adhan_redirect_allowed("https://github.com:8443/x"));
    CHECK(!adhan_redirect_allowed("https://user@github.com/x"));
    CHECK(!adhan_redirect_allowed("https://example.com/https://github.com/"));
    CHECK(!adhan_redirect_allowed("/relative/path"));
    CHECK(!adhan_redirect_allowed("https://github.com/a b"));
    CHECK(!adhan_redirect_allowed("https://github.com/a\r\nX: y"));
    CHECK(!adhan_redirect_allowed(""));
    CHECK(!adhan_redirect_allowed(nullptr));
}
