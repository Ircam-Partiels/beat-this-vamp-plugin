#include "btvp_tracker.h"
#include <algorithm>
#include <beat_this.h>
#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>
#include <utility>

// StreamResampler (identical to the resampler of the MT3 Vamp Plugin)

namespace
{
    // The parameters and the filter of core_audio::resample_polyphase (the
    // computations are reproduced exactly so that the coefficients are
    // identical).
    constexpr int gResampleZeros = 14;
    constexpr double gResampleBeta = static_cast<double>(8.6f);
    constexpr int gResampleMaxRatio = 64;
    constexpr int64_t gResampleMaxTaps = 16 * 1024 * 1024;
    constexpr int gResampleMaxRate = 384000;
    // The input samples that are no longer needed are discarded by blocks to
    // avoid moving the buffer at each call.
    constexpr int64_t gResampleDiscardSize = 16384;
    static_assert(2 * static_cast<int64_t>(gResampleZeros) * gResampleMaxRate + 1 <= gResampleMaxTaps, "the filter of the maximum rate exceeds the maximum number of taps");
    constexpr double gPi = 3.14159265358979323846;

    double besselI0(double x)
    {
        auto sum = 1.0;
        auto term = 1.0;
        auto const xx4 = (x * x) / 4.0;
        for(int k = 1; k < 50; k++)
        {
            term *= xx4 / static_cast<double>(k * k);
            sum += term;
            if(term < sum * 1e-15)
            {
                break;
            }
        }
        return sum;
    }

    std::vector<float> buildFilter(int up, int down)
    {
        auto const maxUpDown = std::max(up, down);
        auto const halfLength = gResampleZeros * maxUpDown;
        auto const totalLength = 2 * halfLength + 1;
        auto const cutoff = 1.0 / static_cast<double>(maxUpDown);
        std::vector<float> filter(static_cast<size_t>(totalLength));
        auto const i0Beta = besselI0(gResampleBeta);
        for(int n = 0; n < totalLength; n++)
        {
            auto const k = static_cast<double>(n - halfLength);
            auto const sincArg = k * cutoff;
            auto const sinc = (k == 0.0) ? 1.0 : std::sin(gPi * sincArg) / (gPi * sincArg);
            auto const t = k / static_cast<double>(halfLength);
            auto const windowArg = gResampleBeta * std::sqrt(std::max(0.0, 1.0 - t * t));
            auto const window = besselI0(windowArg) / i0Beta;
            filter[static_cast<size_t>(n)] = static_cast<float>(sinc * window * cutoff);
        }
        return filter;
    }
} // namespace

Btvp::StreamResampler::StreamResampler(int sourceRate, int targetRate)
{
    // The rates are clamped to the supported range (the upsampling ratio is
    // limited to 64), the filter then never exceeds the maximum number of
    // taps.
    assert(targetRate > 0 && targetRate <= gResampleMaxRate);
    targetRate = std::clamp(targetRate, 1, gResampleMaxRate);
    auto const minSourceRate = (targetRate + gResampleMaxRatio - 1) / gResampleMaxRatio;
    assert(sourceRate >= minSourceRate && sourceRate <= gResampleMaxRate);
    sourceRate = std::clamp(sourceRate, minSourceRate, gResampleMaxRate);
    auto const divisor = std::gcd(sourceRate, targetRate);
    mUp = targetRate / divisor;
    mDown = sourceRate / divisor;
    if(mUp == mDown)
    {
        // The rates are identical, the samples are copied.
        return;
    }
    mFilter = buildFilter(mUp, mDown);
    mHalfLength = (static_cast<int>(mFilter.size()) - 1) / 2;
}

void Btvp::StreamResampler::process(float const* input, size_t numInput, std::vector<float>& output)
{
    if(numInput == 0)
    {
        return;
    }
    if(mUp == mDown)
    {
        output.insert(output.end(), input, input + numInput);
        return;
    }
    mInput.insert(mInput.end(), input, input + numInput);
    mNumInput += static_cast<int64_t>(numInput);
    compute(false, output);
}

void Btvp::StreamResampler::finish(std::vector<float>& output)
{
    if(mUp != mDown)
    {
        compute(true, output);
    }
}

