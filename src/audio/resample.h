#pragma once

// Sample-rate conversion for the I2S output. The amplifier runs at one fixed
// standard rate; every source (MP3 at 22.05 or 44.1 kHz, the 16 kHz WAV and
// chime) is converted to it by linear interpolation, one input sample at a
// time, without allocation. Independent of the SDK and covered by host tests.
// docs/AUDIO.md#decoding-and-output

#include <cstdint>

namespace nuros {

constexpr uint32_t kOutputRate = 48000;  // NS4168 datasheet reference rate

class Resampler {
public:
    explicit Resampler(uint32_t source_hz = kOutputRate) { reset(source_hz); }

    // Starts a new stream from silence. Sources faster than the output rate
    // are not expected (the decoder accepts at most 48 kHz); they would be
    // decimated without filtering.
    void reset(uint32_t source_hz)
    {
        step_ = source_hz ? source_hz : kOutputRate;
        phase_ = 0;
        previous_ = current_ = 0;
    }

    // Takes one input sample and calls `emit(int)` for every output sample
    // that falls between it and the previous one: output/source calls per
    // input on average, at most ceil(output/source). The position is kept as
    // an exact fraction of kOutputRate, so the ratio never drifts. The first
    // input fades in from silence.
    template <typename Emit>
    void feed(int sample, Emit &&emit)
    {
        previous_ = current_;
        current_ = sample;
        while (phase_ < kOutputRate) {
            emit(previous_ + int(int64_t(current_ - previous_) * int64_t(phase_) / int64_t(kOutputRate)));
            phase_ += step_;
        }
        phase_ -= kOutputRate;
    }

private:
    uint32_t step_;   // Source rate: input advance per output, in 1/kOutputRate
    uint32_t phase_;  // Position of the next output after `previous_`, same unit
    int previous_, current_;
};

}  // namespace nuros
