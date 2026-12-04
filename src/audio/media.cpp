#include "media.h"
#include "adhan_catalog.h"
#include "resample.h"
#include "board/pins.h"
#include "storage/sd_card.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <atomic>
#include <cstring>

namespace nuros {
namespace {
// Playback and provisioning activity. The card itself is owned and reported
// by the storage manager; Idle shows its state.
std::atomic<MediaState> activity{MediaState::Idle};
std::atomic<uint8_t> progress{};
// Catalog indices of the selections: the Adhan (-1 for the chime only) and
// the Fajr Adhan (-1 to use the Adhan at Fajr too).
std::atomic<int> selected{-1}, selected_fajr{-1};
// Copies verified on the card, one slot per selection (0: Adhan, 1: Fajr
// Adhan): mount generation and catalog index. Written only by the media task.
constexpr int kSlots = 2;
std::atomic<uint32_t> stored_card[kSlots] = {0, 0};
std::atomic<int> stored_index[kSlots] = {-1, -1};
std::atomic<bool> previewing{}, preview_failed{}, card_full{};
std::atomic<uint8_t> previews{};

// Recording that plays at Fajr: the Fajr selection, else the Adhan.
int fajr_choice()
{
    const int fajr = selected_fajr.load();
    return fajr >= 0 ? fajr : selected.load();
}

// A copy of recording `index` was verified on mount `card`.
bool verified(int index, uint32_t card)
{
    for (int slot = 0; slot < kSlots; ++slot) {
        if (index >= 0 && stored_index[slot].load() == index && stored_card[slot].load() == card) return true;
    }
    return false;
}
}
MediaInfo media_info()
{
    const StorageInfo sd = storage_info();
    MediaInfo info{activity.load(), sd.total, sd.free, progress.load(), false, false, false, false, 0, false};
    const int index = selected.load(), fajr = fajr_choice();
    info.stored = sd.ready && verified(index, sd.generation);
    info.fajr_stored = sd.ready && verified(fajr, sd.generation);
    info.previewing = previewing.load();
    // The worker stores the result before counting; read in the opposite order.
    info.previews = previews.load();
    info.preview_failed = preview_failed.load();
    const bool complete = (index < 0 || info.stored) && (fajr < 0 || info.fajr_stored);
    info.card_full = sd.ready && !complete && card_full.load();
    if (info.state == MediaState::Idle) {
        // Debouncing and Mounting stay Idle, which the UI shows as "SD card".
        if (sd.ready) info.state = MediaState::Ready;
        else if (sd.state == SdState::NoCard) info.state = MediaState::NoCard;
        else if (sd.state == SdState::Error) info.state = MediaState::Failed;
    }
    return info;
}
}