void Btvp::StreamResampler::compute(bool final, std::vector<float>& output)
{
    // See core_audio::resample_polyphase: the output sample i is at the
    // position i * down of the upsampled stream, the input sample j at the
    // position j * up, and the tap of the input sample j for the output sample
    // i is (i * down - j * up) + halfLength. The taps are in [0, 2 *
    // halfLength], hence the output sample i depends on the input samples from
    // (i * down - halfLength) / up (rounded up) to (i * down + halfLength) / up
    // (rounded down). It is only computed once they are all received, unless
    // the end of the signal is known (the samples beyond are zero).
    auto const up = static_cast<int64_t>(mUp);
    auto const down = static_cast<int64_t>(mDown);
    auto const halfLength = static_cast<int64_t>(mHalfLength);
    auto const firstInput = [&](int64_t outputIndex)
    {
        auto const offset = outputIndex * down - halfLength;
        return offset > 0 ? (offset + up - 1) / up : static_cast<int64_t>(0);
    };
    auto const numInput = mNumInput;
    auto const extent = numInput * up - (final ? 0 : halfLength);
    auto const numOutput = extent > 0 ? (extent + down - 1) / down : 0;
    while(mNumOutput < numOutput)
    {
        auto const upPosition = mNumOutput * down;
        auto const start = firstInput(mNumOutput);
        auto const end = std::min(numInput - 1, (upPosition + halfLength) / up);
        auto sum = 0.0;
        auto tap = upPosition + halfLength - start * up;
        for(auto index = start; index <= end; ++index, tap -= up)
        {
            sum += static_cast<double>(mInput[static_cast<size_t>(index - mInputOffset)]) * static_cast<double>(mFilter[static_cast<size_t>(tap)]);
        }
        output.push_back(static_cast<float>(sum * static_cast<double>(mUp)));
        ++mNumOutput;
    }

    // The next output samples only depend on the input samples from the first
    // input sample of the next output sample, the previous ones are discarded.
    auto const numUnneeded = firstInput(mNumOutput) - mInputOffset;
    assert(numUnneeded <= static_cast<int64_t>(mInput.size()));
    if(numUnneeded > gResampleDiscardSize)
    {
        mInput.erase(mInput.begin(), mInput.begin() + static_cast<std::ptrdiff_t>(numUnneeded));
        mInputOffset += numUnneeded;
    }
}

// BeatTracker

namespace
{
    constexpr int64_t gHop = BEAT_THIS_HOP;
    constexpr int64_t gHalfWindow = BEAT_THIS_N_FFT / 2;
    constexpr int64_t gBins = BEAT_THIS_MEL_BINS;
    constexpr int64_t gChunk = BEAT_THIS_CHUNK_FRAMES;
    constexpr int64_t gBorder = BEAT_THIS_BORDER_FRAMES;
    constexpr int64_t gStride = gChunk - 2 * gBorder;
    constexpr int64_t gPeakRadius = 3;
    constexpr double gFps = static_cast<double>(BEAT_THIS_FPS);
    constexpr int64_t gUnknown = std::numeric_limits<int64_t>::max();
    constexpr double gInfinity = std::numeric_limits<double>::infinity();
} // namespace

void Btvp::BeatTracker::PeakPicker::add(int64_t peak)
{
    // See bt_deduplicate_peaks: a peak is merged into the run if it is at
    // most one frame after the running mean of the run.
    auto const position = static_cast<double>(peak);
    if(hasGroup && position - mean <= 1.0)
    {
        ++count;
        mean += (position - mean) / count;
    }
    else
    {
        if(hasGroup)
        {
            runs.push_back(mean);
        }
        hasGroup = true;
        mean = position;
        count = 1;
    }
}

void Btvp::BeatTracker::PeakPicker::close(bool final)
{
    // The future peaks are at least at the frame next, the open run is closed
    // if they cannot be merged into it.
    if(hasGroup && (final || static_cast<double>(next) - mean > 1.0))
    {
        runs.push_back(mean);
        hasGroup = false;
    }
}

double Btvp::BeatTracker::PeakPicker::getLowerBound() const
{
    // The mean of a run only increases when a peak is merged.
    return hasGroup ? mean : static_cast<double>(next);
}

