#include "sd_card.h"

#include <atomic>
#include <cerrno>
#include <cstring>
#include <unistd.h>
#include "board/pins.h"
#include "board/spi_bus.h"
#include "diskio_impl.h"
#include "driver/gpio.h"
#include "driver/sdspi_host.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "ff.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

ESP_EVENT_DEFINE_BASE(NUROS_STORAGE_EVENT);

namespace nuros {
namespace {

constexpr char kTag[] = "storage";
constexpr uint32_t kStack = 5120;
// Below the media worker (3) and the controller (4); pinned away from the UI
// core, so a slow card cannot delay audio, rendering or the clock.
constexpr UBaseType_t kPriority = 2;
constexpr size_t kMaxFiles = 4;
constexpr int kCardKhz = 10000;
constexpr TickType_t kIoBusWait = pdMS_TO_TICKS(1000);
constexpr TickType_t kInitBusWait = pdMS_TO_TICKS(2000);
constexpr TickType_t kProbeBusWait = pdMS_TO_TICKS(100);
constexpr TickType_t kDrainWait = pdMS_TO_TICKS(2000);
constexpr TickType_t kDebounce = pdMS_TO_TICKS(CONFIG_NUROS_SD_DEBOUNCE_MS);
constexpr TickType_t kProbeInterval = pdMS_TO_TICKS(CONFIG_NUROS_SD_PROBE_INTERVAL_MS);
constexpr TickType_t kInsertPoll = pdMS_TO_TICKS(CONFIG_NUROS_SD_INSERT_POLL_MS);
constexpr TickType_t kDetectPoll = pdMS_TO_TICKS(250);

// Request bits accumulated in `requests`; each request also gives the task
// notification that the card-detect ISR uses.
constexpr uint32_t kRescan = 1, kProbe = 2, kCapacity = 4, kDrained = 8, kFormat = 16;
// f_mkfs work buffer: larger buffers write the FAT in fewer, longer transfers.
constexpr size_t kFormatBuffer = 8192, kFormatBufferMin = 4096;
constexpr EventBits_t kReadyBit = BIT0, kIdleBit = BIT1;

#ifdef NUROS_SD_CD
constexpr bool kDetect = true;
#else
constexpr bool kDetect = false;
#endif

std::atomic<TaskHandle_t> task{};
std::atomic<uint32_t> requests{};
// Diskio gate: closed while unmounted and immediately on revocation.
std::atomic<bool> io_open{};
// While formatting, every transfer re-checks the card-detect switch, so a
// removal aborts f_mkfs at the next sector instead of after bus timeouts.
std::atomic<bool> formatting{};
std::atomic<uint32_t> format_token{};
StaticEventGroup_t group_storage;
EventGroupHandle_t group;
StaticSemaphore_t drained_storage;
SemaphoreHandle_t drained;

portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
StorageInfo info;    // Guarded by lock
unsigned holders;    // Guarded by lock

// Owned by the manager task. Diskio reads `card` only with the gate open and
// the bus mutex held; the manager changes it only with the gate closed.
sdmmc_card_t card;
sdspi_dev_handle_t device;
bool device_attached;
BYTE pdrv = FF_DRV_NOT_USED;
char drive[3];
bool registered;        // Diskio and VFS registered for kStorageRoot
bool unmount_pending;   // Volume revoked, waiting for the last lease
bool mount_refused;     // A mount was refused while unmount_pending
bool detect_polled;     // Card-detect interrupt unavailable; sample instead
esp_err_t init_error;   // Latest card initialization result, for quiet checks
// Identity of the card whose FAT volume failed to mount; a format request
// is executed only for this physical card.
sdmmc_cid_t failed_cid;
bool failed_cid_valid;
SdState stable = SdState::NoCard;

class Bus {
public:
    explicit Bus(TickType_t wait) : held_(board_spi_bus_take(wait)) {}
    ~Bus() { if (held_) board_spi_bus_give(); }
    Bus(const Bus &) = delete;
    Bus &operator=(const Bus &) = delete;
    explicit operator bool() const { return held_; }

private:
    bool held_;
};

void request(uint32_t bits)
{
    const TaskHandle_t target = task.load();
    if (!target) return;
    // Order matters for storage_rescan_wait(): publish the bits before
    // clearing Idle, see the loop in run().
    requests.fetch_or(bits);
    xEventGroupClearBits(group, kIdleBit);
    xTaskNotifyGive(target);
}

unsigned holder_count()
{
    portENTER_CRITICAL(&lock);
    const unsigned count = holders;
    portEXIT_CRITICAL(&lock);
    return count;
}

void set_state(SdState state)
{
    portENTER_CRITICAL(&lock);
    info.state = state;
    portEXIT_CRITICAL(&lock);
}

const char *state_name(SdState state)
{
    switch (state) {
    case SdState::NoCard: return "no card";
    case SdState::Debouncing: return "debouncing";
    case SdState::Mounting: return "mounting";
    case SdState::Ready: return "ready";
    case SdState::Error: return "error";
    case SdState::Formatting: return "formatting";
    }
    return "?";
}

// Records a stable state and broadcasts the transition.
void settle(SdOutcome to)
{
    const SdNotice notice = sd_notice(stable, to.state);
    stable = to.state;
    portENTER_CRITICAL(&lock);
    info.state = to.state;
    info.fault = to.fault;
    if (to.state != SdState::Ready) info.total = info.free = 0;
    if (to.state == SdState::NoCard) info.card_bytes = 0;
    const StorageInfo copy = info;
    portEXIT_CRITICAL(&lock);
    if (to.state == SdState::NoCard) failed_cid_valid = false;
    if (notice == SdNotice::None) return;
    ESP_LOGI(kTag, "Card %s (fault %u)", state_name(to.state), unsigned(to.fault));
    const int32_t id = notice == SdNotice::Ready ? SD_STATE_READY
                     : notice == SdNotice::Removed ? SD_STATE_REMOVED : SD_STATE_ERROR;
    // Never block the manager on a full event queue; the state stays queryable.
    const esp_err_t err = esp_event_post(NUROS_STORAGE_EVENT, id, &copy, sizeof(copy), 0);
    if (err != ESP_OK) ESP_LOGW(kTag, "Event not posted: %s", esp_err_to_name(err));
}

// --- Card detect --------------------------------------------------------

#ifdef NUROS_SD_CD
// Disables its own interrupt so that contact bounce cannot cause an interrupt
// storm; the task re-enables it after the debounce interval.
void IRAM_ATTR on_card_detect(void *)
{
    gpio_intr_disable(NUROS_SD_CD);
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(task.load(), &woken);
    portYIELD_FROM_ISR(woken);
}

bool card_present() { return gpio_get_level(NUROS_SD_CD) == NUROS_SD_CD_PRESENT_LEVEL; }

void arm_detect()
{
    if (!detect_polled) gpio_intr_enable(NUROS_SD_CD);
}

void init_detect()
{
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << NUROS_SD_CD;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = NUROS_SD_CD_PRESENT_LEVEL == 0 ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE;
    config.pull_down_en = NUROS_SD_CD_PRESENT_LEVEL == 0 ? GPIO_PULLDOWN_DISABLE : GPIO_PULLDOWN_ENABLE;
    config.intr_type = GPIO_INTR_ANYEDGE;
    esp_err_t err = gpio_config(&config);
    // gpio_config() enables the interrupt; keep it off until the task arms it.
    gpio_intr_disable(NUROS_SD_CD);
    if (err == ESP_OK) {
        err = gpio_install_isr_service(0);
        if (err == ESP_ERR_INVALID_STATE) err = ESP_OK;  // Installed by another driver
    }
    if (err == ESP_OK) err = gpio_isr_handler_add(NUROS_SD_CD, on_card_detect, nullptr);
    if (err != ESP_OK) {
        // Fall back to sampling the switch; hot swap still works, with latency.
        detect_polled = true;
        ESP_LOGE(kTag, "Card-detect interrupt unavailable (%s); polling", esp_err_to_name(err));
    }
}
#else
bool card_present() { return true; }
void arm_detect() {}
void init_detect() {}
#endif

// --- Card interface -----------------------------------------------------

void park_cs(int level)
{
    gpio_set_level(NUROS_SD_CS, level);
    gpio_set_direction(NUROS_SD_CS, GPIO_MODE_OUTPUT);
}

void supply(bool on)
{
#ifdef NUROS_SD_POWER
    // While unpowered, a high CS would back-power the card through its
    // protection diodes and prevent a clean power-on reset.
    if (!on) park_cs(0);
    gpio_set_level(NUROS_SD_POWER, on ? NUROS_SD_POWER_ON_LEVEL : !NUROS_SD_POWER_ON_LEVEL);
    // Discharge below 0.5 V, or ramp up before the 74 initialization clocks.
    vTaskDelay(pdMS_TO_TICKS(on ? 20 : 50));
    if (on) park_cs(1);
#else
    (void)on;
#endif
}

void init_supply()
{
#ifdef NUROS_SD_POWER
    gpio_config_t config{};
    config.pin_bit_mask = 1ULL << NUROS_SD_POWER;
    config.mode = GPIO_MODE_OUTPUT;
    gpio_set_level(NUROS_SD_POWER, !NUROS_SD_POWER_ON_LEVEL);
    gpio_config(&config);
    supply(false);
#endif
}

// Removes the SDSPI device and parks CS, so the next card starts from CMD0
// with a fresh device; power-cycles it when the board has a supply switch.
// Called only with the diskio gate closed.
void reset_interface()
{
    if (device_attached) {
        // The gate is closed, so at most one in-flight transfer holds the bus
        // and it is bounded by the SDSPI timeouts.
        while (!board_spi_bus_take(kInitBusWait)) ESP_LOGW(kTag, "Waiting for the bus to reset the card");
        sdmmc_card_deinit(&card);
        // Releases the output reservation that sdspi_host_init_device() took,
        // so neither the removal nor the next initialization reports a GPIO
        // conflict. SDSPI drives CS as a plain GPIO; the pull-up keeps it high.
        gpio_reset_pin(NUROS_SD_CS);
        sdspi_host_remove_device(device);
        device_attached = false;
        park_cs(1);
        board_spi_bus_give();
    } else {
        park_cs(1);
    }
    supply(false);
}

// Probe of an initialized card. A busy bus is inconclusive and keeps the volume.
bool card_responds()
{
    if (!device_attached) return false;
    Bus bus(kProbeBusWait);
    if (!bus) return true;
    return sdmmc_get_status(&card) == ESP_OK;
}

// --- Gated diskio -------------------------------------------------------

DRESULT io_failed()
{
    // A failed transfer on a mounted volume asks for a probe, so a removal
    // without card detect is noticed at the first error.
    if (xTaskGetCurrentTaskHandle() != task.load()) request(kProbe);
    return RES_ERROR;
}

DSTATUS gate_status(BYTE) { return io_open.load() ? 0 : STA_NOINIT; }

DRESULT gated_read(BYTE, BYTE *buffer, uint32_t sector, UINT count)
{
    if (!io_open.load()) return RES_NOTRDY;
    if (formatting.load() && !card_present()) return RES_NOTRDY;
    Bus bus(kIoBusWait);
    if (!bus) return RES_ERROR;  // Surfaces as EIO; the caller decides to retry
    if (!io_open.load()) return RES_NOTRDY;
    return sdmmc_read_sectors(&card, buffer, sector, count) == ESP_OK ? RES_OK : io_failed();
}

DRESULT gated_write(BYTE, const BYTE *buffer, uint32_t sector, UINT count)
{
    if (!io_open.load()) return RES_NOTRDY;
    if (formatting.load() && !card_present()) return RES_NOTRDY;
    Bus bus(kIoBusWait);
    if (!bus) return RES_ERROR;
    if (!io_open.load()) return RES_NOTRDY;
    return sdmmc_write_sectors(&card, buffer, sector, count) == ESP_OK ? RES_OK : io_failed();
}

DRESULT gated_control(BYTE, BYTE command, void *buffer)
{
    if (!io_open.load()) return RES_NOTRDY;
    switch (command) {
    case CTRL_SYNC: return RES_OK;  // SDSPI sector writes complete before returning
    case GET_SECTOR_COUNT: *static_cast<LBA_t *>(buffer) = card.csd.capacity; return RES_OK;
    case GET_SECTOR_SIZE: *static_cast<WORD *>(buffer) = WORD(card.csd.sector_size); return RES_OK;
    default: return RES_PARERR;  // No formatting or trimming of user media
    }
}

const ff_diskio_impl_t kDiskio = {gate_status, gate_status, gated_read, gated_write, gated_control};

// --- Mount and unmount --------------------------------------------------

void set_drive()
{
    drive[0] = char('0' + pdrv);
    drive[1] = ':';
    drive[2] = 0;
}

// `quiet` is for periodic checks: a socket that does not answer is the normal
// case there, and any other failure is logged only when it changes.
SdMountResult init_card(bool quiet = false)
{
    Bus bus(kInitBusWait);
    if (!bus) return SdMountResult::Busy;
    if (board_spi_bus_attach() != ESP_OK) return SdMountResult::Busy;
    sdspi_device_config_t config = SDSPI_DEVICE_CONFIG_DEFAULT();
    config.host_id = NUROS_SPI_HOST;
    config.gpio_cs = NUROS_SD_CS;  // Card detect stays with this module, not SDSPI
    esp_err_t err = sdspi_host_init();
    if (err == ESP_OK) err = sdspi_host_init_device(&config, &device);
    if (err != ESP_OK) return err == ESP_ERR_NO_MEM ? SdMountResult::NoMemory : SdMountResult::Busy;
    device_attached = true;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = device;
    host.max_freq_khz = kCardKhz;
    memset(&card, 0, sizeof(card));
    err = sdmmc_card_init(&host, &card);
    const esp_err_t previous = init_error;
    init_error = err;
    if (err != ESP_OK) {
        if (!quiet || (err != ESP_ERR_TIMEOUT && err != previous)) {
            ESP_LOGW(kTag, "Card initialization: %s", esp_err_to_name(err));
        }
        return SdMountResult::CardFailed;
    }
    return SdMountResult::Mounted;
}

// Waits up to kDrainWait for every lease to be released.
bool drain()
{
    const TickType_t start = xTaskGetTickCount();
    for (TickType_t waited = 0; holder_count() > 0 && waited < kDrainWait;
         waited = xTaskGetTickCount() - start) {
        xSemaphoreTake(drained, kDrainWait - waited);
    }
    return holder_count() == 0;
}

void release_volume()
{
    f_mount(nullptr, drive, 0);
    esp_vfs_fat_unregister_path(kStorageRoot);
    ff_diskio_unregister(pdrv);
    pdrv = FF_DRV_NOT_USED;
    registered = false;
    unmount_pending = false;
}

// `initialized`: a quiet check has already initialized the card.
SdMountResult mount(bool initialized)
{
    SdMountResult result = SdMountResult::Mounted;
    if (!initialized) {
        if (unmount_pending) {
            if (!drain()) {
                // Retried once when the last lease goes, see finish_deferred_unmount().
                mount_refused = true;
                return SdMountResult::Busy;
            }
            release_volume();
        }
        supply(true);
        result = init_card();
    }
    if (result == SdMountResult::Mounted && kDetect && !card_present()) result = SdMountResult::Absent;
    if (result == SdMountResult::Mounted && ff_diskio_get_drive(&pdrv) != ESP_OK) result = SdMountResult::NoMemory;
    if (result != SdMountResult::Mounted) {
        reset_interface();
        return result;
    }
    const uint64_t card_bytes = uint64_t(card.csd.capacity) * uint64_t(card.csd.sector_size);
    portENTER_CRITICAL(&lock);
    info.card_bytes = card_bytes;
    portEXIT_CRITICAL(&lock);
    set_drive();
    io_open = true;
    ff_diskio_register(pdrv, &kDiskio);
    esp_vfs_fat_conf_t conf{};
    conf.base_path = kStorageRoot;
    conf.fat_drive = drive;
    conf.max_files = kMaxFiles;
    FATFS *fs = nullptr;
    const esp_err_t err = esp_vfs_fat_register(&conf, &fs);
    if (err != ESP_OK) {
        io_open = false;
        ff_diskio_unregister(pdrv);
        pdrv = FF_DRV_NOT_USED;
        reset_interface();
        return err == ESP_ERR_NO_MEM ? SdMountResult::NoMemory : SdMountResult::Busy;
    }
    registered = true;
    // Mount immediately and never format: a foreign file system is reported,
    // not replaced.
    const FRESULT mounted = f_mount(fs, drive, 1);
    if (mounted != FR_OK) {
        ESP_LOGW(kTag, "FAT mount failed (%d)", int(mounted));
        // Remember which card holds the unreadable volume (see storage_format).
        failed_cid = card.cid;
        failed_cid_valid = mounted != FR_DISK_ERR && mounted != FR_NOT_READY;
        io_open = false;
        release_volume();
        reset_interface();
        if (kDetect && !card_present()) return SdMountResult::Absent;
        if (mounted == FR_NO_FILESYSTEM) return SdMountResult::NoFilesystem;
        if (mounted == FR_DISK_ERR || mounted == FR_NOT_READY) return SdMountResult::CardFailed;
        return SdMountResult::FilesystemFailed;
    }
    // The first free-space query may scan the FAT. It runs here, before any
    // reader exists; FatFs caches the result for later queries.
    uint64_t total = 0, free = 0;
    if (esp_vfs_fat_info(kStorageRoot, &total, &free) != ESP_OK) total = free = 0;
    portENTER_CRITICAL(&lock);
    info.ready = true;
    ++info.generation;
    info.total = total;
    info.free = free;
    portEXIT_CRITICAL(&lock);
    xEventGroupSetBits(group, kReadyBit);
    ESP_LOGI(kTag, "Mounted %s, %llu MiB free of %llu MiB", card.cid.name,
             (unsigned long long)(free >> 20), (unsigned long long)(total >> 20));
    return SdMountResult::Mounted;
}

void unmount()
{
    portENTER_CRITICAL(&lock);
    info.ready = false;
    portEXIT_CRITICAL(&lock);
    xEventGroupClearBits(group, kReadyBit);
    // From here on, in-flight transfers complete and every later FatFs call
    // fails fast with FR_NOT_READY (EIO) without touching the bus.
    io_open = false;
    if (registered) {
        xSemaphoreTake(drained, 0);  // Drop a stale token
        if (drain()) {
            release_volume();
        } else {
            // A holder has not closed its files yet. Unregistering now could
            // free FatFs objects under it; finish when the last lease goes.
            unmount_pending = true;
            ESP_LOGW(kTag, "%u leases open; unmount deferred", holder_count());
        }
    }
    reset_interface();
}

void finish_deferred_unmount()
{
    if (!unmount_pending || holder_count() != 0) return;
    release_volume();
    ESP_LOGI(kTag, "Deferred unmount completed");
    // One event-driven retry of the refused mount; the policy decides.
    if (mount_refused) {
        mount_refused = false;
        request(kRescan);
    }
}

void refresh_capacity()
{
    if (!storage_ready()) return;
    uint64_t total = 0, free = 0;
    if (esp_vfs_fat_info(kStorageRoot, &total, &free) != ESP_OK) return;
    portENTER_CRITICAL(&lock);
    if (info.ready) {
        info.total = total;
        info.free = free;
    }
    portEXIT_CRITICAL(&lock);
}

// --- State machine ------------------------------------------------------

// Every evaluation of the card in the socket gets a new token, so a format
// confirmed for an earlier evaluation is rejected.
void evaluate_card(bool initialized = false)
{
    portENTER_CRITICAL(&lock);
    info.state = SdState::Mounting;
    ++info.card_token;
    portEXIT_CRITICAL(&lock);
    settle(sd_after_mount(mount(initialized), kDetect));
}

// Periodic check without card detect while nothing is mounted. The card is
// initialized without publishing Mounting, so an empty socket changes
// neither the state nor the card token; a card that answers is evaluated.
void check_socket()
{
    // A revoked volume is still registered; the next check after the last
    // lease is released mounts the card.
    if (unmount_pending) return;
    supply(true);
    const SdMountResult init = init_card(true);
    const bool same = init == SdMountResult::Mounted && failed_cid_valid &&
                      memcmp(&card.cid, &failed_cid, sizeof(card.cid)) == 0;
    const SdAction action = sd_after_check(stable, init, failed_cid_valid, same);
    if (action == SdAction::Mount) {
        evaluate_card(true);
        return;
    }
    reset_interface();
    if (action == SdAction::Clear) settle({SdState::NoCard, SdFault::None});
}

// Data-area alignment for f_mkfs in sectors: the card's allocation unit
// (typically 4 MiB), or FatFs's default when the card does not report one.
UINT format_alignment()
{
    const uint32_t sectors = uint32_t(card.ssr.alloc_unit_kb) * 2;
    return sectors && sectors <= 0x8000 && !(sectors & (sectors - 1)) ? UINT(sectors) : 0;
}

enum class FormatResult : uint8_t { Refused, Failed, Done };

// Creates a fresh FAT volume on the card that failed to mount. FAT32 for
// cards of 2 GiB and more, FAT16 below, as in the SD Association's layout.
FormatResult format_card()
{
    supply(true);
    if (init_card() != SdMountResult::Mounted || !failed_cid_valid ||
        memcmp(&card.cid, &failed_cid, sizeof(card.cid)) != 0 || (kDetect && !card_present()) ||
        ff_diskio_get_drive(&pdrv) != ESP_OK) {
        ESP_LOGW(kTag, "Format refused: card changed or did not initialize");
        pdrv = FF_DRV_NOT_USED;
        reset_interface();
        return FormatResult::Refused;
    }
    size_t size = kFormatBuffer;
    void *work = heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!work) work = heap_caps_malloc(size = kFormatBufferMin, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    FRESULT result = FR_NOT_ENOUGH_CORE;
    if (work) {
        set_drive();
        formatting = true;
        io_open = true;
        ff_diskio_register(pdrv, &kDiskio);
        MKFS_PARM options{};
        options.fmt = FM_FAT | FM_FAT32;  // FatFs selects FAT32 from 2 GiB on
        options.n_fat = 2;
        options.align = format_alignment();
        ESP_LOGW(kTag, "Formatting %s (%llu MiB) on user request", card.cid.name,
                 (unsigned long long)((uint64_t(card.csd.capacity) * card.csd.sector_size) >> 20));
        // Bounded by the card size; every sector transfer is bounded by the
        // bus and SDSPI timeouts and aborts on removal.
        result = f_mkfs(drive, &options, work, size);
        io_open = false;
        formatting = false;
        ff_diskio_unregister(pdrv);
        heap_caps_free(work);
    }
    pdrv = FF_DRV_NOT_USED;
    reset_interface();
    if (result != FR_OK) ESP_LOGE(kTag, "Format failed (%d)", int(result));
    return result == FR_OK ? FormatResult::Done : FormatResult::Failed;
}

void handle_format(uint32_t token)
{
    const StorageInfo now = storage_info();
    bool ok = false;
    if (!sd_can_format(stable, now.fault) || token != now.card_token || unmount_pending ||
        (kDetect && !card_present())) {
        ESP_LOGW(kTag, "Format request rejected");
    } else {
        set_state(SdState::Formatting);
        const FormatResult result = format_card();
        // Evaluate the socket again: a formatted card mounts; a different
        // card is mounted or reported on its own merits.
        evaluate_card();
        ok = result == FormatResult::Done && stable == SdState::Ready;
        if (result == FormatResult::Failed && stable == SdState::Error) {
            settle({SdState::Error, SdFault::FormatFailed});
        }
    }
    portENTER_CRITICAL(&lock);
    ++info.formats;
    info.format_ok = ok;
    portEXIT_CRITICAL(&lock);
}

void handle(SdTrigger trigger, bool present)
{
    SdAction action = sd_next_action(stable, trigger, present, kDetect);
    if (action == SdAction::Probe) action = sd_after_probe(trigger, card_responds());
    switch (action) {
    case SdAction::None:
    case SdAction::Probe:
        set_state(stable);  // Leave Debouncing
        return;
    case SdAction::Clear:
        settle({SdState::NoCard, SdFault::None});
        return;
    case SdAction::Unmount:
        unmount();
        settle(sd_after_unmount(trigger, present, kDetect));
        return;
    case SdAction::Check:
        check_socket();
        return;
    case SdAction::Remount:
        unmount();
        settle({SdState::NoCard, SdFault::None});
        break;
    case SdAction::Mount:
        break;
    }
    evaluate_card();
}

void run(void *)
{
    task = xTaskGetCurrentTaskHandle();
    park_cs(1);
    init_supply();
    init_detect();
    // Arm before sampling: an edge after this point is never lost, it leaves
    // a pending notification for the loop below.
    arm_detect();
    bool present = card_present();
    handle(SdTrigger::Boot, present);
    for (;;) {
        // Idle is set only when no request is pending (see request()).
        xEventGroupSetBits(group, kIdleBit);
        if (requests.load()) xEventGroupClearBits(group, kIdleBit);
        TickType_t wait = portMAX_DELAY;
        if (!kDetect && kProbeInterval && stable == SdState::Ready) wait = kProbeInterval;
        if (!kDetect && kInsertPoll && stable != SdState::Ready) wait = kInsertPoll;
        if (detect_polled) wait = kDetectPoll;
        const uint32_t woken = ulTaskNotifyTake(pdTRUE, wait);
        const uint32_t bits = requests.exchange(0);
        if (bits & kDrained) finish_deferred_unmount();
        if (kDetect && (woken || (detect_polled && card_present() != present))) {
            // Trailing-edge debounce: wait for the contacts to settle, re-arm
            // and only then sample, so the decision uses the final level. An
            // edge after re-arming queues another pass.
            // A mounted volume keeps serving leases while the level settles.
            set_state(SdState::Debouncing);
            vTaskDelay(kDebounce);
            arm_detect();
            present = card_present();
            if (bits & kRescan) handle(SdTrigger::Rescan, present);
            else if (bits & kProbe) handle(SdTrigger::Probe, present);
            else handle(SdTrigger::Edge, present);
        } else if (bits & kRescan) {
            handle(SdTrigger::Rescan, true);
        } else if ((bits & kProbe) || (!woken && !kDetect && stable == SdState::Ready)) {
            handle(SdTrigger::Probe, true);
        } else if (!woken && !kDetect) {
            handle(SdTrigger::Poll, true);
        }
        if (bits & kFormat) handle_format(format_token.load());
        if (bits & kCapacity) refresh_capacity();
    }
}

}  // namespace

// --- Public API -----------------------------------------------------------

bool storage_start(bool display_ready)
{
    if (group) return true;
    group = xEventGroupCreateStatic(&group_storage);
    drained = xSemaphoreCreateBinaryStatic(&drained_storage);
    portENTER_CRITICAL(&lock);
    info.card_detect = kDetect;
    portEXIT_CRITICAL(&lock);
    // Shared with Wi-Fi; creating it here keeps events available offline.
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_OK && loop != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "Event loop unavailable: %s", esp_err_to_name(loop));
    }
    if (!display_ready) {
        ESP_LOGW(kTag, "SD disabled: the panel did not release the shared bus");
        return true;
    }
    const BaseType_t core = portNUM_PROCESSORS > 1 ? 1 : 0;
    if (xTaskCreatePinnedToCore(run, "storage", kStack, nullptr, kPriority, nullptr, core) != pdPASS) {
        portENTER_CRITICAL(&lock);
        info.state = SdState::Error;
        info.fault = SdFault::NoMemory;
        portEXIT_CRITICAL(&lock);
        return false;
    }
    return true;
}