#ifdef NUROS_BOARD_AUDIO
#include "network/station.h"
#include "driver/i2s_std.h"
#include "esp_audio_simple_dec.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_mp3_dec.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "psa/crypto.h"
#include "soc/gpio_sig_map.h"
#include "soc/io_mux_reg.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace nuros {
namespace {
constexpr char kTag[] = "media";
// Espressif's codec guidance is about 20 KiB for a decoding task; TLS runs on
// the same task. Trim only after measuring the logged headroom.
constexpr uint32_t kMediaStack = 20480;
constexpr unsigned kWavRate = 16000;
constexpr uint32_t kLimit = kAdhanMaxBytes;
constexpr uint32_t kMinimumFile = 46;
constexpr TickType_t kMountWait = pdMS_TO_TICKS(3000);
constexpr int64_t kStartBudgetUs = 15000000;    // Playback must start within 15 s
constexpr int64_t kConnectBudgetUs = 60000000;  // Connection, redirects and slack
// Slowest accepted average rates; with the size they bound a transfer.
constexpr uint32_t kStreamFloor = 4000;    // 32 kbit/s, the lowest MP3 bitrate in use
constexpr uint32_t kDownloadFloor = 8192;  // 64 kbit/s
constexpr size_t kChunk = 2048;            // Compressed input per decoder call
constexpr uint32_t kFrameBytes = 4608;     // One MPEG-1 Layer III stereo frame
constexpr uint32_t kMaxFrameBytes = 16384;
constexpr uint32_t kDmaDescriptors = 6;
constexpr uint32_t kDmaFrames = 480;       // 10 ms per descriptor, 60 ms in all at 48 kHz
constexpr size_t kBlockFrames = 128;       // Output frames per I2S write
constexpr uint32_t kMinRate = 8000, kMaxRate = 48000;
// A connection that delivers nothing for this long, or loses the station, is
// abandoned well before the overall transfer limit.
constexpr int64_t kStallUs = 20000000;
// Waits before retrying a failed download while it stays permitted; a new
// card, selection, permission or connection starts over at the first step.
constexpr int64_t kRetryUs[] = {60000000, 300000000, 900000000, 3600000000};

std::atomic<unsigned> generation{}, volume{};
std::atomic<bool> streaming{}, downloads{}, muted{true};
// A sync that playback or a stop pre-empted runs again afterwards.
std::atomic<bool> sync_wanted{}, sync_fetch{}, sync_restart{};
// Tokens of the latest prayer alert and preview requests, and of the last
// alert the worker finished. Written by the controller task (submit) and the
// worker; a preview never replaces an alert that is queued or playing.
std::atomic<unsigned> alert_token{}, alert_done{}, preview_token{};
enum class Action : uint8_t { Stop, Play, Sync, Preview };
struct Job {
    Action action;
    bool fetch;        // Sync: download permitted
    bool fajr;         // Play: the Fajr alert, which tries adhan-fajr.* first
    unsigned token;
    int64_t deadline;  // Play, Preview: latest start of audible output
    int index;         // Play, Preview: catalog index, or -1 for the chime
    unsigned gain;     // Preview: volume in percent
};
QueueHandle_t queue;
TaskHandle_t worker_task;
bool current(const Job &job) { return job.token == generation.load(); }
bool late(const Job &job) { return esp_timer_get_time() > job.deadline; }
void publish(MediaState state) { activity = state; }
// Audible output began during the current job.
bool started() { return activity.load() == MediaState::Playing; }

// Replaces any queued job and cancels the running one. Returns its token.
unsigned submit(Action action, int index = -1, unsigned gain = 0, bool fajr = false)
{
    if (!queue) return 0;
    Job job{action, false, fajr, ++generation, esp_timer_get_time() + kStartBudgetUs, index, gain};
    xQueueOverwrite(queue, &job);
    return job.token;
}

// A sync that runs after the current work; it never cancels a job.
Job sync_job(bool fetch) { return Job{Action::Sync, fetch, false, generation.load(), 0, -1, 0}; }

const AdhanRecording *recording_at(int index) { return index >= 0 ? adhan_recording_at(size_t(index)) : nullptr; }

// ---------------------------------------------------------------------------
// Sources: a file on the card or an HTTPS response body
// ---------------------------------------------------------------------------
struct Headers {
    unsigned locations;  // Location headers seen; the client concatenates repeats
    bool redirect_ok;    // Exactly one Location, naming an allowed host
    long range_start;    // First byte of a 206 Content-Range, or -1
};

struct Reader {
    int64_t expires{};
    FILE *file{};
    esp_http_client_handle_t http{};
    Headers headers{};
    ~Reader() {
        if (file) fclose(file);
        if (http) { esp_http_client_close(http); esp_http_client_cleanup(http); }
    }
    bool read(void *target, size_t count, const Job &job) {
        auto *p = static_cast<char *>(target);
        int64_t progress_at = esp_timer_get_time();
        while (count && current(job) && (!http || esp_timer_get_time() < expires)) {
            int n = file ? int(fread(p, 1, count, file)) : esp_http_client_read(http, p, int(count));
            if (http && n == -ESP_ERR_HTTP_EAGAIN) {
                // A quiet socket: wait while the station is up and data came recently.
                if (!station_online() || esp_timer_get_time() - progress_at > kStallUs) return false;
                continue;
            }
            if (n <= 0) return false;
            progress_at = esp_timer_get_time();
            p += n;
            count -= n;
        }
        return count == 0;
    }
};

esp_err_t on_http_event(esp_http_client_event_t *event)
{
    // Runs on the media task inside esp_http_client_fetch_headers().
    if (event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key || !event->header_value) return ESP_OK;
    auto *headers = static_cast<Headers *>(event->user_data);
    if (!strcasecmp(event->header_key, "Location")) {
        headers->redirect_ok = ++headers->locations == 1 && adhan_redirect_allowed(event->header_value);
    } else if (!strcasecmp(event->header_key, "Content-Range")) {
        char *end = nullptr;
        const char *value = event->header_value;
        if (!strncasecmp(value, "bytes ", 6)) {
            errno = 0;
            const unsigned long start = strtoul(value + 6, &end, 10);
            if (!errno && end != value + 6 && *end == '-' && start <= kLimit) headers->range_start = long(start);
        }
    }
    return ESP_OK;
}

bool redirect(int status) { return status == 301 || status == 302 || status == 303 || status == 307 || status == 308; }

// Requests the release asset from byte `offset` on. Follows at most
// kAdhanMaxRedirects redirects, each to an allowed GitHub host over HTTPS with
// certificate verification, and requires an exact length: 200 for the whole
// asset or 206 for the requested range. Returns that status, or 0.
int open_remote(Reader &r, const AdhanRecording &rec, uint32_t offset, uint32_t slowest, const Job &job)
{
    char url[kAdhanUrlCapacity];
    if (offset >= rec.bytes || !adhan_url(url, sizeof(url), rec) || !station_online()) return 0;
    // A server may ignore the range and send the whole asset.
    r.expires = esp_timer_get_time() + kConnectBudgetUs + int64_t(rec.bytes) * 1000000 / slowest;
    esp_http_client_config_t config{};
    config.url = url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 2500;
    config.disable_auto_redirect = true;
    config.buffer_size = 1024;
    config.buffer_size_tx = 2048;  // Signed asset URLs are about 900 characters long.
    config.event_handler = on_http_event;
    config.user_data = &r.headers;
    r.http = esp_http_client_init(&config);
    if (!r.http) return 0;
    char range[32];
    if (offset) {
        snprintf(range, sizeof(range), "bytes=%u-", unsigned(offset));
        if (esp_http_client_set_header(r.http, "Range", range) != ESP_OK) return 0;
    }
    for (unsigned hop = 0; hop <= kAdhanMaxRedirects; ++hop) {
        if (!current(job) || esp_timer_get_time() >= r.expires) return 0;
        r.headers = {0, false, -1};
        const esp_err_t opened = esp_http_client_open(r.http, 0);
        if (opened != ESP_OK) {
            ESP_LOGW(kTag, "Connection failed (hop %u): %s", hop, esp_err_to_name(opened));
            return 0;
        }
        const int64_t length = esp_http_client_fetch_headers(r.http);
        const int status = esp_http_client_get_status_code(r.http);
        if (status == 200 || status == 206) {
            const int64_t expected = int64_t(rec.bytes - (status == 206 ? offset : 0));
            const bool ranged = offset && r.headers.range_start == long(offset);
            const bool exact = length == expected && (status == 200 || ranged);
            if (!exact) ESP_LOGW(kTag, "HTTP %d with %lld bytes, expected %lld", status, (long long)length,
                                 (long long)expected);
            return exact ? status : 0;
        }
        if (!redirect(status) || !r.headers.redirect_ok || esp_http_client_set_redirection(r.http) != ESP_OK) {
            ESP_LOGW(kTag, "Request refused: HTTP %d", status);
            return 0;
        }
        esp_http_client_close(r.http);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------
// I2S in Philips format at a fixed 48 kHz with 32-bit slots (bit clock 64 x
// the frame rate), the configuration that the NS4168 datasheet uses as its
// reference and that standard I2S receivers accept. Every source is converted
// to that rate. Mono content (or a stereo downmix) is scaled by the volume and
// written MSB-aligned into both slots, so the amplifier's channel selection
// and word length do not matter. The channel and its DMA ring are allocated
// once, when the media worker starts: internal DMA memory runs short while
// Wi-Fi and TLS are active, and a ring allocated at the first decoded frame of
// a stream could fail and leave the Adhan silent.
struct Channel {
    i2s_chan_handle_t handle;
    bool enabled;
    bool checked;     // Pin routing logged in full once per boot
    uint32_t frames;  // Frames written since the channel was enabled
    int peak;         // Largest absolute sample written since then
};
Channel i2s;  // Owned by the media worker

// Reads back which peripheral signal drives each amplifier pin and logs the
// clocks: in full at the first playback of a boot, and again whenever a pin is
// not driven by this I2S port through the GPIO matrix, which points to a GPIO
// conflict. Routed pins with no sound point to the links, the amplifier or the
// speaker. docs/HARDWARE.md#no-sound
void check_routing()
{
    i2s_chan_info_t chan{};
    if (i2s_channel_get_info(i2s.handle, &chan) != ESP_OK) return;
    const bool port0 = chan.id == 0;
    const struct {
        gpio_num_t pin;
        uint32_t signal;
    } lines[] = {
        {NUROS_I2S_BCLK, uint32_t(port0 ? I2S0O_BCK_OUT_IDX : I2S1O_BCK_OUT_IDX)},
        {NUROS_I2S_WS, uint32_t(port0 ? I2S0O_WS_OUT_IDX : I2S1O_WS_OUT_IDX)},
        {NUROS_I2S_DATA, uint32_t(port0 ? I2S0O_SD_OUT_IDX : I2S1O_SD_OUT_IDX)},
    };
    gpio_io_config_t io[3]{};
    bool routed = true;
    for (int i = 0; i < 3; ++i) {
        routed = gpio_get_io_config(lines[i].pin, &io[i]) == ESP_OK && io[i].fun_sel == PIN_FUNC_GPIO && io[i].oe &&
                 io[i].sig_out == lines[i].signal && routed;
    }
    if (routed && i2s.checked) return;
    i2s.checked = true;
    const esp_log_level_t level = routed ? ESP_LOG_INFO : ESP_LOG_WARN;
    ESP_LOG_LEVEL(level, kTag, "I2S%d %s: BCLK %u Hz, MCLK %u Hz, DMA %u B", chan.id, routed ? "routed" : "NOT routed",
                  unsigned(chan.bclk_hz), unsigned(chan.mclk_hz), unsigned(chan.total_dma_buf_size));
    for (int i = 0; i < 3; ++i) {
        ESP_LOG_LEVEL(level, kTag, "GPIO %d: signal %u (expected %u), function %u, output %u", int(lines[i].pin),
                      unsigned(io[i].sig_out), unsigned(lines[i].signal), unsigned(io[i].fun_sel), unsigned(io[i].oe));
    }
}

void log_memory(const char *what)
{
    ESP_LOGW(kTag, "%s; internal heap free %u B, largest DMA block %u B", what,
             unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)));
}

// Creates the disabled channel; the clock stops while it is disabled.
bool open_channel()
{
    if (i2s.handle) return true;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    chan.auto_clear_after_cb = true;
    chan.dma_desc_num = kDmaDescriptors;
    chan.dma_frame_num = kDmaFrames;
    i2s_chan_handle_t handle = nullptr;
    if (i2s_new_channel(&chan, &handle, nullptr) != ESP_OK) return false;
    i2s_std_config_t std_config{};
    std_config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kOutputRate);
    std_config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    std_config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std_config.gpio_cfg.bclk = NUROS_I2S_BCLK;
    std_config.gpio_cfg.ws = NUROS_I2S_WS;
    std_config.gpio_cfg.dout = NUROS_I2S_DATA;
    std_config.gpio_cfg.din = I2S_GPIO_UNUSED;
    if (i2s_channel_init_std_mode(handle, &std_config) != ESP_OK) {
        i2s_del_channel(handle);
        return false;
    }
    i2s.handle = handle;
    return true;
}

