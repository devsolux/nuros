#include "media.h"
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
}
MediaInfo media_info()
{
    const StorageInfo sd = storage_info();
    MediaInfo info{activity.load(), sd.total, sd.free};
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
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/queue.h"
#include "psa/crypto.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace nuros {
namespace {
constexpr unsigned sample_rate = 16000;
constexpr uint32_t limit = 16 * 1024 * 1024;
constexpr TickType_t mount_wait = pdMS_TO_TICKS(3000);
constexpr char url[] = CONFIG_NUROS_ADHAN_URL;
constexpr char hash[] = CONFIG_NUROS_ADHAN_SHA256;
constexpr uint32_t asset_bytes = CONFIG_NUROS_ADHAN_BYTES;
std::atomic<unsigned> generation{}, volume{};
std::atomic<bool> streaming{}, downloads{}, muted{true};
enum class Action { Stop, Play, Download };
struct Job { Action action; unsigned token; int64_t deadline; };
QueueHandle_t queue;
TaskHandle_t worker_task;
bool current(const Job &job) { return job.token == generation.load(); }
void publish(MediaState state) { activity = state; }

void submit(Action action)
{
    if (!queue) return;
    Job job{action, ++generation, esp_timer_get_time() + 15000000};
    xQueueOverwrite(queue, &job);
}

bool manifest()
{
    return !strncmp(url, "https://", 8) && strlen(url) <= 512 && strlen(hash) == 64 &&
        strspn(hash, "0123456789abcdef") == 64 && asset_bytes > 44 && asset_bytes <= limit;
}
struct Reader {
    int64_t expires{};
    FILE *file{};
    esp_http_client_handle_t http{};
    ~Reader() {
        if (file) fclose(file);
        if (http) { esp_http_client_close(http); esp_http_client_cleanup(http); }
    }
    bool remote() {
        if (!manifest() || !station_online()) return false;
        expires = esp_timer_get_time() + 60000000LL + int64_t(asset_bytes) * 1000000 / (2 * sample_rate);
        esp_http_client_config_t config{};
        config.url = url;
        config.crt_bundle_attach = esp_crt_bundle_attach;
        config.timeout_ms = 2500;
        config.disable_auto_redirect = true;
        http = esp_http_client_init(&config);
        if (!http || esp_http_client_open(http, 0) != ESP_OK) return false;
        int64_t length = esp_http_client_fetch_headers(http);
        return esp_http_client_get_status_code(http) == 200 && length == asset_bytes;
    }
    bool read(void *target, size_t count, const Job &job) {
        auto *p = static_cast<char *>(target);
        while (count && current(job) && (!http || esp_timer_get_time() < expires)) {
            int n = file ? int(fread(p, 1, count, file)) : esp_http_client_read(http, p, count);
            if (n <= 0) return false;
            p += n;
            count -= n;
        }
        return count == 0;
    }
};
uint32_t le(const uint8_t *p, unsigned bytes)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < bytes; ++i) v |= uint32_t(p[i]) << (8 * i);
    return v;
}
uint32_t pcm_size(const uint8_t *h, uint32_t bytes)
{
    if (bytes < 46 || bytes > limit || memcmp(h, "RIFF", 4) || le(h+4,4) != bytes-8 ||
        memcmp(h+8, "WAVEfmt ", 8) || le(h+16,4) != 16 || le(h+20,2) != 1 ||
        le(h+22,2) != 1 || le(h+24,4) != sample_rate || le(h+28,4) != sample_rate*2 ||
        le(h+32,2) != 2 || le(h+34,2) != 16 || memcmp(h+36, "data", 4) ||
        le(h+40,4) != bytes-44 || (bytes & 1)) return 0;
    return bytes - 44;
}

struct Output {
    i2s_chan_handle_t tx{};
    bool enabled{};
    ~Output() {
        if (enabled) i2s_channel_disable(tx);
        if (tx) i2s_del_channel(tx);
    }
    bool start() {
        i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
        chan.auto_clear_after_cb = true;
        chan.dma_desc_num = 4;
        chan.dma_frame_num = 256;
        if (i2s_new_channel(&chan, &tx, nullptr) != ESP_OK) return false;
        i2s_std_config_t std_config{};
        std_config.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate);
        std_config.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
        std_config.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        std_config.gpio_cfg.bclk = NUROS_I2S_BCLK;
        std_config.gpio_cfg.ws = NUROS_I2S_WS;
        std_config.gpio_cfg.dout = NUROS_I2S_DATA;
        std_config.gpio_cfg.din = I2S_GPIO_UNUSED;
        enabled = i2s_channel_init_std_mode(tx, &std_config) == ESP_OK && i2s_channel_enable(tx) == ESP_OK;
        return enabled;
    }
    bool write(const int16_t *mono, size_t count) {
        int16_t stereo[512];
        unsigned gain = volume.load();
        for (size_t i = 0; i < count; ++i)
            stereo[2*i] = stereo[2*i+1] = int(mono[i]) * int(gain) / 100;
        size_t written;
        return i2s_channel_write(tx, stereo, count * 4, &written, 200) == ESP_OK && written == count * 4;
    }
};

