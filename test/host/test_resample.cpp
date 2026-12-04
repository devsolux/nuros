// Sample-rate conversion to the fixed I2S output rate.

#include <cstdlib>
#include <vector>
#include "audio/resample.h"
#include "harness.h"

using namespace nuros;

namespace {

std::vector<int> convert(uint32_t source_hz, const std::vector<int> &input)
{
    Resampler resampler(source_hz);
    std::vector<int> output;
    for (int sample : input) resampler.feed(sample, [&](int out) { output.push_back(out); });
    return output;
}

// Output count after `inputs` samples, against the exact ratio.
bool count_matches(uint32_t source_hz, size_t inputs)
{
    const std::vector<int> output = convert(source_hz, std::vector<int>(inputs, 1000));
    const double expected = double(inputs) * kOutputRate / source_hz;
    return std::abs(double(output.size()) - expected) <= 2.0 + expected * 1e-4;
}

}  // namespace

TEST_CASE(resample_keeps_the_rate_of_every_source)
{
    CHECK(count_matches(16000, 16000));
    CHECK(count_matches(22050, 22050));
    CHECK(count_matches(44100, 44100));
    CHECK(count_matches(8000, 8000));
    CHECK(count_matches(48000, 48000));
}

TEST_CASE(resample_triples_16_khz_exactly)
{
    const std::vector<int> output = convert(16000, {300, 600, 900});
    CHECK(output.size() == 9);
    // Fade in from silence, then the straight line between the inputs.
    CHECK(output[0] == 0 && output[1] == 100 && output[2] == 200);
    CHECK(output[3] == 300 && output[4] == 400 && output[5] == 500);
    CHECK(output[6] == 600 && output[7] == 700 && output[8] == 800);
}

TEST_CASE(resample_passes_48_khz_through_one_sample_late)
{
    const std::vector<int> output = convert(48000, {5, -7, 32767, -32768});
    CHECK(output.size() == 4);
    CHECK(output[0] == 0 && output[1] == 5 && output[2] == -7 && output[3] == 32767);
}

TEST_CASE(resample_holds_a_constant_and_stays_in_range)
{
    std::vector<int> input(4410, 12345);
    const std::vector<int> steady = convert(44100, input);
    bool constant = true;
    for (size_t i = 4; i < steady.size(); ++i) constant = constant && steady[i] == 12345;
    CHECK(constant);

    // Full-scale square wave: interpolation never leaves the input range.
    std::vector<int> square(2205);
    for (size_t i = 0; i < square.size(); ++i) square[i] = (i / 11) % 2 ? 32767 : -32768;
    bool bounded = true;
    for (int out : convert(22050, square)) bounded = bounded && out >= -32768 && out <= 32767;
    CHECK(bounded);
}

TEST_CASE(resample_restarts_from_silence)
{
    Resampler resampler(22050);
    int last = 0;
    for (int i = 0; i < 100; ++i) resampler.feed(20000, [&](int out) { last = out; });
    CHECK(last == 20000);
    resampler.reset(16000);
    std::vector<int> output;
    resampler.feed(3000, [&](int out) { output.push_back(out); });
    CHECK(output.size() == 3 && output[0] == 0 && output[1] == 1000 && output[2] == 2000);
}