std::unique_ptr<Btvp::BeatTracker> Btvp::BeatTracker::create(beat_this_context& context, int sampleRate)
{
    auto const modelRate = beat_this_sample_rate(&context);
    if(modelRate <= 0)
    {
        return nullptr;
    }
    // The constructor is private (std::make_unique cannot be used).
    return std::unique_ptr<BeatTracker>(new BeatTracker(context, sampleRate, modelRate));
}

Btvp::BeatTracker::BeatTracker(beat_this_context& context, int sampleRate, int modelRate)
: mContext(context)
, mResampler(sampleRate, modelRate)
{
}

int64_t Btvp::BeatTracker::getNumInteriorFrames() const
{
    // The window of the frame t covers the samples [t * hop - 512, t * hop +
    // 512) and the reflection of the first frame uses the sample 512, hence
    // the frame t is computed as the analysis of the whole signal if the
    // sample t * hop + 512 is received.
    if(mNumSamples <= gHalfWindow)
    {
        return 0;
    }
    return (mNumSamples - 1 - gHalfWindow) / gHop + 1;
}

bool Btvp::BeatTracker::computeFrames(int64_t end, bool final)
{
    if(end <= mNumFrames)
    {
        return true;
    }
    // The segment starts at a multiple of the hop so that its frames are
    // aligned on the frames of the whole signal, before the window of the
    // first frame to compute (or at the beginning of the signal so that the
    // reflection is identical). If the end of the signal is known, the
    // segment ends at the end of the signal so that the reflection is
    // identical, otherwise after the window of the last frame to compute.
    auto const segmentStart = std::max(static_cast<int64_t>(0), mNumFrames * gHop - gHalfWindow) / gHop * gHop;
    auto const segmentEnd = final ? mNumSamples : std::min(mNumSamples, (end - 1) * gHop + gHalfWindow + 1);
    if(segmentStart < mSampleOffset || segmentEnd <= segmentStart)
    {
        std::cerr << "beat tracker: invalid audio segment\n";
        return false;
    }
    auto const numSegmentSamples = static_cast<int>(segmentEnd - segmentStart);
    auto const numSegmentFrames = beat_this_n_frames(numSegmentSamples);
    auto const firstFrame = segmentStart / gHop;
    if(firstFrame + numSegmentFrames < end)
    {
        std::cerr << "beat tracker: invalid log-mel segment\n";
        return false;
    }
    mBuffer.resize(static_cast<size_t>(numSegmentFrames * gBins));
    if(beat_this_logmel(&mContext, mSamples.data() + (segmentStart - mSampleOffset), numSegmentSamples, mBuffer.data()) != numSegmentFrames)
    {
        std::cerr << "beat tracker: failed to compute the log-mel frames\n";
        return false;
    }
    auto const* begin = mBuffer.data() + (mNumFrames - firstFrame) * gBins;
    mFrames.insert(mFrames.end(), begin, begin + (end - mNumFrames) * gBins);
    mNumFrames = end;
    return true;
}

bool Btvp::BeatTracker::runChunk(int64_t start, int64_t numFrames)
{
    // See beat_this_logits: the chunk is padded with zeros beyond the signal,
    // the border frames of its prediction are discarded and the previous
    // chunks take precedence.
    auto const total = numFrames < 0 ? gUnknown : numFrames;
    auto const low = std::max(start, static_cast<int64_t>(0));
    auto const high = std::min(start + gChunk, total);
    auto const left = std::max(static_cast<int64_t>(0), -start);
    auto const length = high - low;
    auto const right = std::max(static_cast<int64_t>(0), std::min(gBorder, start + gChunk - total));
    auto const chunkLength = left + length + right;
    if(low < mFrameOffset || high > mNumFrames || length <= 0)
    {
        std::cerr << "beat tracker: invalid chunk\n";
        return false;
    }
    mBuffer.assign(static_cast<size_t>(chunkLength * gBins), 0.0f);
    std::copy_n(mFrames.cbegin() + static_cast<std::ptrdiff_t>((low - mFrameOffset) * gBins), length * gBins, mBuffer.begin() + static_cast<std::ptrdiff_t>(left * gBins));
    std::vector<float> beat(static_cast<size_t>(chunkLength));
    std::vector<float> downbeat(static_cast<size_t>(chunkLength));
    if(beat_this_chunk_logits(&mContext, mBuffer.data(), static_cast<int>(chunkLength), beat.data(), downbeat.data()) != static_cast<int>(chunkLength))
    {
        std::cerr << "beat tracker: failed to run the model\n";
        return false;
    }
    for(int64_t index = 0; index < chunkLength - 2 * gBorder; ++index)
    {
        auto const frame = start + gBorder + index;
        if(frame < mNumLogits || frame >= total)
        {
            continue;
        }
        if(frame != mNumLogits)
        {
            std::cerr << "beat tracker: discontinuous chunks\n";
            return false;
        }
        mLogits[0].push_back(beat[static_cast<size_t>(gBorder + index)]);
        mLogits[1].push_back(downbeat[static_cast<size_t>(gBorder + index)]);
        ++mNumLogits;
    }
    return true;
}

