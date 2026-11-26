#pragma once

#include "btvp_tracker.h"
#include <IvePluginAdapter.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Btvp
{
    // The models of Beat This! use UTF-8 paths while std::filesystem::path::string()
    // uses the ANSI code page on Windows (and throws for unrepresentable characters).
    std::string toUtf8(std::filesystem::path const& path);

    // Returns the path of the model embedded in the Resources/models folder of
    // the bundle (the file is defined by resource/model.txt).
    std::filesystem::path getModelPath();

    // Returns the number of threads used by the model (the number of cores up
    // to 4).
    int getNumThreads();

    // Beat and downbeat tracking with the Beat This! model. The audio stream is
    // analyzed chunk by chunk (the beats are generated with a latency of about
    // 30 seconds and the memory is bounded), with exactly the same result as
    // the analysis of the whole stream.
    class Plugin
    : public Vamp::Plugin
    , public Ive::PluginExtension
    {
    public:
        // The model path is the embedded model by default (it can be defined by
        // the tests that are not in the bundle).
        Plugin(float inputSampleRate, std::filesystem::path modelPath = getModelPath());
        ~Plugin() override;

        // Vamp::Plugin
        bool initialise(size_t channels, size_t stepSize, size_t blockSize) override;

        InputDomain getInputDomain() const override;

        std::string getIdentifier() const override;
        std::string getName() const override;
        std::string getDescription() const override;
        std::string getMaker() const override;
        int getPluginVersion() const override;
        std::string getCopyright() const override;

        size_t getPreferredBlockSize() const override;
        size_t getPreferredStepSize() const override;
        OutputList getOutputDescriptors() const override;

        void reset() override;
        FeatureSet process(float const* const* inputBuffers, Vamp::RealTime timestamp) override;
        FeatureSet getRemainingFeatures() override;

        // Ive::PluginExtension
        void setPreComputingFeatures(FeatureSet const& fs) override;
        OutputExtraList getOutputExtraDescriptors(size_t outputDescriptorIndex) const override;

    private:
        // Generates the features of the beats whose labels are known
        // (all the remaining beats if the stream is complete).
        void generate(bool final, FeatureSet& fs);

        int getSampleRate() const;
        static Vamp::RealTime toRealTime(double seconds);

        struct ContextDeleter
        {
            void operator()(beat_this_context* context) const;
        };

        std::filesystem::path const mModelPath;
        std::unique_ptr<beat_this_context, ContextDeleter> mContext;
        size_t mBlockSize{0};
        std::unique_ptr<BeatTracker> mTracker;
        bool mFailed{false};

        // The beats tracked since the beginning of the stream and the state of
        // their labelling
        std::vector<BeatTracker::Beat> mBeats;
        size_t mNumGenerated{0};
        std::optional<size_t> mFirstDownbeatIndex;
        std::optional<size_t> mSecondDownbeatIndex;
        size_t mPosition{0};
        size_t mBar{0};
    };
} // namespace Btvp
