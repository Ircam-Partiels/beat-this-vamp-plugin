#include "btvp.h"
#include <algorithm>
#include <beat_this.h>
#include <cmath>
#include <ggml.h>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vamp-sdk/PluginAdapter.h>
#include <vector>

#if !defined(_WIN32)
#include <dlfcn.h>
#else
// Prevents Windows.h from defining the min and max macros that break std::min and std::max.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

std::string Btvp::toUtf8(std::filesystem::path const& path)
{
    auto const u8 = path.u8string();
    return std::string(u8.cbegin(), u8.cend());
}

// The functions of std::filesystem are used with error codes because an
// exception must not cross the C interface of the Vamp plugin.
static std::filesystem::path getContentsDir()
{
    static auto const dir = []() -> std::filesystem::path
    {
        std::error_code ec;
#if !defined(_WIN32)
        Dl_info info;
        if(dladdr(reinterpret_cast<void const*>(&getContentsDir), &info) != 0 && info.dli_fname != nullptr)
        {
            auto const path = std::filesystem::absolute(std::filesystem::path(info.dli_fname), ec);
            if(!ec)
            {
                return path.parent_path().parent_path();
            }
        }
#else
        HMODULE module = nullptr;
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPWSTR>(&getContentsDir), &module) != 0)
        {
            std::vector<wchar_t> filename(MAX_PATH);
            auto capacity = static_cast<DWORD>(filename.size());
            auto length = GetModuleFileNameW(module, filename.data(), capacity);
            while(length == capacity)
            {
                filename.resize(filename.size() * 2);
                capacity = static_cast<DWORD>(filename.size());
                length = GetModuleFileNameW(module, filename.data(), capacity);
            }
            if(length != 0)
            {
                return std::filesystem::path(filename.data()).parent_path().parent_path();
            }
        }
#endif
        return std::filesystem::current_path(ec) / "Contents";
    }();
    return dir;
}

std::filesystem::path Btvp::getModelPath()
{
    return getContentsDir() / "Resources" / "models" / BTVP_MODEL_FILE;
}

int Btvp::getNumThreads()
{
    // The synchronization of the threads exceeds the gain beyond 4 threads
    // (almost three times slower with 8 threads on an Apple M4 Max). The
    // number of threads must not exceed the number of cores because the
    // threads of ggml spin while waiting for each other.
    return static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
}

Btvp::Plugin::Plugin(float inputSampleRate, std::filesystem::path modelPath)
: Vamp::Plugin(inputSampleRate)
, mModelPath(std::move(modelPath))
{
    // The logs of ggml are only reported from the warnings.
    ggml_log_set([](enum ggml_log_level level, char const* text, [[maybe_unused]] void* userData)
                 {
                     if(level >= GGML_LOG_LEVEL_WARN && level != GGML_LOG_LEVEL_CONT)
                     {
                         std::cerr << text;
                     }
                 },
                 nullptr);
}

Btvp::Plugin::~Plugin() = default;

void Btvp::Plugin::ContextDeleter::operator()(beat_this_context* context) const
{
    beat_this_free(context);
}

bool Btvp::Plugin::initialise(size_t channels, size_t stepSize, size_t blockSize)
{
    if(channels != static_cast<size_t>(1) || stepSize != blockSize || blockSize == 0)
    {
        return false;
    }
    // The model is only loaded once (at the first initialization rather than
    // in the constructor because the hosts instantiate the plugin to list it).
    if(mContext == nullptr)
    {
        std::error_code ec;
        if(!std::filesystem::exists(mModelPath, ec))
        {
            std::cerr << "The model does not exist : " << toUtf8(mModelPath) << "\n";
        }
        else
        {
            mContext.reset(beat_this_init(toUtf8(mModelPath).c_str(), getNumThreads()));
            if(mContext == nullptr)
            {
                std::cerr << "Failed to load the model : " << toUtf8(mModelPath) << "\n";
            }
        }
    }
    mBlockSize = blockSize;
    reset();
    return mTracker != nullptr;
}

Btvp::Plugin::InputDomain Btvp::Plugin::getInputDomain() const
{
    return TimeDomain;
}

std::string Btvp::Plugin::getIdentifier() const
{
    return "beatthis";
}