bool play(Reader &reader, uint32_t bytes, Output &out, const Job &job)
{
    uint8_t header[44];
    if (!reader.read(header, sizeof(header), job)) return false;
    uint32_t left = pcm_size(header, bytes);
    if (!left || esp_timer_get_time() > job.deadline) return false;
    publish(MediaState::Playing);
    int16_t samples[256];
    while (left && current(job)) {
        const size_t n = std::min<size_t>(left, sizeof(samples));
        if (!reader.read(samples, n, job) || !out.write(samples, n / 2)) return false;
        left -= n;
    }
    if (left) return false;
    // Flush the final DMA frames with silence before dropping the channel.
    memset(samples, 0, sizeof(samples));
    for (unsigned i = 0; i < 5 && current(job); ++i) {
        if (!out.write(samples, 256)) return false;
    }
    return true;
}

using Path = char[kStoragePathMax];
bool asset_path(Path &path, const char *suffix)
{
    char relative[96];
    snprintf(relative, sizeof(relative), "nuros/%s%s", hash, suffix);
    return storage_path(path, sizeof(path), relative);
}
bool valid_digest(FILE *file, const Job &job)
{
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) return false;
    uint8_t chunk[1024], digest[32];
    uint32_t read = 0;
    while (current(job) && read < asset_bytes) {
        size_t n = fread(chunk, 1, std::min<size_t>(asset_bytes-read, sizeof(chunk)), file);
        if (!n || psa_hash_update(&op, chunk, n) != PSA_SUCCESS) break;
        read += n;
    }
    size_t size = 0;
    bool ok = read == asset_bytes && fgetc(file) == EOF && !ferror(file) &&
        psa_hash_finish(&op, digest, sizeof(digest), &size) == PSA_SUCCESS && size == sizeof(digest);
    psa_hash_abort(&op);
    constexpr char digits[] = "0123456789abcdef";
    for (size_t i = 0; ok && i < size; ++i)
        ok = digits[digest[i] >> 4] == hash[2*i] && digits[digest[i] & 15] == hash[2*i+1];
    rewind(file);
    return ok;
}
bool disk_play(const char *path, bool verify, Output &out, const Job &job)
{
    // The lease outlives the reader, so the file closes before the volume can go.
    StorageLease lease = StorageLease::acquire();
    struct stat s{};
    if (!lease || stat(path, &s) || s.st_size > limit || s.st_size < 46) return false;
    Reader r;
    r.file = fopen(path, "rb");
    return r.file && (!verify || valid_digest(r.file, job)) && play(r, s.st_size, out, job);
}
bool notify(const Job &job)
{
    if (muted || !volume || esp_timer_get_time() > job.deadline) return true;
    // Without card detect, confirm the mounted card or find a newly inserted
    // one before choosing a source. With card detect the state is current.
    if (!storage_info().card_detect) storage_rescan_wait(mount_wait);
    if (!current(job) || esp_timer_get_time() > job.deadline) return false;
    Output out;
    if (!out.start()) return false;
    Path path;
    if (storage_path(path, sizeof(path), "adhan.wav") && disk_play(path, false, out, job)) return true;
    if (manifest()) {
        if (asset_path(path, ".wav") && disk_play(path, true, out, job)) return true;
        if (current(job) && streaming && station_online() && esp_timer_get_time() <= job.deadline) {
            Reader remote;
            if (remote.remote() && play(remote, asset_bytes, out, job)) return true;
        }
    }
    // Synthesized square-wave chime (~0.32 s at 500 Hz). Cancellation or an
    // expired start deadline suppresses a late fallback.
    if (!current(job) || esp_timer_get_time() > job.deadline) return false;
    int16_t tone[256];
    for (int i = 0; i < 256; ++i) tone[i] = (i % 32 < 16 ? 1700 : -1700);
    for (int i = 0; i < 20 && current(job); ++i) if (!out.write(tone, 256)) return false;
    vTaskDelay(pdMS_TO_TICKS(65));
    return true;
}