StorageInfo storage_info()
{
    portENTER_CRITICAL(&lock);
    const StorageInfo copy = info;
    portEXIT_CRITICAL(&lock);
    return copy;
}

bool storage_ready()
{
    portENTER_CRITICAL(&lock);
    const bool ready = info.ready;
    portEXIT_CRITICAL(&lock);
    return ready;
}

bool storage_capacity(uint64_t &total, uint64_t &free)
{
    portENTER_CRITICAL(&lock);
    const bool ready = info.ready;
    total = ready ? info.total : 0;
    free = ready ? info.free : 0;
    portEXIT_CRITICAL(&lock);
    return ready;
}

void storage_rescan() { request(kRescan); }

bool storage_rescan_wait(TickType_t timeout)
{
    const TaskHandle_t target = task.load();
    if (!target || target == xTaskGetCurrentTaskHandle()) return storage_ready();
    request(kRescan);
    xEventGroupWaitBits(group, kIdleBit, pdFALSE, pdTRUE, timeout);
    return storage_ready();
}

void storage_refresh_capacity() { request(kCapacity); }

bool storage_format(uint32_t card_token)
{
    const StorageInfo now = storage_info();
    if (!task.load() || !sd_can_format(now.state, now.fault) || now.card_token != card_token) return false;
    format_token = card_token;
    request(kFormat);
    return true;
}