// One playback on the shared channel: enabled on the first frame, converted
// from the source's sample rate, disabled again when the playback ends.
struct Output {
    unsigned gain;  // Percent
    Resampler resampler;
    explicit Output(unsigned percent) : gain(std::min(percent, 100u)) {}
    Output(const Output &) = delete;
    Output &operator=(const Output &) = delete;
    ~Output() { stop(); }
    void stop() {
        if (!i2s.enabled || i2s_channel_disable(i2s.handle) != ESP_OK) return;
        i2s.enabled = false;
        // What reached the amplifier: a peak near 0 means silence was played.
        ESP_LOGI(kTag, "Output off after %u ms, peak %d of 32767", unsigned(uint64_t(i2s.frames) * 1000 / kOutputRate),
                 i2s.peak);
    }
    bool start(uint32_t hz) {
        if (!i2s.handle && !open_channel()) {
            // The startup allocation failed; this retry failed too.
            log_memory("I2S output unavailable");
            return false;
        }
        resampler.reset(hz);
        if (!i2s.enabled) {
            const esp_err_t err = i2s_channel_enable(i2s.handle);
            if (err != ESP_OK) ESP_LOGW(kTag, "I2S enable: %s", esp_err_to_name(err));
            i2s.enabled = err == ESP_OK;
            i2s.frames = 0;
            i2s.peak = 0;
        }
        if (!i2s.enabled) return false;
        ESP_LOGI(kTag, "Output on: %u Hz source at %u Hz, volume %u%%", unsigned(hz), unsigned(kOutputRate), gain);
        check_routing();
        return true;
    }
    // `frames` frames of `channels` interleaved 16-bit samples.
    bool write(const int16_t *pcm, size_t frames, unsigned channels) {
        int32_t block[2 * kBlockFrames];
        size_t filled = 0;
        bool ok = true;
        const int scale = int(gain);
        const auto emit = [&](int sample) {
            if (!ok) return;
            block[2 * filled] = block[2 * filled + 1] = int32_t(sample) * 65536;  // MSB-aligned
            i2s.peak = std::max(i2s.peak, sample < 0 ? -sample : sample);
            if (++filled == kBlockFrames) {
                ok = push(block, filled);
                filled = 0;
            }
        };
        for (size_t i = 0; i < frames && ok; ++i) {
            const int sample = channels == 2 ? (int(pcm[2 * i]) + int(pcm[2 * i + 1])) / 2 : int(pcm[i]);
            resampler.feed(sample * scale / 100, emit);
        }
        return ok && (!filled || push(block, filled));
    }
    // Pushes silence through the DMA ring so the last samples are heard
    // before the channel stops.
    bool drain(const Job &job) {
        int32_t silence[2 * kBlockFrames]{};
        for (uint32_t sent = 0; sent < kDmaDescriptors * kDmaFrames + kBlockFrames && current(job);
             sent += kBlockFrames) {
            if (!push(silence, kBlockFrames)) return false;
        }
        return current(job);
    }

private:
    // `frames` stereo frames of two 32-bit slots.
    static bool push(const int32_t *block, size_t frames) {
        const size_t bytes = frames * 2 * sizeof(int32_t);
        size_t written = 0;
        const esp_err_t err = i2s_channel_write(i2s.handle, block, bytes, &written, 200);
        if (err != ESP_OK || written != bytes) {
            ESP_LOGW(kTag, "I2S write: %s, %u of %u bytes", esp_err_to_name(err), unsigned(written), unsigned(bytes));
            return false;
        }
        i2s.frames += uint32_t(frames);
        return true;
    }
};