std::string Btvp::Plugin::getName() const
{
    return "Beat This!";
}

std::string Btvp::Plugin::getDescription() const
{
    return "Beat and downbeat tracking using the Beat This! model (CPJKU, ISMIR 2024). "
           "The plugin analyzes the audio stream by chunks of about 30 seconds (the beats "
           "are generated with a latency of about 30 seconds) and generates the beats "
           "labelled with their bar and their position in the bar (bar.beat), with the "
           "downbeat as extra output (1 for the downbeats, 0 for the other beats). The model does not use a post-processing with a dynamic Bayesian network, "
           "hence the tempo and the meter can vary freely.";
}

std::string Btvp::Plugin::getMaker() const
{
    return "Ircam";
}

int Btvp::Plugin::getPluginVersion() const
{
    return PLUGIN_VERSION;
}

std::string Btvp::Plugin::getCopyright() const
{
    return "Beat This! by the Institute of Computational Perception, JKU Linz (MIT License). Implementation by CrispASR (MIT License). Beat This! Vamp Plugin by Pierre Guillot. Copyright 2026 Ircam. MIT License.";
}

size_t Btvp::Plugin::getPreferredBlockSize() const
{
    return static_cast<size_t>(4096);
}

size_t Btvp::Plugin::getPreferredStepSize() const
{
    return static_cast<size_t>(0);
}

Btvp::Plugin::OutputList Btvp::Plugin::getOutputDescriptors() const
{
    OutputDescriptor beats;
    beats.identifier = "beats";
    beats.name = "Beats";
    beats.description = "The beats labelled with their bar and their position in the bar as bar.beat (1.1 for the first downbeat, the beats before the first downbeat are numbered backward with the meter of the first bar in the bar 0 then in the negative bars), with the downbeat as extra output (1 for the downbeats, 0 for the other beats)";
    beats.unit = "";
    beats.hasFixedBinCount = true;
    beats.binCount = 0;
    beats.hasKnownExtents = false;
    beats.isQuantized = false;
    beats.sampleType = OutputDescriptor::SampleType::VariableSampleRate;
    beats.hasDuration = false;
    return {beats};
}

Btvp::Plugin::OutputExtraList Btvp::Plugin::getOutputExtraDescriptors(size_t outputDescriptorIndex) const
{
    OutputExtraList list;
    if(outputDescriptorIndex == 0)
    {
        OutputExtraDescriptor downbeat;
        downbeat.identifier = "downbeat";
        downbeat.name = "Downbeat";
        downbeat.description = "1 if the beat is a downbeat (the first beat of a bar), 0 otherwise";
        downbeat.unit = "";
        downbeat.hasKnownExtents = true;
        downbeat.minValue = 0.0f;
        downbeat.maxValue = 1.0f;
        downbeat.isQuantized = true;
        downbeat.quantizeStep = 1.0f;
        list.push_back(std::move(downbeat));
    }
    return list;
}

void Btvp::Plugin::setPreComputingFeatures([[maybe_unused]] FeatureSet const& fs)
{
}

int Btvp::Plugin::getSampleRate() const
{
    return static_cast<int>(std::lround(getInputSampleRate()));
}

Vamp::RealTime Btvp::Plugin::toRealTime(double seconds)
{
    return Vamp::RealTime::fromSeconds(std::max(seconds, 0.0));
}

void Btvp::Plugin::reset()
{
    mTracker.reset();
    if(mContext != nullptr)
    {
        // The model rejects the audio at another sample rate than its own
        // (22050 Hz), the tracker resamples the stream.
        mTracker = BeatTracker::create(*mContext, getSampleRate());
        if(mTracker == nullptr)
        {
            std::cerr << "Failed to allocate the beat tracker\n";
        }
    }
    mFailed = false;
    mBeats.clear();
    mNumGenerated = 0;
    mFirstDownbeatIndex.reset();
    mSecondDownbeatIndex.reset();
    mPosition = 0;
    mBar = 0;
}

Btvp::Plugin::FeatureSet Btvp::Plugin::process(float const* const* inputBuffers, [[maybe_unused]] Vamp::RealTime timestamp)
{
    FeatureSet fs;
    if(mTracker == nullptr || mFailed)
    {
        return fs;
    }
    // The beats appended before a failure are final, they are generated
    // anyway.
    if(!mTracker->process(inputBuffers[0], mBlockSize, mBeats))
    {
        std::cerr << "Failed to track the beats\n";
        mFailed = true;
    }
    generate(false, fs);
    return fs;
}

