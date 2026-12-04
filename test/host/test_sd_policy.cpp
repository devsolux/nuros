// microSD hot-swap decision rules.

#include "harness.h"
#include "storage/sd_policy.h"

using namespace nuros;

namespace {

struct Card {
    bool responds = true;  // CMD13 answer of an initialized card
    SdMountResult mount = SdMountResult::Mounted;
    // Quiet initialization of a periodic check without card detect.
    SdMountResult init = SdMountResult::Mounted;
    bool identified = true;  // The failed card's CID is known
    bool same = false;       // The answering card is the failed one
};

// Executes decisions the way the storage manager task does and returns the
// stable state it settles on.
SdOutcome settle(SdState stable, SdTrigger trigger, bool present, bool detect, const Card &card)
{
    SdOutcome now{stable, SdFault::None};
    switch (sd_next_action(stable, trigger, present, detect)) {
    case SdAction::None: return now;
    case SdAction::Clear: return {SdState::NoCard, SdFault::None};
    case SdAction::Mount: return sd_after_mount(card.mount, detect);
    case SdAction::Unmount: return sd_after_unmount(trigger, present, detect);
    case SdAction::Probe:
        switch (sd_after_probe(trigger, card.responds)) {
        case SdAction::None: return now;
        case SdAction::Remount: return sd_after_mount(card.mount, detect);
        default: return sd_after_unmount(trigger, present, detect);
        }
    case SdAction::Remount: return sd_after_mount(card.mount, detect);
    case SdAction::Check:
        switch (sd_after_check(stable, card.init, card.identified, card.same)) {
        case SdAction::Mount: return sd_after_mount(card.mount, detect);
        case SdAction::Clear: return {SdState::NoCard, SdFault::None};
        default: return now;
        }
    }
    return now;
}

}  // namespace

TEST_CASE(sd_boot_mounts_a_card_present_at_power_on)
{
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Boot, true, true) == SdAction::Mount);
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Boot, false, true) == SdAction::None);
    // Without card detect the boot attempt always runs.
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Boot, false, false) == SdAction::Mount);
    CHECK(settle(SdState::NoCard, SdTrigger::Boot, true, true, {}).state == SdState::Ready);
}

TEST_CASE(sd_rapid_double_toggle_settles_on_final_pin_level)
{
    const Card card{};
    // Inserted and pulled within the debounce interval: the sample after
    // re-arming reads absent, so nothing is mounted.
    CHECK(settle(SdState::NoCard, SdTrigger::Edge, false, true, card).state == SdState::NoCard);
    // Pulled and reinserted quickly while mounted: the new card does not
    // answer CMD13 and is mounted once.
    Card swapped{};
    swapped.responds = false;
    CHECK(sd_next_action(SdState::Ready, SdTrigger::Edge, true, true) == SdAction::Probe);
    CHECK(sd_after_probe(SdTrigger::Edge, false) == SdAction::Remount);
    CHECK(settle(SdState::Ready, SdTrigger::Edge, true, true, swapped).state == SdState::Ready);
    // Contact bounce on a seated card keeps the mounted volume.
    CHECK(sd_after_probe(SdTrigger::Edge, true) == SdAction::None);
    CHECK(settle(SdState::Ready, SdTrigger::Edge, true, true, card).state == SdState::Ready);
    // Removal unmounts.
    CHECK(sd_next_action(SdState::Ready, SdTrigger::Edge, false, true) == SdAction::Unmount);
    CHECK(settle(SdState::Ready, SdTrigger::Edge, false, true, card).state == SdState::NoCard);
}