// ---------------------------------------------------------------------------
// Decoders
// ---------------------------------------------------------------------------
uint32_t le(const uint8_t *p, unsigned bytes)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < bytes; ++i) v |= uint32_t(p[i]) << (8 * i);
    return v;
}
// Canonical 16 kHz mono 16-bit PCM WAV with the data chunk at byte 44.
uint32_t pcm_size(const uint8_t *h, uint32_t bytes)
{
    if (bytes < kMinimumFile || bytes > kLimit || memcmp(h, "RIFF", 4) || le(h+4,4) != bytes-8 ||
        memcmp(h+8, "WAVEfmt ", 8) || le(h+16,4) != 16 || le(h+20,2) != 1 ||
        le(h+22,2) != 1 || le(h+24,4) != kWavRate || le(h+28,4) != kWavRate*2 ||
        le(h+32,2) != 2 || le(h+34,2) != 16 || memcmp(h+36, "data", 4) ||
        le(h+40,4) != bytes-44 || (bytes & 1)) return 0;
    return bytes - 44;
}

bool play_wav(Reader &reader, uint32_t bytes, Output &out, const Job &job)
{
    uint8_t header[44];
    if (!reader.read(header, sizeof(header), job)) return false;
    uint32_t left = pcm_size(header, bytes);
    if (!left || late(job) || !out.start(kWavRate)) return false;
    publish(MediaState::Playing);
    int16_t samples[256];
    while (left && current(job)) {
        const size_t n = std::min<size_t>(left, sizeof(samples));
        if (!reader.read(samples, n, job) || !out.write(samples, n / 2, 1)) return false;
        left -= n;
    }
    return !left && out.drain(job);
}

// Espressif simple decoder for MP3 (frame parsing, ID3 skipping, decoding)
// plus its buffers, all on the general heap (about 28 KB of decoder state;
// blocks above 4 KiB come from PSRAM).
struct Mp3 {
    esp_audio_simple_dec_handle_t handle{};
    uint8_t *input{}, *pcm{};
    uint32_t capacity{};
    ~Mp3() {
        if (handle) esp_audio_simple_dec_close(handle);
        free(input);
        free(pcm);
    }
    bool open() {
        input = static_cast<uint8_t *>(malloc(kChunk));
        pcm = static_cast<uint8_t *>(malloc(kFrameBytes));
        capacity = kFrameBytes;
        esp_audio_simple_dec_cfg_t cfg{};
        cfg.dec_type = ESP_AUDIO_SIMPLE_DEC_TYPE_MP3;
        return input && pcm && esp_audio_simple_dec_open(&cfg, &handle) == ESP_AUDIO_ERR_OK;
    }
    bool grow(uint32_t needed) {
        if (needed <= capacity || needed > kMaxFrameBytes) return false;
        auto *bigger = static_cast<uint8_t *>(realloc(pcm, needed));
        if (!bigger) return false;
        pcm = bigger;
        capacity = needed;
        return true;
    }
};

