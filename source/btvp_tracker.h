#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

struct beat_this_context;

namespace Btvp
{
    // Resamples a mono stream block by block with the polyphase Kaiser-windowed
    // sinc filter of CrispASR (core_audio::resample_polyphase, used by
    // crispasr_audio_resample). The filter is a FIR, hence each output sample
    // only depends on a bounded neighbourhood of input samples: an output
    // sample is computed as soon as its neighbourhood is received, with the
    // same coefficients and the same order of summation as the resampling of
    // the whole signal, so that the output of the stream is identical to the
    // output of the whole signal.
    class StreamResampler
    {
    public:
        // The rates must be positive and at most 384 kHz, and the upsampling
        // ratio at most 64 (as the resampling of CrispASR); otherwise they are
        // clamped (asserted in debug).
        StreamResampler(int sourceRate, int targetRate);

        // Appends the output samples that only depend on the received samples.
        void process(float const* input, size_t numInput, std::vector<float>& output);

        // Appends the remaining output samples (the end of the signal is
        // known, the samples beyond are zero).
        void finish(std::vector<float>& output);

    private:
        void compute(bool final, std::vector<float>& output);

        int mUp{1};   // The upsampling factor (the ratio reduced by the GCD of the rates)
        int mDown{1}; // The downsampling factor
        std::vector<float> mFilter;
        int mHalfLength{0};
        std::vector<float> mInput;
        int64_t mInputOffset{0};
        int64_t mNumInput{0};
        int64_t mNumOutput{0};
    };

    // A beat tracked by Beat This! (the time is in seconds from the beginning
    // of the stream).
    struct Beat
    {
        double time{0.0};
        bool downbeat{false};
    };

    // Tracks the beats and the downbeats of an audio stream with the Beat This!
    // model, chunk by chunk, so that the memory is bounded (about 30 seconds of
    // audio and of log-mel frames) and the beats are generated with a latency
    // of about 30 seconds. The result is identical to the analysis of the
    // whole signal with beat_this_track() (after crispasr_audio_resample):
    // - the log-mel frames are computed by beat_this_logmel() on segments of
    //   the stream that contain their complete window (the reflection at the
    //   edges of the signal is reproduced),
    // - the model is run on the same chunks as beat_this_logits() (1500
    //   frames with 6 frames of border, a stride of 1488 frames, the last
    //   chunk aligned on the end of the signal and the first chunks taking
    //   precedence), a regular chunk being run as soon as its frames are
    //   available and it is known not to be the last one,
    // - the peak picking (maxima over +/-3 frames, runs of peaks merged into
    //   their mean), the snapping of the downbeats to their nearest beat and
    //   the flags of the downbeats are decided as soon as no future frame can
    //   change them.
    class BeatTracker
    {
    public:
        // Returns nullptr if the sample rate of the model is invalid. The
        // context must remain valid during the lifetime of the tracker (and
        // must not be used by another tracker at the same time).
        static std::unique_ptr<BeatTracker> create(beat_this_context& context, int sampleRate);

        // Processes a block of samples (of any size) and appends the beats
        // that are final. Returns false if the analysis failed.
        bool process(float const* samples, size_t numSamples, std::vector<Beat>& beats);

        // Processes the end of the stream and appends the remaining beats.
        // Returns false if the analysis failed.
        bool finish(std::vector<Beat>& beats);

    private:
        BeatTracker(beat_this_context& context, int sampleRate, int modelRate);

        // The peak picking and the merging of the runs of peaks of one logit
        // stream (beat or downbeat).
        struct PeakPicker
        {
            int64_t next{0};          // The next frame to examine
            bool hasGroup{false};     // If a run of peaks is open
            double mean{0.0};         // The mean frame of the open run
            int count{0};             // The number of peaks of the open run
            std::vector<double> runs; // The closed runs (in frames)

            void add(int64_t peak);
            void close(bool final);
            // The lower bound of the frames of the future runs
            double getLowerBound() const;
        };

        int64_t getNumInteriorFrames() const;
        bool computeFrames(int64_t end, bool final);
        bool runChunk(int64_t start, int64_t numFrames);
        void pickPeaks(int stream, int64_t end, int64_t numFrames);
        void postProcess(bool final, int64_t numFrames, std::vector<Beat>& beats);
        void trim();

        beat_this_context& mContext;
        StreamResampler mResampler;

        // The resampled audio, from the sample mSampleOffset
        std::vector<float> mSamples;
        int64_t mSampleOffset{0};
        int64_t mNumSamples{0};

        // The log-mel frames, from the frame mFrameOffset
        std::vector<float> mFrames;
        int64_t mFrameOffset{0};
        int64_t mNumFrames{0};
        int64_t mNumChunks{0};

        // The beat and downbeat logits, from the frame mLogitOffset
        std::vector<float> mLogits[2];
        int64_t mLogitOffset{0};
        int64_t mNumLogits{0};

        PeakPicker mPeaks[2];
        size_t mNumBeatRuns{0};
        size_t mNumDownbeatRuns{0};
        std::vector<double> mBeatTimes;
        std::vector<double> mPendingDownbeats;
        std::set<double> mSnappedDownbeats;
        size_t mNumBeats{0};
        std::vector<float> mBuffer;
    };
} // namespace Btvp