TEST_CASE(sd_error_waits_for_removal_or_explicit_rescan)
{
    // Bounce or vibration on a failed card never retries the mount.
    CHECK(sd_next_action(SdState::Error, SdTrigger::Edge, true, true) == SdAction::None);
    CHECK(sd_next_action(SdState::Error, SdTrigger::Probe, true, true) == SdAction::None);
    CHECK(sd_next_action(SdState::Error, SdTrigger::Probe, true, false) == SdAction::None);
    // Removal clears the error; reinsertion then mounts.
    CHECK(sd_next_action(SdState::Error, SdTrigger::Edge, false, true) == SdAction::Clear);
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Edge, true, true) == SdAction::Mount);
    // An explicit rescan retries once.
    CHECK(sd_next_action(SdState::Error, SdTrigger::Rescan, true, true) == SdAction::Mount);
    CHECK(sd_next_action(SdState::Error, SdTrigger::Rescan, true, false) == SdAction::Mount);
}

TEST_CASE(sd_mount_failures_map_to_faults)
{
    CHECK(sd_after_mount(SdMountResult::Mounted, true).state == SdState::Ready);
    CHECK(sd_after_mount(SdMountResult::Absent, true).state == SdState::NoCard);
    const SdOutcome exfat = sd_after_mount(SdMountResult::NoFilesystem, true);
    CHECK(exfat.state == SdState::Error && exfat.fault == SdFault::NoFilesystem);
    CHECK(sd_after_mount(SdMountResult::FilesystemFailed, false).fault == SdFault::Corrupt);
    CHECK(sd_after_mount(SdMountResult::Busy, true).fault == SdFault::Bus);
    CHECK(sd_after_mount(SdMountResult::NoMemory, false).fault == SdFault::NoMemory);
    const SdOutcome dead = sd_after_mount(SdMountResult::CardFailed, true);
    CHECK(dead.state == SdState::Error && dead.fault == SdFault::CardInit);
    // Without card detect an empty socket and a dead card look the same.
    CHECK(sd_after_mount(SdMountResult::CardFailed, false).state == SdState::NoCard);
}

TEST_CASE(sd_probe_failure_never_loops)
{
    // Periodic or I/O-triggered probe failures unmount and do not remount.
    CHECK(sd_after_probe(SdTrigger::Probe, false) == SdAction::Unmount);
    const SdOutcome gone = sd_after_unmount(SdTrigger::Probe, true, false);
    CHECK(gone.state == SdState::NoCard);
    const SdOutcome faulty = sd_after_unmount(SdTrigger::Probe, true, true);
    CHECK(faulty.state == SdState::Error && faulty.fault == SdFault::Io);
    // Once unmounted, further probes are ignored until a rescan or an edge.
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Probe, true, false) == SdAction::None);
    CHECK(sd_next_action(SdState::Error, SdTrigger::Probe, true, true) == SdAction::None);
}

TEST_CASE(sd_rescan_without_card_detect)
{
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Rescan, false, false) == SdAction::Mount);
    CHECK(sd_next_action(SdState::Ready, SdTrigger::Rescan, false, false) == SdAction::Probe);
    Card swapped{};
    swapped.responds = false;
    CHECK(settle(SdState::Ready, SdTrigger::Rescan, true, false, swapped).state == SdState::Ready);
    Card empty{};
    empty.responds = false;
    empty.mount = SdMountResult::CardFailed;
    CHECK(settle(SdState::Ready, SdTrigger::Rescan, true, false, empty).state == SdState::NoCard);
}

TEST_CASE(sd_poll_mounts_a_card_inserted_after_boot)
{
    // Without card detect, the periodic check mounts a card once it answers.
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Poll, true, false) == SdAction::Check);
    Card empty{};
    empty.init = SdMountResult::CardFailed;
    CHECK(settle(SdState::NoCard, SdTrigger::Poll, true, false, empty).state == SdState::NoCard);
    Card busy{};
    busy.init = SdMountResult::Busy;
    CHECK(settle(SdState::NoCard, SdTrigger::Poll, true, false, busy).state == SdState::NoCard);
    Card inserted{};
    CHECK(settle(SdState::NoCard, SdTrigger::Poll, true, false, inserted).state == SdState::Ready);
    Card unformatted{};
    unformatted.mount = SdMountResult::NoFilesystem;
    const SdOutcome offer = settle(SdState::NoCard, SdTrigger::Poll, true, false, unformatted);
    CHECK(offer.state == SdState::Error && offer.fault == SdFault::NoFilesystem);
    // A mounted card is left to the status probe; card detect needs no polling.
    CHECK(sd_next_action(SdState::Ready, SdTrigger::Poll, true, false) == SdAction::None);
    CHECK(sd_next_action(SdState::NoCard, SdTrigger::Poll, true, true) == SdAction::None);
    CHECK(sd_next_action(SdState::Error, SdTrigger::Poll, true, true) == SdAction::None);
    CHECK(sd_after_check(SdState::Ready, SdMountResult::Mounted, true, false) == SdAction::None);
}