bool playable(const esp_audio_simple_dec_info_t &info)
{
    return info.bits_per_sample == 16 && (info.channel == 1 || info.channel == 2) &&
           info.sample_rate >= kMinRate && info.sample_rate <= kMaxRate;
}

// Decodes exactly `bytes` bytes of MP3. True once the whole stream played.
// `sniff` rejects a stream that does not start like MP3 (user files; catalog
// copies are verified by size and digest instead).
bool play_mp3(Reader &reader, uint32_t bytes, bool sniff, Output &out, const Job &job)
{
    Mp3 mp3;
    uint32_t left = bytes;
    // Cancellation is not a failure; anything else is logged once with the
    // position, so a silent playback on the device can be explained.
    const auto fail = [&](const char *why, int code = 0) {
        if (current(job)) {
            ESP_LOGW(kTag, "MP3 stopped at byte %u of %u: %s (%d)", unsigned(bytes - left), unsigned(bytes), why, code);
        }
        return false;
    };
    if (!mp3.open()) return fail("decoder unavailable");
    esp_audio_simple_dec_info_t info{};
    bool started = false;
    while (left && current(job)) {
        const size_t n = std::min<size_t>(left, kChunk);
        if (!reader.read(mp3.input, n, job)) return fail("read failed");
        if (sniff && left == bytes && !adhan_mp3_signature(mp3.input, n)) return fail("no MP3 signature");
        left -= n;
        esp_audio_simple_dec_raw_t raw{};
        raw.buffer = mp3.input;
        raw.len = n;
        raw.eos = left == 0;
        unsigned stalls = 0;
        // The decoder keeps pointers into unconsumed input: refill only when empty.
        while (raw.len && current(job)) {
            esp_audio_simple_dec_out_t frame{};
            frame.buffer = mp3.pcm;
            frame.len = mp3.capacity;
            const esp_audio_err_t ret = esp_audio_simple_dec_process(mp3.handle, &raw, &frame);
            if (ret == ESP_AUDIO_ERR_BUFF_NOT_ENOUGH) {
                if (!mp3.grow(frame.needed_size)) return fail("frame too large", int(frame.needed_size));
                continue;
            }
            if (ret != ESP_AUDIO_ERR_OK) return fail("decode error", int(ret));
            if (frame.decoded_size) {
                if (!started) {
                    if (esp_audio_simple_dec_get_info(mp3.handle, &info) != ESP_AUDIO_ERR_OK) return fail("no format");
                    ESP_LOGI(kTag, "MP3 %u Hz, %u channel(s), %u bit", unsigned(info.sample_rate),
                             unsigned(info.channel), unsigned(info.bits_per_sample));
                    if (!playable(info)) return fail("unsupported format");
                    if (late(job)) return fail("start deadline passed");
                    if (!out.start(info.sample_rate)) return fail("output unavailable");
                    publish(MediaState::Playing);
                    started = true;
                }
                const size_t frames = frame.decoded_size / (2u * info.channel);
                if (!out.write(reinterpret_cast<const int16_t *>(frame.buffer), frames, info.channel)) {
                    return fail("output write failed");
                }
            }
            stalls = raw.consumed || frame.decoded_size ? 0 : stalls + 1;
            if (stalls > 4 || raw.consumed > raw.len) return fail("decoder stalled", int(stalls));
            raw.len -= raw.consumed;
            raw.buffer += raw.consumed;
        }
    }
    if (!current(job)) return false;
    if (!started) return fail("no audio frame");
    if (!out.drain(job)) return fail("drain failed");
    ESP_LOGI(kTag, "MP3 finished");
    return true;
}

// ---------------------------------------------------------------------------
// Card files
// ---------------------------------------------------------------------------
using Path = char[kStoragePathMax];

// Plays a file relative to the card root. `expected` is the exact size of a
// catalog copy, or 0 for a user file of any supported size. A catalog copy
// plays only on the mount `card` on which its digest was verified.
bool card_play(const char *relative, uint32_t expected, uint32_t card, bool mp3, Output &out, const Job &job)
{
    // The lease outlives the reader, so the file closes before the volume can go.
    StorageLease lease = StorageLease::acquire();
    Path path;
    struct stat s{};
    if (!lease || (expected && lease.generation() != card) || !storage_path(path, sizeof(path), relative) ||
        stat(path, &s) || s.st_size < 0) {
        return false;
    }
    const uint64_t size = uint64_t(s.st_size);
    if (size < kMinimumFile || size > kLimit || (expected && size != expected)) return false;
    Reader r;
    r.file = fopen(path, "rb");
    if (!r.file) return false;
    return mp3 ? play_mp3(r, uint32_t(size), !expected, out, job) : play_wav(r, uint32_t(size), out, job);
}

enum class Digest : uint8_t { Match, Mismatch, Incomplete };

