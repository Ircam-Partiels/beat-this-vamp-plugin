// Tests the analysis of the plugin with synthetic signals. The path of the
// downloaded model is defined by BTVP_TEST_MODEL_PATH (the test is not in the
// Vamp bundle). The tests check
// - the beats, the downbeats and the labels (bar.beat) of a drum track at 120 BPM in 4/4,
// - the labels of the beats of an anacrusis before the drum track,
// - the beats of the analysis by chunks of a stream, that must be identical to
//   the beats of the analysis of the whole signal (resampled then analyzed by
//   beat_this_track) for signals shorter than one chunk, with a padded chunk,
//   with several chunks and with different sample rates and block sizes.

#include "btvp.h"
#include <algorithm>
#include <beat_this.h>
#include <chrono>
#include <cmath>
#include <core/audio_resample.h>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    int gFailures = 0;
    auto constexpr gSampleRate = 44100.0f;
    auto constexpr gPi = 3.14159265358979323846;

    void check(bool condition, std::string const& message)
    {
        if(!condition)
        {
            std::cerr << "FAILED: " << message << "\n";
            ++gFailures;
        }
    }

    double toSeconds(Vamp::RealTime const& time)
    {
        return static_cast<double>(time.sec) + static_cast<double>(time.nsec) / 1000000000.0;
    }

    std::filesystem::path getTestModelPath()
    {
        // The path defined by CMake is UTF-8 (char8_t in C++20).
        return std::filesystem::path(u8"" BTVP_TEST_MODEL_PATH);
    }

    // Initializes the plugin, processes the signal by blocks and returns the
    // features of all the outputs.
    Vamp::Plugin::FeatureSet analyse(Vamp::Plugin& plugin, std::vector<float> const& signal, size_t blockSize = 4096)
    {
        Vamp::Plugin::FeatureSet result;
        if(!plugin.initialise(1, blockSize, blockSize))
        {
            check(false, plugin.getIdentifier() + " initializes");
            return result;
        }
        std::vector<float> block(blockSize);
        for(size_t position = 0; position < signal.size(); position += blockSize)
        {
            std::fill(block.begin(), block.end(), 0.0f);
            std::copy_n(signal.cbegin() + static_cast<std::ptrdiff_t>(position), std::min(blockSize, signal.size() - position), block.begin());
            float const* buffers[1]{block.data()};
            auto fs = plugin.process(buffers, Vamp::RealTime::frame2RealTime(static_cast<long>(position), static_cast<unsigned int>(gSampleRate)));
            for(auto& [index, features] : fs)
            {
                std::move(features.begin(), features.end(), std::back_inserter(result[index]));
            }
        }
        auto fs = plugin.getRemainingFeatures();
        for(auto& [index, features] : fs)
        {
            std::move(features.begin(), features.end(), std::back_inserter(result[index]));
        }
        return result;
    }

    // Adds a harmonic tone with an exponential decay (similar to a plucked or
    // struck string) to the signal.
    void addTone(std::vector<float>& signal, double frequency, double start, double duration, double gain)
    {
        auto const startSample = static_cast<size_t>(start * gSampleRate);
        auto const numSamples = static_cast<size_t>(duration * gSampleRate);
        for(size_t index = 0; index < numSamples && startSample + index < signal.size(); ++index)
        {
            auto const time = static_cast<double>(index) / gSampleRate;
            auto const envelope = std::exp(-3.0 * time) * std::min(1.0, time * 500.0);
            auto value = 0.0;
            for(int harmonic = 1; harmonic <= 6; ++harmonic)
            {
                value += std::sin(2.0 * gPi * frequency * harmonic * time) / static_cast<double>(harmonic * harmonic);
            }
            signal[startSample + index] += static_cast<float>(gain * envelope * value);
        }
    }

    double toFrequency(int midiNote)
    {
        return 440.0 * std::pow(2.0, (static_cast<double>(midiNote) - 69.0) / 12.0);
    }

    // Adds a noise burst with an exponential decay (deterministic pseudo-random)
    void addNoise(std::vector<float>& signal, double start, double decay, double gain, unsigned int seed)
    {
        auto const startSample = static_cast<size_t>(start * gSampleRate);
        auto const numSamples = static_cast<size_t>(decay * 5.0 * gSampleRate);
        for(size_t index = 0; index < numSamples && startSample + index < signal.size(); ++index)
        {
            seed = seed * 1664525u + 1013904223u;
            auto const noise = static_cast<double>(seed >> 8) / static_cast<double>(1u << 24) * 2.0 - 1.0;
            auto const time = static_cast<double>(index) / gSampleRate;
            signal[startSample + index] += static_cast<float>(gain * noise * std::exp(-time / decay));
        }
    }

    // A rock drum pattern at 120 BPM in 4/4 (kick on the beats 1 and 3, snare
    // on the beats 2 and 4, hi-hat on the eighth notes) with a bass line that
    // changes at each bar, starting at 0.5 second. The pattern can be preceded
    // by an intro of beats with the hi-hat and a click only (no accent, hence
    // no downbeat).
    std::vector<float> makeDrumTrack(double duration, int numIntroBeats = 0)
    {
        std::vector<float> signal(static_cast<size_t>(duration * gSampleRate), 0.0f);
        std::vector<int> const bassLine{36, 41, 43, 36};
        auto eighth = 0;
        for(auto time = 0.5; time < duration - 0.5; time += 0.25, ++eighth)
        {
            auto const seed = static_cast<unsigned int>(eighth) * 7919u;
            addNoise(signal, time, 0.01, 0.1, seed);
            if(eighth % 2 == 0)
            {
                auto const beat = eighth / 2 - numIntroBeats;
                if(beat < 0)
                {
                    addTone(signal, 1000.0, time, 0.05, 0.2);
                }
                else
                {
                    if(beat % 2 == 0)
                    {
                        addTone(signal, 55.0, time, 0.2, 0.8);
                    }
                    else
                    {
                        addNoise(signal, time, 0.05, 0.4, seed + 1u);
                        addTone(signal, 190.0, time, 0.1, 0.2);
                    }
                    addTone(signal, toFrequency(bassLine.at(static_cast<size_t>(beat / 4) % bassLine.size())), time, 0.45, 0.3);
                }
            }
        }
        return signal;
    }

    void testBeats()
    {
        Btvp::Plugin plugin(gSampleRate, getTestModelPath());
        auto const result = analyse(plugin, makeDrumTrack(20.0));
        check(result.size() <= 1 && result.count(1) == 0, "the plugin only generates the beats output");
        auto const& beats = result.count(0) > 0 ? result.at(0) : Vamp::Plugin::FeatureList{};
        auto const hasExtras = std::all_of(beats.cbegin(), beats.cend(), [](auto const& beat)
                                           {
                                               return beat.values.size() == 1 && (beat.values.at(0) == 0.0f || beat.values.at(0) == 1.0f);
                                           });
        check(hasExtras, "each beat has the downbeat extra output (0 or 1)");
        if(!hasExtras)
        {
            return;
        }
        // The downbeats are the beats whose downbeat extra output is 1.
        Vamp::Plugin::FeatureList downbeats;
        std::copy_if(beats.cbegin(), beats.cend(), std::back_inserter(downbeats), [](auto const& beat)
                     {
                         return beat.values.at(0) == 1.0f;
                     });
        std::cout << "Beats: " << beats.size() << " beats, " << downbeats.size() << " downbeats\n";
        check(beats.size() >= 36 && beats.size() <= 42, "the drum track at 120 BPM has about 39 beats (" + std::to_string(beats.size()) + ")");
        // The bars start at 0.5 second and last 2 seconds.
        check(downbeats.size() >= 8 && downbeats.size() <= 11, "the drum track has about 10 bars (" + std::to_string(downbeats.size()) + ")");
        for(size_t index = 0; index < downbeats.size(); ++index)
        {
            auto const& downbeat = downbeats.at(index);
            auto const time = toSeconds(downbeat.timestamp);
            auto const offset = std::abs(std::remainder(time - 0.5, 2.0));
            if(offset > 0.05)
            {
                check(false, "the downbeat at " + std::to_string(time) + "s is the first beat of a bar");
                break;
            }
            auto const expectedLabel = std::to_string(index + 1) + ".1";
            if(downbeat.label != expectedLabel)
            {
                check(false, "the downbeat at " + std::to_string(time) + "s is labelled " + expectedLabel + " (" + downbeat.label + ")");
                break;
            }
        }
        // The drum track is in 4/4: the beats are labelled 1.1, 1.2, 1.3, 1.4,
        // 2.1, etc. from the first downbeat.
        auto const firstDownbeat = std::find_if(beats.cbegin(), beats.cend(), [](auto const& beat)
                                                {
                                                    return beat.values.at(0) == 1.0f;
                                                });
        check(firstDownbeat != beats.cend(), "the drum track has a downbeat");
        for(auto it = firstDownbeat; it != beats.cend(); ++it)
        {
            auto const beatIndex = static_cast<size_t>(std::distance(firstDownbeat, it));
            auto const expectedLabel = std::to_string(beatIndex / 4 + 1) + "." + std::to_string(beatIndex % 4 + 1);
            if(it->label != expectedLabel)
            {
                check(false, "the beat at " + std::to_string(toSeconds(it->timestamp)) + "s is labelled " + expectedLabel + " (" + it->label + ")");
                break;
            }
        }
        // The median interval between consecutive beats is 0.5 second (120 BPM).
        if(beats.size() > 1)
        {
            std::vector<double> intervals;
            for(size_t index = 1; index < beats.size(); ++index)
            {
                intervals.push_back(toSeconds(beats.at(index).timestamp) - toSeconds(beats.at(index - 1).timestamp));
            }
            std::nth_element(intervals.begin(), intervals.begin() + static_cast<std::ptrdiff_t>(intervals.size() / 2), intervals.end());
            auto const median = intervals.at(intervals.size() / 2);
            std::cout << "Beats: median interval " << median << "s\n";
            check(std::abs(median - 0.5) < 0.02, "the median interval between the beats is 0.5 second (" + std::to_string(median) + ")");
        }
        for(auto const& beat : beats)
        {
            auto const time = toSeconds(beat.timestamp);
            auto const offset = std::abs(time - std::round(time * 2.0) / 2.0);
            if(offset > 0.05)
            {
                check(false, "the beat at " + std::to_string(time) + "s is on the grid of the drum track");
                break;
            }
        }
    }

    // The drum pattern starts after 2 beats without accent: the first downbeat
    // is at 1.5 second and the beats before are in the bar 0.
    void testAnacrusis()
    {
        Btvp::Plugin plugin(gSampleRate, getTestModelPath());
        auto const result = analyse(plugin, makeDrumTrack(20.0, 2));
        auto const& beats = result.count(0) > 0 ? result.at(0) : Vamp::Plugin::FeatureList{};
        auto const firstDownbeat = std::find_if(beats.cbegin(), beats.cend(), [](auto const& beat)
                                                {
                                                    return !beat.values.empty() && beat.values.at(0) == 1.0f;
                                                });
        if(firstDownbeat == beats.cend() || firstDownbeat == beats.cbegin())
        {
            check(false, "the drum track with an anacrusis has beats before the first downbeat");
            return;
        }
        auto const time = toSeconds(firstDownbeat->timestamp);
        std::cout << "Anacrusis: " << std::distance(beats.cbegin(), firstDownbeat) << " beats before the first downbeat at " << time << "s\n";
        check(std::abs(time - 1.5) < 0.05, "the first downbeat of the drum track with an anacrusis is at 1.5s (" + std::to_string(time) + ")");
        for(auto it = beats.cbegin(); it != firstDownbeat; ++it)
        {
            // The beats are in the bar 0 (the anacrusis is shorter than a bar).
            auto const distance = std::distance(it, firstDownbeat);
            auto const expectedLabel = "0." + std::to_string(4 - distance + 1);
            check(it->label == expectedLabel, "the beat at " + std::to_string(toSeconds(it->timestamp)) + "s before the first downbeat is labelled " + expectedLabel + " (" + it->label + ")");
        }
        check(std::prev(firstDownbeat)->label == "0.4", "the beat just before the first downbeat is labelled 0.4");
    }

    // Tracks the beats of the whole signal as CrispASR (resampling with
    // core_audio::resample_polyphase then beat_this_track).
    std::vector<Btvp::Beat> trackWholeSignal(beat_this_context* context, std::vector<float> const& signal, int sampleRate)
    {
        auto const modelRate = beat_this_sample_rate(context);
        auto const audio = core_audio::resample_polyphase(signal.data(), static_cast<int>(signal.size()), sampleRate, modelRate);
        std::vector<beat_this_event> events(static_cast<size_t>(std::max(beat_this_n_frames(static_cast<int>(audio.size())), 1)));
        auto const numEvents = beat_this_track(context, audio.data(), static_cast<int>(audio.size()), events.data(), static_cast<int>(events.size()));
        std::vector<Btvp::Beat> beats;
        for(int index = 0; index < numEvents; ++index)
        {
            beats.push_back({static_cast<double>(events.at(static_cast<size_t>(index)).time_s), events.at(static_cast<size_t>(index)).is_downbeat != 0});
        }
        return beats;
    }

    // Tracks the beats of the signal by blocks with the tracker.
    std::vector<Btvp::Beat> trackStream(beat_this_context& context, std::vector<float> const& signal, int sampleRate, size_t blockSize, size_t& numBeatsBeforeEnd)
    {
        auto const tracker = Btvp::BeatTracker::create(context, sampleRate);
        std::vector<Btvp::Beat> beats;
        if(tracker == nullptr)
        {
            check(false, "the tracker is created");
            return beats;
        }
        for(size_t position = 0; position < signal.size(); position += blockSize)
        {
            if(!tracker->process(signal.data() + position, std::min(blockSize, signal.size() - position), beats))
            {
                check(false, "the tracker processes the stream");
                return beats;
            }
        }
        numBeatsBeforeEnd = beats.size();
        check(tracker->finish(beats), "the tracker processes the end of the stream");
        return beats;
    }

    void testBeatsStreaming()
    {
        auto const path = getTestModelPath();
        std::unique_ptr<beat_this_context, decltype(&beat_this_free)> context(beat_this_init(Btvp::toUtf8(path).c_str(), Btvp::getNumThreads()), &beat_this_free);
        if(context == nullptr)
        {
            check(false, "the model " + Btvp::toUtf8(path) + " is loaded");
            return;
        }

        // The model processes chunks of 1500 frames with a stride of 1488
        // frames (441 samples per frame at 22050 Hz). The cases are: a signal
        // shorter than one chunk, a signal whose regular chunk before the last
        // one is padded with zeros (2979 frames), and a long signal (several
        // regular chunks and the last chunk aligned on the end) at 44.1 kHz
        // and 48 kHz with various block sizes.
        struct Case
        {
            std::string name;
            std::vector<float> signal;
            int sampleRate;
            size_t blockSize;
        };
        auto const decimate = [](std::vector<float> const& signal, size_t numSamples)
        {
            std::vector<float> result(numSamples, 0.0f);
            for(size_t index = 0; index < numSamples && index * 2 < signal.size(); ++index)
            {
                result[index] = signal[index * 2];
            }
            return result;
        };
        auto const longTrack = makeDrumTrack(100.0);
        std::vector<Case> cases;
        cases.push_back({"10s at 44.1kHz", makeDrumTrack(10.0), 44100, 4096});
        cases.push_back({"2979 frames at 22.05kHz", decimate(makeDrumTrack(61.0), static_cast<size_t>(2978 * 441 + 100)), 22050, 1000});
        cases.push_back({"100s at 44.1kHz", longTrack, 44100, 4096});
        cases.push_back({"100s at 44.1kHz (odd blocks)", longTrack, 44100, 777});
        // The drum track synthesized at 44.1 kHz is interpreted at 48 kHz (the
        // content does not matter for the equivalence).
        cases.push_back({"100s at 48kHz", longTrack, 48000, 2048});
        for(auto const& testCase : cases)
        {
            auto const expected = trackWholeSignal(context.get(), testCase.signal, testCase.sampleRate);
            size_t numBeatsBeforeEnd = 0;
            auto const result = trackStream(*context, testCase.signal, testCase.sampleRate, testCase.blockSize, numBeatsBeforeEnd);
            std::cout << "Beats streaming (" << testCase.name << "): " << result.size() << " beats (" << numBeatsBeforeEnd << " before the end), " << expected.size() << " expected\n";
            auto identical = result.size() == expected.size();
            for(size_t index = 0; identical && index < result.size(); ++index)
            {
                identical = result.at(index).time == expected.at(index).time && result.at(index).downbeat == expected.at(index).downbeat;
                if(!identical)
                {
                    std::cerr << "  beat " << index << ": " << result.at(index).time << " (" << result.at(index).downbeat << ") instead of " << expected.at(index).time << " (" << expected.at(index).downbeat << ")\n";
                }
            }
            check(identical, "the beats of the stream are identical to the beats of the whole signal (" + testCase.name + ")");
            if(testCase.signal.size() > static_cast<size_t>(60 * testCase.sampleRate))
            {
                check(numBeatsBeforeEnd > 0, "the beats are generated before the end of a long stream (" + testCase.name + ")");
            }
        }
    }

} // namespace

int main()
{
    // The outputs are not buffered so that the progress is reported even if
    // the test is interrupted (timeout of CTest).
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;
    auto const run = [](std::string const& name, void (*function)())
    {
        std::cout << name << "...\n";
        auto const start = std::chrono::steady_clock::now();
        function();
        auto const duration = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        std::cout << name << ": " << duration << "s\n";
    };
    std::cout << "Threads: " << Btvp::getNumThreads() << "\n";
    run("testBeats", testBeats);
    run("testAnacrusis", testAnacrusis);
    run("testBeatsStreaming", testBeatsStreaming);
    if(gFailures > 0)
    {
        std::cerr << gFailures << " test(s) failed\n";
        return 1;
    }
    std::cout << "All tests passed\n";
    return 0;
}