TEST_CASE(sd_poll_in_error_never_retries_the_same_card)
{
    CHECK(sd_next_action(SdState::Error, SdTrigger::Poll, true, false) == SdAction::Check);
    // Removal clears the error.
    Card removed{};
    removed.init = SdMountResult::CardFailed;
    CHECK(settle(SdState::Error, SdTrigger::Poll, true, false, removed).state == SdState::NoCard);
    // The same unreadable card keeps its error and is not mounted again.
    Card same{};
    same.same = true;
    same.mount = SdMountResult::NoFilesystem;
    CHECK(sd_after_check(SdState::Error, SdMountResult::Mounted, true, true) == SdAction::None);
    CHECK(settle(SdState::Error, SdTrigger::Poll, true, false, same).state == SdState::Error);
    // A card that cannot be compared, or an inconclusive check, also keeps it.
    CHECK(sd_after_check(SdState::Error, SdMountResult::Mounted, false, false) == SdAction::None);
    CHECK(sd_after_check(SdState::Error, SdMountResult::Busy, true, false) == SdAction::None);
    CHECK(sd_after_check(SdState::Error, SdMountResult::NoMemory, true, false) == SdAction::None);
    // A different card is evaluated.
    Card swapped{};
    CHECK(settle(SdState::Error, SdTrigger::Poll, true, false, swapped).state == SdState::Ready);
}

TEST_CASE(sd_notices_follow_stable_transitions)
{
    CHECK(sd_notice(SdState::NoCard, SdState::Ready) == SdNotice::Ready);
    CHECK(sd_notice(SdState::Ready, SdState::NoCard) == SdNotice::Removed);
    CHECK(sd_notice(SdState::Error, SdState::NoCard) == SdNotice::Removed);
    CHECK(sd_notice(SdState::NoCard, SdState::Error) == SdNotice::Error);
    CHECK(sd_notice(SdState::Ready, SdState::Error) == SdNotice::Error);
    CHECK(sd_notice(SdState::NoCard, SdState::NoCard) == SdNotice::None);
    CHECK(sd_notice(SdState::Ready, SdState::Ready) == SdNotice::None);
}

TEST_CASE(sd_format_only_for_unreadable_file_systems)
{
    CHECK(sd_can_format(SdState::Error, SdFault::NoFilesystem));
    CHECK(sd_can_format(SdState::Error, SdFault::Corrupt));
    CHECK(sd_can_format(SdState::Error, SdFault::FormatFailed));
    // Formatting cannot repair hardware, bus or memory faults.
    CHECK(!sd_can_format(SdState::Error, SdFault::CardInit));
    CHECK(!sd_can_format(SdState::Error, SdFault::Io));
    CHECK(!sd_can_format(SdState::Error, SdFault::Bus));
    CHECK(!sd_can_format(SdState::Error, SdFault::NoMemory));
    // Never a mounted, absent or busy card.
    CHECK(!sd_can_format(SdState::Ready, SdFault::None));
    CHECK(!sd_can_format(SdState::NoCard, SdFault::NoFilesystem));
    CHECK(!sd_can_format(SdState::Formatting, SdFault::NoFilesystem));
    CHECK(!sd_can_format(SdState::Mounting, SdFault::Corrupt));
    // Formatting is transient: no event, no action.
    CHECK(sd_notice(SdState::Error, SdState::Formatting) == SdNotice::None);
    CHECK(sd_next_action(SdState::Formatting, SdTrigger::Edge, true, true) == SdAction::None);
}