// Compares a file with the catalog size and SHA-256. Incomplete means the
// check was cancelled or failed with an I/O error and says nothing about the
// content.
Digest check_digest(FILE *file, const AdhanRecording &rec, const Job &job)
{
    rewind(file);
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) {
        return Digest::Incomplete;
    }
    uint8_t chunk[1024], digest[kAdhanDigestBytes];
    uint32_t read = 0;
    while (current(job) && read < rec.bytes) {
        const size_t n = fread(chunk, 1, std::min<size_t>(rec.bytes - read, sizeof(chunk)), file);
        if (!n || psa_hash_update(&op, chunk, n) != PSA_SUCCESS) break;
        read += n;
    }
    Digest result = Digest::Incomplete;
    size_t size = 0;
    if (current(job) && !ferror(file)) {
        if (read < rec.bytes) {
            result = feof(file) ? Digest::Mismatch : Digest::Incomplete;  // Too short
        } else {
            const bool longer = fgetc(file) != EOF;
            if (!ferror(file) && psa_hash_finish(&op, digest, sizeof(digest), &size) == PSA_SUCCESS &&
                size == sizeof(digest)) {
                result = !longer && !memcmp(digest, rec.sha256, sizeof(digest)) ? Digest::Match : Digest::Mismatch;
            }
        }
    }
    psa_hash_abort(&op);
    rewind(file);
    return result;
}

void mark_stored(int slot, uint32_t card, const AdhanRecording &rec)
{
    stored_index[slot] = -1;  // Never a new card with the old index
    stored_card[slot] = card;
    stored_index[slot] = adhan_index(&rec);
}

// Progress of the downloads of one sync: bytes of the recordings before the
// current one and of all of them.
uint32_t progress_done, progress_total;
void report_progress(uint32_t offset)
{
    progress = uint8_t((uint64_t(progress_done) + offset) * 100 / std::max<uint32_t>(progress_total, 1));
}

// Finds the selected recording on the card and, when permitted, downloads it.
// The final file appears only through a same-directory rename of a staging
// file whose size and SHA-256 match the catalog. A staged prefix resumes with
// an HTTP range request; if the server answers with the whole asset instead,
// the prefix must match it byte for byte. A complete staging file with the
// wrong digest is set aside as <digest>.bad (kept for inspection) so that the
// next attempt starts over; a conflicting final file is never touched.
bool sync(int slot, const AdhanRecording &rec, const Job &job)
{
    // Held for the whole transfer: removal makes valid() false and every file
    // call fail fast; leaving this scope closes the files, then the lease.
    StorageLease lease = StorageLease::acquire();
    if (!lease) return false;
    if (verified(adhan_index(&rec), lease.generation())) {
        mark_stored(slot, lease.generation(), rec);  // Also when the other slot holds it
        return true;
    }
    char relative[kAdhanCardPathCapacity];
    Path path, stage, bad, folder;
    if (!adhan_card_path(relative, sizeof(relative), rec, ".mp3") || !storage_path(path, sizeof(path), relative) ||
        !adhan_card_path(relative, sizeof(relative), rec, ".part") || !storage_path(stage, sizeof(stage), relative) ||
        !adhan_card_path(relative, sizeof(relative), rec, ".bad") || !storage_path(bad, sizeof(bad), relative) ||
        !storage_path(folder, sizeof(folder), "nuros")) {
        return false;
    }
    {
        Reader existing;
        existing.file = fopen(path, "rb");
        if (existing.file) {
            const Digest check = check_digest(existing.file, rec, job);
            if (check == Digest::Match) mark_stored(slot, lease.generation(), rec);
            else if (check == Digest::Mismatch) ESP_LOGW(kTag, "%s does not match the catalog; left in place", path);
            return check == Digest::Match;
        }
    }
    if (!job.fetch || !downloads) return true;  // Nothing stored and nothing to fetch.
    if (mkdir(folder, 0775) != 0 && errno != EEXIST) return false;
    struct stat partial{};
    const bool resume = stat(stage, &partial) == 0;
    if ((!resume && errno != ENOENT) || partial.st_size < 0 || uint64_t(partial.st_size) > rec.bytes) return false;
    const uint32_t have = uint32_t(partial.st_size);
    uint64_t total, available;
    if (lease.capacity(total, available) != ESP_OK) return false;
    if (available < uint64_t(rec.bytes - have) + kStorageReserveBytes) {
        card_full = true;  // Reported until a later attempt fits or the copy exists
        return false;
    }
    // The staging name is reserved for this digest.
    int fd = open(stage, resume ? O_RDWR : (O_RDWR | O_CREAT | O_EXCL), 0660);
    if (fd < 0) return false;
    FILE *f = fdopen(fd, "r+b");
    if (!f) { close(fd); return false; }
    Digest check = Digest::Incomplete;
    if (have == rec.bytes) {
        check = check_digest(f, rec, job);
    } else {
        Reader remote;
        const int status = open_remote(remote, rec, have, kDownloadFloor, job);
        if (status && (status == 200 || !fseek(f, 0, SEEK_END))) {
            publish(MediaState::Downloading);
            uint8_t chunk[1024], prior[1024];
            uint32_t offset = status == 206 ? have : 0;
            report_progress(offset);
            while (offset < rec.bytes && current(job) && lease.valid()) {
                const size_t n = std::min<size_t>(rec.bytes - offset, sizeof(chunk));
                if (!remote.read(chunk, n, job)) break;
                const size_t prefix = offset < have ? std::min<size_t>(have - offset, n) : 0;
                if (prefix && (fread(prior, 1, prefix, f) != prefix || memcmp(prior, chunk, prefix) != 0)) break;
                if (n > prefix) {
                    // stdio requires a positioning call between reading and writing.
                    if (offset + prefix == have && fseek(f, 0, SEEK_CUR)) break;
                    if (fwrite(chunk + prefix, 1, n - prefix, f) != n - prefix) break;
                }
                offset += n;
                report_progress(offset);
            }
            if (offset == rec.bytes && !fflush(f) && !fsync(fd)) check = check_digest(f, rec, job);
        }
    }
    if (fclose(f)) check = Digest::Incomplete;
    if (!current(job) || !lease.valid()) return false;
    if (check == Digest::Mismatch) {
        ESP_LOGW(kTag, "Download of %s failed verification", rec.file);
        rename(stage, bad);  // Fails while an earlier .bad exists; then the stage stays.
        return false;
    }
    // FatFs f_rename fails if the destination already exists.
    if (check != Digest::Match || rename(stage, path) != 0) return false;
    mark_stored(slot, lease.generation(), rec);
    ESP_LOGI(kTag, "Stored %s", rec.file);
    return true;
}