void Btvp::BeatTracker::pickPeaks(int stream, int64_t end, int64_t numFrames)
{
    // See bt_pick_peaks: a frame is a peak if its logit is positive and equal
    // to the maximum over +/-3 frames. The frames beyond the last frame are
    // ignored if the end of the signal is known (numFrames >= 0), otherwise
    // the frame end + 2 must be available.
    auto& picker = mPeaks[stream];
    auto const& logits = mLogits[stream];
    auto const logit = [&](int64_t frame)
    {
        return logits[static_cast<size_t>(frame - mLogitOffset)];
    };
    for(auto frame = picker.next; frame < end; ++frame)
    {
        auto const value = logit(frame);
        if(!(value > 0.0f))
        {
            continue;
        }
        auto maximum = value;
        auto const last = numFrames >= 0 ? std::min(numFrames - 1, frame + gPeakRadius) : frame + gPeakRadius;
        for(auto other = std::max(static_cast<int64_t>(0), frame - gPeakRadius); other <= last; ++other)
        {
            maximum = std::max(maximum, logit(other));
        }
        if(value == maximum)
        {
            picker.add(frame);
        }
    }
    picker.next = std::max(picker.next, end);
}

void Btvp::BeatTracker::postProcess(bool final, int64_t numFrames, std::vector<Beat>& beats)
{
    // The peaks
    auto const end = final ? numFrames : mNumLogits - gPeakRadius;
    for(int stream = 0; stream < 2; ++stream)
    {
        pickPeaks(stream, end, final ? numFrames : -1);
        mPeaks[stream].close(final);
    }
    for(auto const run : mPeaks[0].runs)
    {
        mBeatTimes.push_back(run / gFps);
    }
    mPeaks[0].runs.clear();
    for(auto const run : mPeaks[1].runs)
    {
        mPendingDownbeats.push_back(run / gFps);
    }
    mPeaks[1].runs.clear();

    // See beat_this_events_from_logits: each downbeat is snapped to its
    // nearest beat (the first one if two beats are at the same distance). The
    // snapping is decided if no future beat can be strictly closer.
    auto const beatLowerBound = final ? gInfinity : mPeaks[0].getLowerBound() / gFps;
    size_t numSnapped = 0;
    for(; numSnapped < mPendingDownbeats.size(); ++numSnapped)
    {
        auto const downbeat = mPendingDownbeats[numSnapped];
        if(mBeatTimes.empty())
        {
            if(final)
            {
                continue;
            }
            break;
        }
        auto nearest = mBeatTimes.front();
        for(auto const beat : mBeatTimes)
        {
            if(std::fabs(beat - downbeat) < std::fabs(nearest - downbeat))
            {
                nearest = beat;
            }
        }
        if(!final && !(beatLowerBound - downbeat >= std::fabs(nearest - downbeat)))
        {
            break;
        }
        mSnappedDownbeats.insert(nearest);
    }
    mPendingDownbeats.erase(mPendingDownbeats.begin(), mPendingDownbeats.begin() + static_cast<std::ptrdiff_t>(numSnapped));

    // A beat is final if all the downbeats that can be snapped to it are
    // snapped: the remaining downbeats are after the next beat (that is
    // strictly closer, the beats are at least one frame apart).
    auto const downbeatLowerBound = final ? gInfinity : (mPendingDownbeats.empty() ? mPeaks[1].getLowerBound() / gFps : mPendingDownbeats.front());
    for(; mNumBeats < mBeatTimes.size(); ++mNumBeats)
    {
        auto const time = mBeatTimes[mNumBeats];
        if(!final && (mNumBeats + 1 >= mBeatTimes.size() || !(downbeatLowerBound > mBeatTimes[mNumBeats + 1])))
        {
            break;
        }
        // The times are returned in single precision by beat_this_track.
        beats.push_back({static_cast<double>(static_cast<float>(time)), mSnappedDownbeats.count(time) > 0});
    }
}

