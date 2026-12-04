#include "sd_policy.h"

namespace nuros {

SdAction sd_next_action(SdState stable, SdTrigger trigger, bool present, bool detect_line)
{
    if (!detect_line) present = true;  // Presence is unknown; only I/O can tell.
    switch (stable) {
    case SdState::NoCard:
        // A probe has nothing to check; a rescan or edge mounts a present card.
        if (trigger == SdTrigger::Probe) return SdAction::None;
        // Without card detect, an insertion shows only when a card answers.
        if (trigger == SdTrigger::Poll) return detect_line ? SdAction::None : SdAction::Check;
        return present ? SdAction::Mount : SdAction::None;
    case SdState::Ready:
        if (!present) return SdAction::Unmount;
        if (trigger == SdTrigger::Poll) return SdAction::None;  // Probes cover a mounted card
        // Present after an edge: contact bounce, or a swap faster than the
        // debounce interval. CMD13 tells them apart, because a newly inserted
        // card has not been initialized for SPI mode and does not respond.
        if (trigger == SdTrigger::Boot) return SdAction::None;
        return SdAction::Probe;
    case SdState::Error:
        if (!present) return SdAction::Clear;
        // No automatic retry: only an explicit request or a physical
        // removal followed by insertion starts another attempt. Without card
        // detect, a periodic check tells removal and a swap from the same card.
        if (trigger == SdTrigger::Poll) return detect_line ? SdAction::None : SdAction::Check;
        return trigger == SdTrigger::Rescan ? SdAction::Mount : SdAction::None;
    case SdState::Debouncing:
    case SdState::Mounting:
    case SdState::Formatting:
        break;
    }
    return SdAction::None;
}

SdAction sd_after_check(SdState stable, SdMountResult init, bool identified, bool same_card)
{
    switch (stable) {
    case SdState::NoCard:
        // An empty socket does not answer; a busy bus is tried again later.
        return init == SdMountResult::Mounted ? SdAction::Mount : SdAction::None;
    case SdState::Error:
        // Without card detect, an unresponsive socket reads as empty, as in
        // sd_after_mount(). A different card is evaluated on its own merits;
        // the same card, or one that cannot be compared, keeps its error, so
        // a defective card is never mounted again by the periodic check.
        if (init == SdMountResult::CardFailed) return SdAction::Clear;
        if (init == SdMountResult::Mounted && identified && !same_card) return SdAction::Mount;
        return SdAction::None;
    case SdState::Ready:
    case SdState::Debouncing:
    case SdState::Mounting:
    case SdState::Formatting:
        break;
    }
    return SdAction::None;
}

SdAction sd_after_probe(SdTrigger trigger, bool responded)
{
    if (responded) return SdAction::None;
    // A probe after an edge or a rescan means the card in the socket is not
    // the initialized one: mount it once. A periodic or I/O-triggered probe
    // failure unmounts without retrying, so a failing card cannot cause a
    // mount loop.
    return trigger == SdTrigger::Edge || trigger == SdTrigger::Rescan ? SdAction::Remount : SdAction::Unmount;
}

SdOutcome sd_after_unmount(SdTrigger trigger, bool present, bool detect_line)
{
    // With card detect, a card that is still inserted but stopped responding
    // is faulty; it stays in Error until it is removed. Without card detect a
    // silent socket is most likely empty.
    if (detect_line && present && trigger == SdTrigger::Probe) return {SdState::Error, SdFault::Io};
    return {SdState::NoCard, SdFault::None};
}

SdOutcome sd_after_mount(SdMountResult result, bool detect_line)
{
    switch (result) {
    case SdMountResult::Mounted: return {SdState::Ready, SdFault::None};
    case SdMountResult::Absent: return {SdState::NoCard, SdFault::None};
    case SdMountResult::CardFailed:
        return detect_line ? SdOutcome{SdState::Error, SdFault::CardInit} : SdOutcome{SdState::NoCard, SdFault::None};
    case SdMountResult::NoFilesystem: return {SdState::Error, SdFault::NoFilesystem};
    case SdMountResult::FilesystemFailed: return {SdState::Error, SdFault::Corrupt};
    case SdMountResult::Busy: return {SdState::Error, SdFault::Bus};
    case SdMountResult::NoMemory: return {SdState::Error, SdFault::NoMemory};
    }
    return {SdState::Error, SdFault::CardInit};
}

SdNotice sd_notice(SdState from, SdState to)
{
    if (from == to) return SdNotice::None;
    switch (to) {
    case SdState::Ready: return SdNotice::Ready;
    case SdState::Error: return SdNotice::Error;
    case SdState::NoCard:
        return from == SdState::Ready || from == SdState::Error ? SdNotice::Removed : SdNotice::None;
    case SdState::Debouncing:
    case SdState::Mounting:
    case SdState::Formatting:
        break;
    }
    return SdNotice::None;
}

bool sd_can_format(SdState state, SdFault fault)
{
    return state == SdState::Error &&
           (fault == SdFault::NoFilesystem || fault == SdFault::Corrupt || fault == SdFault::FormatFailed);
}

}  // namespace nuros