// ---------------------------------------------------------------------------
// Worker
// ---------------------------------------------------------------------------
// Synthesized square-wave chime (~0.32 s at 500 Hz).
bool chime(Output &out, const Job &job)
{
    if (!current(job) || late(job)) return false;
    ESP_LOGI(kTag, "Playing the chime");
    if (!out.start(kWavRate)) return false;
    publish(MediaState::Playing);
    int16_t tone[256];
    for (int i = 0; i < 256; ++i) tone[i] = (i % 32 < 16 ? 1700 : -1700);
    for (int i = 0; i < 20 && current(job); ++i) if (!out.write(tone, 256, 1)) return false;
    return out.drain(job);
}

// A recording from a copy verified on this mount. sync() runs on this task,
// so the stored pairs cannot change while they are read.
bool play_stored(const AdhanRecording &rec, Output &out, const Job &job)
{
    char relative[kAdhanCardPathCapacity];
    if (!adhan_card_path(relative, sizeof(relative), rec, ".mp3")) return false;
    for (int slot = 0; slot < kSlots; ++slot) {
        if (stored_index[slot].load() != adhan_index(&rec)) continue;
        ESP_LOGI(kTag, "Playing the card copy");
        if (card_play(relative, rec.bytes, stored_card[slot].load(), true, out, job)) return true;
        if (started()) return false;
    }
    return false;
}

bool play_stream(const AdhanRecording &rec, Output &out, const Job &job)
{
    if (!current(job) || late(job) || !station_online()) return false;
    ESP_LOGI(kTag, "Streaming %u bytes", unsigned(rec.bytes));
    Reader remote;
    const int status = open_remote(remote, rec, 0, kStreamFloor, job);
    if (status != 200) {
        if (current(job)) ESP_LOGW(kTag, "Stream not opened (%d)", status);
        return false;
    }
    return play_mp3(remote, rec.bytes, false, out, job);
}

// Prayer alert. Each source either plays to the end, fails before anything
// was heard (then the next one is tried) or fails audibly (then playback
// ends: no second Adhan or chime after a partial one). Cancellation and the
// start deadline also end it.
bool notify(const Job &job)
{
    if (muted || !volume || late(job)) return true;
    // Without card detect, confirm the mounted card or find a newly inserted
    // one before choosing a source. With card detect the state is current.
    if (!storage_info().card_detect) storage_rescan_wait(kMountWait);
    if (!current(job) || late(job)) return false;
    Output out{volume.load()};
    const auto ended = [&] { return started() || !current(job); };
    // The user's own recordings; at Fajr a Fajr file comes first.
    constexpr const char *kOwn[] = {"adhan-fajr.mp3", "adhan-fajr.wav", "adhan.mp3", "adhan.wav"};
    for (size_t i = job.fajr ? 0 : 2; i < sizeof(kOwn) / sizeof(kOwn[0]); ++i) {
        if (card_play(kOwn[i], 0, 0, i % 2 == 0, out, job)) return true;
        if (ended()) return false;
    }
    if (const AdhanRecording *rec = recording_at(job.index)) {
        if (play_stored(*rec, out, job)) return true;
        if (ended()) return false;
        if (streaming && play_stream(*rec, out, job)) return true;
        if (ended()) return false;
    }
    return chime(out, job);
}

// One-time listen from the picker at the requested volume: the verified card
// copy, else a stream. No chime substitutes for a recording that cannot play.
bool preview(const Job &job)
{
    Output out{job.gain};
    if (job.index < 0) return chime(out, job);
    const AdhanRecording *rec = adhan_recording_at(size_t(job.index));
    if (!rec) return false;
    if (play_stored(*rec, out, job)) return true;
    return !started() && play_stream(*rec, out, job);
}