bool provision(const Job &job)
{
    // Held for the whole transfer: removal makes valid() false and every file
    // call fail fast; leaving this scope closes the files, then the lease.
    StorageLease lease = StorageLease::acquire();
    Path path, folder, stage;
    if (!lease || !downloads || !manifest() || !asset_path(path, ".wav") || !asset_path(stage, ".part") ||
        !storage_path(folder, sizeof(folder), "nuros")) return false;
    Reader existing;
    existing.file = fopen(path, "rb");
    if (existing.file) return valid_digest(existing.file, job);
    if (mkdir(folder, 0775) != 0 && errno != EEXIST) return false;
    struct stat partial{};
    bool resume = stat(stage, &partial) == 0;
    if ((!resume && errno != ENOENT) || partial.st_size < 0 || partial.st_size > asset_bytes) return false;
    uint64_t total, free;
    if (lease.capacity(total, free) != ESP_OK ||
        free < uint64_t(asset_bytes - partial.st_size) + kStorageReserveBytes) return false;
    // The staging name is reserved for this digest. Preserve an unrelated or corrupt prefix.
    int fd = open(stage, resume ? O_RDWR : (O_RDWR | O_CREAT | O_EXCL), 0660);
    if (fd < 0) return false;
    FILE *f = fdopen(fd, "r+b");
    if (!f) { close(fd); return false; }
    bool ok = false;
    if (partial.st_size == asset_bytes) {
        ok = valid_digest(f, job);
    } else {
        Reader remote;
        if (remote.remote()) {
            publish(MediaState::Downloading);
            uint8_t chunk[1024], prior[1024];
            uint32_t offset = 0;
            while (offset < asset_bytes && current(job) && lease.valid()) {
                size_t n = std::min<size_t>(asset_bytes - offset, sizeof(chunk));
                if (!remote.read(chunk, n, job) || (!offset && !pcm_size(chunk, asset_bytes))) break;
                size_t prefix = offset < partial.st_size ?
                    std::min<size_t>(partial.st_size - offset, n) : 0;
                if (prefix && (fread(prior, 1, prefix, f) != prefix ||
                               memcmp(prior, chunk, prefix) != 0)) break;
                if (n > prefix) {
                    if (offset + prefix == partial.st_size && fseek(f, 0, SEEK_CUR)) break;
                    if (fwrite(chunk + prefix, 1, n - prefix, f) != n - prefix) break;
                }
                offset += n;
            }
            ok = offset == asset_bytes && !fflush(f) && !fsync(fd) &&
                !fseek(f, 0, SEEK_SET) && valid_digest(f, job);
        }
    }
    if (fclose(f)) ok = false;
    // FatFs f_rename fails if the destination already exists.
    return ok && current(job) && lease.valid() && rename(stage, path) == 0;
}
void worker(void *)
{
    Job job{};
    for (;;) {
        if (xQueueReceive(queue, &job, portMAX_DELAY) != pdTRUE) continue;
        if (!current(job)) continue;
        bool ok = true;
        switch (job.action) {
        case Action::Play: ok = notify(job); break;
        case Action::Download:
            if (!manifest()) { publish(MediaState::NoSource); continue; }
            ok = provision(job);
            if (ok) storage_refresh_capacity();
            break;
        case Action::Stop: break;
        }
        if (current(job)) publish(ok ? MediaState::Idle : MediaState::Failed);
    }
}
}
void media_start()
{
    queue = xQueueCreate(1, sizeof(Job));
    if (!queue || xTaskCreate(worker, "media", 10240, nullptr, 3, &worker_task) != pdPASS) {
        if (queue) vQueueDelete(queue);
        queue = nullptr;
        publish(MediaState::Failed);
    }
}
void media_configure(const Preferences &p)
{
    muted = p.muted; volume = p.volume; streaming = p.streaming; downloads = p.downloads;
    submit(Action::Stop);
}
void media_alert() { if (!muted && volume) submit(Action::Play); }
bool media_download()
{
    if (!queue || !downloads) return true;
    // Provisioning waits behind playback and never interrupts a prayer.
    Job job{Action::Download, generation.load(), 0};
    return xQueueSend(queue, &job, 0) == pdTRUE;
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
void media_alert() {}
bool media_download() { return true; }
void media_stop() {}
unsigned media_stack_headroom() { return 0; }
}
#endif