Btvp::Plugin::FeatureSet Btvp::Plugin::getRemainingFeatures()
{
    FeatureSet fs;
    if(mTracker == nullptr || mFailed)
    {
        return fs;
    }
    // The beats appended before a failure are final, they are generated
    // anyway (the stream is complete, hence all of them).
    if(!mTracker->finish(mBeats))
    {
        std::cerr << "Failed to track the beats\n";
        mFailed = true;
    }
    generate(true, fs);
    return fs;
}

void Btvp::Plugin::generate(bool final, FeatureSet& fs)
{
    for(auto index = mNumGenerated; index < mBeats.size(); ++index)
    {
        if(mBeats.at(index).downbeat)
        {
            if(!mFirstDownbeatIndex.has_value())
            {
                mFirstDownbeatIndex = index;
            }
            else if(!mSecondDownbeatIndex.has_value())
            {
                mSecondDownbeatIndex = index;
            }
        }
    }

    for(; mNumGenerated < mBeats.size(); ++mNumGenerated)
    {
        auto const index = mNumGenerated;
        // The beats before the first downbeat (anacrusis) are numbered
        // backward with the meter of the first complete bar, hence they are
        // only generated once the second downbeat is known.
        if(!final && !mSecondDownbeatIndex.has_value() && (!mFirstDownbeatIndex.has_value() || index < *mFirstDownbeatIndex))
        {
            break;
        }
        auto const firstDownbeatIndex = mFirstDownbeatIndex.value_or(mBeats.size());
        auto const firstMeter = mFirstDownbeatIndex.has_value() && mSecondDownbeatIndex.has_value() ? *mSecondDownbeatIndex - *mFirstDownbeatIndex : static_cast<size_t>(0);

        auto const& beat = mBeats.at(index);
        Feature feature;
        feature.hasTimestamp = true;
        feature.timestamp = toRealTime(beat.time);
        feature.hasDuration = false;
        if(beat.downbeat)
        {
            mPosition = 1;
            ++mBar;
        }
        else if(mPosition > 0)
        {
            ++mPosition;
        }
        // The beat is labelled with its bar and its position in the bar
        // (bar.beat). The beats before the first downbeat are numbered
        // backward with the meter of the first bar, in the bar 0 then in the
        // negative bars (for example -1.3 -1.4 0.1 0.2 0.3 0.4 1.1 in 4/4).
        // The label is empty if the meter of the first bar is unknown.
        if(mPosition > 0)
        {
            feature.label = std::to_string(mBar) + "." + std::to_string(mPosition);
        }
        else if(firstMeter > 0)
        {
            // The beat is before the first downbeat (the distance is at least 1).
            auto const distance = firstDownbeatIndex - index;
            auto const numBarsBefore = (distance - 1) / firstMeter;
            auto const position = (numBarsBefore + 1) * firstMeter - distance + 1;
            feature.label = (numBarsBefore > 0 ? "-" : "") + std::to_string(numBarsBefore) + "." + std::to_string(position);
        }
        feature.values.push_back(beat.downbeat ? 1.0f : 0.0f);
        fs[0].push_back(std::move(feature));
    }
}

#ifdef __cplusplus
extern "C"
{
#endif
    VampPluginDescriptor const* vampGetPluginDescriptor(unsigned int version, unsigned int index)
    {
        if(version < 1)
        {
            return nullptr;
        }
        switch(index)
        {
            case 0:
            {
                static Vamp::PluginAdapter<Btvp::Plugin> adaptater;
                return adaptater.getDescriptor();
            }
            default:
            {
                return nullptr;
            }
        }
    }

    IVE_EXTERN IvePluginDescriptor const* iveGetPluginDescriptor(unsigned int version, unsigned int index)
    {
        if(version < 1)
        {
            return nullptr;
        }
        switch(index)
        {
            case 0:
            {
                return Ive::PluginAdapter::getDescriptor<Btvp::Plugin>();
            }
            default:
            {
                return nullptr;
            }
        }
    }
#ifdef __cplusplus
}
#endif