void worker(void *)
{
    // Reserve the output before any download or stream takes internal memory.
    if (!open_channel()) log_memory("I2S output not allocated at start");
    Job job{};
    unsigned failures = 0;  // Consecutive failed downloads since the last trigger
    int64_t retry_at = 0;   // Next automatic download attempt, or 0
    for (;;) {
        TickType_t wait = portMAX_DELAY;
        if (retry_at) {
            const int64_t left = retry_at - esp_timer_get_time();
            wait = left > 0 ? TickType_t(left / 1000 / portTICK_PERIOD_MS) + 1 : 0;
        }
        if (xQueueReceive(queue, &job, wait) != pdTRUE) {
            if (!retry_at || esp_timer_get_time() < retry_at) continue;
            retry_at = 0;
            if (!sync_fetch) continue;  // No longer permitted; a later trigger restarts.
            job = sync_job(true);
        }
        if (job.action == Action::Sync && sync_restart.exchange(false)) {
            failures = 0;
            retry_at = 0;
        }
        if (current(job)) {
            bool ok = true;
            switch (job.action) {
            case Action::Play:
                publish(MediaState::Idle);
                ok = notify(job);
                alert_done = job.token;
                break;
            case Action::Preview:
                publish(MediaState::Idle);
                previewing = true;
                ok = preview(job);
                previewing = false;
                preview_failed = !ok && current(job);  // Superseded is not failed.
                ++previews;
                break;
            case Action::Sync: {
                // The Adhan, then the Fajr Adhan when it is a different recording.
                const int index = selected.load(), fajr = fajr_choice();
                const AdhanRecording *targets[kSlots] = {recording_at(index),
                                                         fajr != index ? recording_at(fajr) : nullptr};
                if (!targets[0] && !targets[1]) {
                    publish(MediaState::NoSource);
                    sync_wanted = false;
                    continue;
                }
                sync_wanted = true;  // Also for a timed retry: an interrupted sync runs again.
                card_full = false;   // Reported again by the attempt that does not fit
                progress = 0;
                progress_done = progress_total = 0;
                for (const AdhanRecording *rec : targets) progress_total += rec ? rec->bytes : 0;
                bool any = false;
                const AdhanRecording *failed = nullptr;
                for (int slot = 0; slot < kSlots && current(job); ++slot) {
                    if (!targets[slot]) continue;
                    // A recording that fails is retried later; the other still runs now.
                    if (sync(slot, *targets[slot], job)) any = true;
                    else if (!failed) failed = targets[slot];
                    progress_done += targets[slot]->bytes;
                }
                ok = !failed && current(job);
                if (any) storage_refresh_capacity();
                if (ok) {
                    failures = 0;
                } else if (current(job) && job.fetch && storage_info().ready) {
                    constexpr size_t steps = sizeof(kRetryUs) / sizeof(kRetryUs[0]);
                    retry_at = esp_timer_get_time() + kRetryUs[std::min<size_t>(failures, steps - 1)];
                    ++failures;
                    ESP_LOGW(kTag, "Download of %s failed; retry %u in %lld s", failed->file, failures,
                             (long long)((retry_at - esp_timer_get_time()) / 1000000));
                }
                // Finished, successfully or not; a cancelled sync stays wanted.
                if (current(job)) sync_wanted = false;
                break;
            }
            case Action::Stop: break;
            }
            if (current(job)) publish(ok ? MediaState::Idle : MediaState::Failed);
        } else if (job.action == Action::Play) {
            alert_done = job.token;  // Superseded before it started
        }
        if (sync_wanted && uxQueueMessagesWaiting(queue) == 0) {
            const Job again = sync_job(sync_fetch.load());
            xQueueSend(queue, &again, 0);
        }
    }
}
}
void media_start()
{
    if (esp_mp3_dec_register() != ESP_AUDIO_ERR_OK) ESP_LOGE(kTag, "MP3 decoder registration failed");
    queue = xQueueCreate(1, sizeof(Job));
    if (!queue || xTaskCreate(worker, "media", kMediaStack, nullptr, 3, &worker_task) != pdPASS) {
        if (queue) vQueueDelete(queue);
        queue = nullptr;
        publish(MediaState::Failed);
    }
}
void media_configure(const Preferences &p)
{
    muted = p.muted; volume = p.volume; streaming = p.streaming; downloads = p.downloads;
    selected = adhan_index(adhan_find(p.adhan));
    selected_fajr = adhan_index(adhan_find(p.fajr_adhan));
    submit(Action::Stop);
}
void media_alert(bool fajr)
{
    // The recording is chosen now; a later change of selection cancels the job.
    if (!muted && volume) alert_token = submit(Action::Play, fajr ? fajr_choice() : selected.load(), 0, fajr);
}
void media_sync(bool fetch)
{
    if (!queue) return;
    sync_fetch = fetch;
    sync_wanted = true;
    sync_restart = true;
    // Waits behind playback and never interrupts a prayer. While another job
    // is queued, the worker starts the sync after that job.
    const Job job = sync_job(fetch);
    xQueueSend(queue, &job, 0);
}
void media_preview(const char *file, uint8_t level)
{
    if (!queue) return;
    const unsigned latest = generation.load();
    if (latest == alert_token.load() && alert_done.load() != latest) return;  // A prayer alert is queued or playing.
    const AdhanRecording *rec = adhan_find(file);
    if (file && file[0] && !rec) return;
    preview_token = submit(Action::Preview, adhan_index(rec), level);
}
void media_stop_preview()
{
    if (queue && generation.load() == preview_token.load()) submit(Action::Stop);
}
void media_stop() { submit(Action::Stop); }
unsigned media_stack_headroom()
{
    return worker_task ? unsigned(uxTaskGetStackHighWaterMark(worker_task)) : 0u;
}
}
#else
namespace nuros {
// RELAY and UNKNOWN boards have no audio path. The storage manager mounts the
// card and reports its capacity; nothing else touches it here.
void media_start() {}
void media_configure(const Preferences &) {}
void media_alert(bool) {}
void media_sync(bool) {}
void media_preview(const char *, uint8_t) {}
void media_stop_preview() {}
void media_stop() {}
unsigned media_stack_headroom() { return 0; }
}
#endif