unsigned storage_stack_headroom()
{
    const TaskHandle_t target = task.load();
    return target ? unsigned(uxTaskGetStackHighWaterMark(target)) : 0u;
}

bool storage_path(char *out, size_t size, const char *relative)
{
    if (!out || !size || !relative || !*relative || *relative == '/') return false;
    for (const char *segment = relative;;) {
        const size_t length = strcspn(segment, "/");
        if (length == 0 && segment[0] == '/') return false;  // Empty segment
        if (length == 2 && segment[0] == '.' && segment[1] == '.') return false;
        if (memchr(segment, '\\', length)) return false;
        if (segment[length] == 0) break;
        segment += length + 1;
    }
    const int written = snprintf(out, size, "%s/%s", kStorageRoot, relative);
    return written > 0 && size_t(written) < size;
}

// --- StorageLease ---------------------------------------------------------

StorageLease StorageLease::acquire(TickType_t wait)
{
    StorageLease lease;
    if (!group || xTaskGetCurrentTaskHandle() == task.load()) return lease;
    const TickType_t start = xTaskGetTickCount();
    for (;;) {
        portENTER_CRITICAL(&lock);
        if (info.ready) {
            ++holders;
            lease.held_ = true;
            lease.generation_ = info.generation;
        }
        portEXIT_CRITICAL(&lock);
        const TickType_t waited = xTaskGetTickCount() - start;
        if (lease.held_ || wait == 0 || waited >= wait) return lease;
        xEventGroupWaitBits(group, kReadyBit, pdFALSE, pdTRUE, wait == portMAX_DELAY ? portMAX_DELAY : wait - waited);
    }
}

