#include "media.h"
#include "board/pins.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"
#include <atomic>
#include <cstring>

namespace nuros {
namespace {
sdmmc_card_t *card;
bool bus_ready;
bool sd_available;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
MediaInfo info{MediaState::Idle, 0, 0};
void publish(MediaState state)
{
    portENTER_CRITICAL(&lock);
    info.state = state;
    portEXIT_CRITICAL(&lock);
}
void mount_card()
{
    if (!sd_available) { publish(MediaState::NoCard); return; }
    if (card) {
        if (esp_vfs_fat_sdcard_unmount("/sd", card) != ESP_OK) { publish(MediaState::Failed); return; }
        card = nullptr;
    }
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = 10000;
    spi_bus_config_t bus{};
    bus.mosi_io_num = NUROS_SPI_MOSI;
    bus.miso_io_num = NUROS_SD_MISO;
    bus.sclk_io_num = NUROS_SPI_SCK;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.data4_io_num = bus.data5_io_num = bus.data6_io_num = bus.data7_io_num = -1;
    auto spi = static_cast<spi_host_device_t>(host.slot);
    if (!bus_ready) bus_ready = spi_bus_initialize(spi, &bus, SPI_DMA_CH_AUTO) == ESP_OK;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.host_id = spi;
    dev.gpio_cs = NUROS_SD_CS;
    esp_vfs_fat_mount_config_t config{};
    config.format_if_mount_failed = false;  // Never format user media.
    config.max_files = 3;
    uint64_t total = 0, free = 0;
    if (bus_ready && esp_vfs_fat_sdspi_mount("/sd", &host, &dev, &config, &card) == ESP_OK) {
        if (esp_vfs_fat_info("/sd", &total, &free) != ESP_OK) total = free = 0;
    }
    portENTER_CRITICAL(&lock);
    info = {card ? MediaState::Ready : MediaState::NoCard, total, free};
    portEXIT_CRITICAL(&lock);
}
}
MediaInfo media_info()
{
    portENTER_CRITICAL(&lock);
    MediaInfo copy = info;
    portEXIT_CRITICAL(&lock);
    return copy;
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
constexpr size_t reserve = 1024 * 1024;
constexpr char local_file[] = "/sd/adhan.wav";
constexpr char url[] = CONFIG_NUROS_ADHAN_URL;
constexpr char hash[] = CONFIG_NUROS_ADHAN_SHA256;
constexpr uint32_t asset_bytes = CONFIG_NUROS_ADHAN_BYTES;
std::atomic<unsigned> generation{}, volume{};
std::atomic<bool> streaming{}, downloads{}, muted{true};
enum class Action { Stop, Play, Mount, Download };
struct Job { Action action; unsigned token; int64_t deadline; };
QueueHandle_t queue;
TaskHandle_t worker_task;
bool current(const Job &job) { return job.token == generation.load(); }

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

void asset_path(char (&path)[100])
{
    snprintf(path, sizeof(path), "/sd/nuros/%s.wav", hash);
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
    struct stat s{};
    if (!card || stat(path, &s) || s.st_size > limit || s.st_size < 46) return false;
    Reader r;
    r.file = fopen(path, "rb");
    return r.file && (!verify || valid_digest(r.file, job)) && play(r, s.st_size, out, job);
}
bool notify(const Job &job)
{
    if (muted || !volume || esp_timer_get_time() > job.deadline) return true;
    if (!card || sdmmc_get_status(card) != ESP_OK) mount_card();
    if (!current(job) || esp_timer_get_time() > job.deadline) return false;
    Output out;
    if (!out.start()) return false;
    if (disk_play(local_file, false, out, job)) return true;
    if (manifest()) {
        char path[100];
        asset_path(path);
        if (disk_play(path, true, out, job)) return true;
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
    if (!card || !downloads || !manifest()) return false;
    char path[100];
    asset_path(path);
    Reader existing;
    existing.file = fopen(path, "rb");
    if (existing.file) return valid_digest(existing.file, job);
    if (mkdir("/sd/nuros", 0775) != 0 && errno != EEXIST) return false;
    char stage[100];
    snprintf(stage, sizeof(stage), "/sd/nuros/%s.part", hash);
    struct stat partial{};
    bool resume = stat(stage, &partial) == 0;
    if ((!resume && errno != ENOENT) || partial.st_size < 0 || partial.st_size > asset_bytes) return false;
    uint64_t total, free;
    if (esp_vfs_fat_info("/sd", &total, &free) != ESP_OK ||
        free < uint64_t(asset_bytes - partial.st_size) + reserve) return false;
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
            while (offset < asset_bytes && current(job)) {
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
    return ok && current(job) && rename(stage, path) == 0;
}
void worker(void *)
{
    mount_card();
    Job job{};
    for (;;) {
        if (xQueueReceive(queue, &job, portMAX_DELAY) != pdTRUE) continue;
        if (!current(job)) continue;
        bool ok = true;
        switch (job.action) {
        case Action::Play: ok = notify(job); break;
        case Action::Mount:
            mount_card();
            if (card && downloads && station_online()) media_download();
            continue;
        case Action::Download:
            if (!manifest()) { publish(MediaState::NoSource); continue; }
            ok = provision(job);
            if (ok && card) {
                uint64_t total, free;
                if (esp_vfs_fat_info("/sd", &total, &free) == ESP_OK) {
                    portENTER_CRITICAL(&lock);
                    info.total = total;
                    info.free = free;
                    portEXIT_CRITICAL(&lock);
                }
            }
            break;
        case Action::Stop: break;
        }
        if (current(job)) publish(ok ? (card ? MediaState::Ready : MediaState::NoCard) : MediaState::Failed);
    }
}
}
void media_start(bool display_ready)
{
    sd_available = display_ready;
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
void media_rescan() { submit(Action::Mount); }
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
namespace {
std::atomic<bool> scanning{};
void inspect_sd(void *)
{
    mount_card();
    scanning = false;
    vTaskDelete(nullptr);
}
}
void media_start(bool display_ready) { sd_available = display_ready; media_rescan(); }
void media_rescan()
{
    if (scanning.exchange(true)) return;
    if (xTaskCreate(inspect_sd, "sd-mount", 4096, nullptr, 2, nullptr) != pdPASS) {
        scanning = false;
        publish(MediaState::Failed);
    }
}
void media_configure(const Preferences &) {}
void media_alert() {}
bool media_download() { return true; }
void media_stop() {}
unsigned media_stack_headroom() { return 0; }
}
#endif