void Btvp::BeatTracker::trim()
{
    // The samples needed by the windows of the next frames
    auto const firstSample = std::max(static_cast<int64_t>(0), mNumFrames * gHop - gHalfWindow) / gHop * gHop;
    if(firstSample > mSampleOffset)
    {
        auto const count = std::min(firstSample - mSampleOffset, static_cast<int64_t>(mSamples.size()));
        mSamples.erase(mSamples.begin(), mSamples.begin() + static_cast<std::ptrdiff_t>(count));
        mSampleOffset += count;
    }
    // The frames needed by the next regular chunk and by the last chunk (that
    // ends at the end of the signal, hence after the last computed frame)
    auto const firstFrame = std::max(static_cast<int64_t>(0), std::min(mNumChunks * gStride - gBorder, mNumFrames - (gChunk - gBorder)));
    if(firstFrame > mFrameOffset)
    {
        mFrames.erase(mFrames.begin(), mFrames.begin() + static_cast<std::ptrdiff_t>((firstFrame - mFrameOffset) * gBins));
        mFrameOffset = firstFrame;
    }
    // The logits needed by the peak picking of the next frames
    auto const firstLogit = std::max(static_cast<int64_t>(0), std::min(mPeaks[0].next, mPeaks[1].next) - gPeakRadius);
    if(firstLogit > mLogitOffset)
    {
        for(auto& logits : mLogits)
        {
            logits.erase(logits.begin(), logits.begin() + static_cast<std::ptrdiff_t>(firstLogit - mLogitOffset));
        }
        mLogitOffset = firstLogit;
    }
}

bool Btvp::BeatTracker::process(float const* samples, size_t numSamples, std::vector<Beat>& beats)
{
    auto const previousSize = mSamples.size();
    mResampler.process(samples, numSamples, mSamples);
    mNumSamples += static_cast<int64_t>(mSamples.size() - previousSize);
    // A regular chunk covers the frames [k * stride - border, k * stride +
    // chunk - border). It is run once its frames are available: the signal
    // then has more than (k + 1) * stride frames, hence the chunk is not the
    // last one (that is aligned on the end of the signal).
    while(getNumInteriorFrames() >= mNumChunks * gStride + gChunk - gBorder)
    {
        if(!computeFrames(mNumChunks * gStride + gChunk - gBorder, false) || !runChunk(mNumChunks * gStride - gBorder, -1))
        {
            return false;
        }
        ++mNumChunks;
        postProcess(false, -1, beats);
        trim();
    }
    return true;
}

bool Btvp::BeatTracker::finish(std::vector<Beat>& beats)
{
    auto const previousSize = mSamples.size();
    mResampler.finish(mSamples);
    mNumSamples += static_cast<int64_t>(mSamples.size() - previousSize);
    if(mNumSamples <= 0)
    {
        return true;
    }
    auto const numFrames = static_cast<int64_t>(beat_this_n_frames(static_cast<int>(mNumSamples)));
    if(!computeFrames(numFrames, true))
    {
        return false;
    }
    // The remaining regular chunks (with zeros beyond the signal) and the last
    // chunk, aligned on the end of the signal if the signal is longer than
    // one stride.
    auto const numChunks = (numFrames + gStride - 1) / gStride;
    for(; mNumChunks + 1 < numChunks; ++mNumChunks)
    {
        if(!runChunk(mNumChunks * gStride - gBorder, numFrames))
        {
            return false;
        }
    }
    if(!runChunk(numFrames > gStride ? numFrames - (gChunk - gBorder) : -gBorder, numFrames))
    {
        return false;
    }
    ++mNumChunks;
    if(mNumLogits != numFrames)
    {
        std::cerr << "beat tracker: incomplete logits\n";
        return false;
    }
    postProcess(true, numFrames, beats);
    return true;
}