StorageLease::StorageLease(StorageLease &&other) noexcept : held_(other.held_), generation_(other.generation_)
{
    other.held_ = false;
}

StorageLease &StorageLease::operator=(StorageLease &&other) noexcept
{
    if (this != &other) {
        release();
        held_ = other.held_;
        generation_ = other.generation_;
        other.held_ = false;
    }
    return *this;
}

bool StorageLease::valid() const
{
    if (!held_) return false;
    portENTER_CRITICAL(&lock);
    const bool current = info.ready && info.generation == generation_;
    portEXIT_CRITICAL(&lock);
    return current;
}

esp_err_t StorageLease::capacity(uint64_t &total, uint64_t &free) const
{
    total = free = 0;
    if (!valid()) return ESP_ERR_INVALID_STATE;
    if (esp_vfs_fat_info(kStorageRoot, &total, &free) != ESP_OK) return ESP_FAIL;
    portENTER_CRITICAL(&lock);
    if (info.ready && info.generation == generation_) {
        info.total = total;
        info.free = free;
    }
    portEXIT_CRITICAL(&lock);
    return ESP_OK;
}

void StorageLease::release()
{
    if (!held_) return;
    held_ = false;
    portENTER_CRITICAL(&lock);
    --holders;
    const bool last = holders == 0 && !info.ready;
    portEXIT_CRITICAL(&lock);
    if (last) {
        xSemaphoreGive(drained);
        request(kDrained);
    }
}

// --- SdFile ---------------------------------------------------------------

esp_err_t SdFile::open(const char *relative, const char *mode, TickType_t wait)
{
    if (file_) return ESP_ERR_INVALID_STATE;
    char path[kStoragePathMax];
    if (!mode || !storage_path(path, sizeof(path), relative)) return ESP_ERR_INVALID_ARG;
    lease_ = StorageLease::acquire(wait);
    if (!lease_) return ESP_ERR_INVALID_STATE;
    file_ = fopen(path, mode);
    if (file_) return ESP_OK;
    const int error = errno;
    lease_.release();
    errno = error;
    if (error == ENOENT) return ESP_ERR_NOT_FOUND;
    if (error == ENOMEM || error == ENFILE || error == EMFILE) return ESP_ERR_NO_MEM;
    return ESP_FAIL;
}

esp_err_t SdFile::usable() const
{
    if (!file_) return ESP_ERR_INVALID_STATE;
    return lease_.valid() ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t SdFile::read(void *data, size_t size, size_t &done)
{
    done = 0;
    const esp_err_t err = usable();
    if (err != ESP_OK) return err;
    done = fread(data, 1, size, file_);
    return done < size && ferror(file_) ? ESP_FAIL : ESP_OK;
}

esp_err_t SdFile::write(const void *data, size_t size, Durability durability)
{
    const esp_err_t err = usable();
    if (err != ESP_OK) return err;
    if (fwrite(data, 1, size, file_) != size) return ESP_FAIL;
    return durability == Durability::Sync ? sync() : ESP_OK;
}

esp_err_t SdFile::sync()
{
    const esp_err_t err = usable();
    if (err != ESP_OK) return err;
    // fflush() moves stdio buffers into FatFs; fsync() (f_sync) writes the
    // cached sector, FAT and directory entry to the card.
    return fflush(file_) == 0 && fsync(fileno(file_)) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t SdFile::seek(long offset, int whence)
{
    const esp_err_t err = usable();
    if (err != ESP_OK) return err;
    return fseek(file_, offset, whence) == 0 ? ESP_OK : ESP_FAIL;
}

esp_err_t SdFile::close()
{
    if (!file_) return ESP_OK;
    // fclose() flushes and FatFs syncs the file. After a removal the gate makes
    // this fail fast, and the descriptor slot is still released.
    const int result = fclose(file_);
    file_ = nullptr;
    lease_.release();
    return result == 0 ? ESP_OK : ESP_FAIL;
}

}  // namespace nuros
