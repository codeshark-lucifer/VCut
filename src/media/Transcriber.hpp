#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/Project.hpp"

namespace vcut {

struct WhisperModelInfo {
    const char* id = "";
    const char* displayName = "";
    const char* fileName = "";
    const char* url = "";
    int approxSizeMb = 0;
};

struct WhisperLangOption {
    const char* code = "";
    const char* label = "";
};

const std::vector<WhisperModelInfo>& whisperModelCatalog();
const std::vector<WhisperLangOption>& whisperLanguages();

std::string whisperModelPathForPreset(const std::string& modelsDir, int presetIdx);
std::string findBestInstalledWhisperModel(const std::string& modelsDir);
std::string whisperRuntimeInfo();

// Extracts mono 16 kHz PCM float audio from the project timeline (`clipId == 0`)
// or a single clip (`clipId != 0`). Sets `outOriginTime` to the clip/timeline start offset.
bool extractProjectAudio16kMono(const Project& project, int clipId, Time& outOriginTime,
                                std::vector<float>& outMono16k,
                                std::atomic<float>* progress = nullptr,
                                const std::atomic<bool>* cancel = nullptr,
                                std::string* error = nullptr);

struct TranscribeOptions {
    std::string modelPath;
    std::string language = "auto";
    bool translateToEnglish = false;
    bool useGpu = true;
    int clipId = 0;  // 0 = entire timeline; >0 = selected clip only
    int maxCharsPerCaption = 32;
};

// Background Whisper speech-to-text job for Auto Captions.
class TranscribeJob {
public:
    TranscribeJob() = default;
    ~TranscribeJob();
    TranscribeJob(const TranscribeJob&) = delete;
    TranscribeJob& operator=(const TranscribeJob&) = delete;

    void start(Project project, TranscribeOptions opts);
    void cancel();
    void wait();

    bool isRunning() const { return running_.load(); }
    bool isDone() const { return done_.load(); }
    bool succeeded() const { return ok_.load(); }
    bool usedGpuBackend() const { return usedGpu_.load(); }
    float progress() const { return progress_.load(); }
    int liveSegmentCount() const { return liveSegments_.load(); }
    std::string status() const;
    std::string error() const;
    std::string detectedLanguage() const;
    std::vector<CaptionSegment> segments() const;

private:
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> done_{false};
    std::atomic<bool> ok_{false};
    std::atomic<bool> usedGpu_{false};
    std::atomic<bool> cancel_{false};
    std::atomic<float> progress_{0.0f};
    std::atomic<int> liveSegments_{0};

    mutable std::mutex mutex_;
    std::string status_ = "Idle";
    std::string error_;
    std::string detectedLang_;
    std::vector<CaptionSegment> segments_;
};

// Background HTTPS downloader (libcurl) for Whisper GGML models.
class ModelDownloadJob {
public:
    ModelDownloadJob() = default;
    ~ModelDownloadJob();
    ModelDownloadJob(const ModelDownloadJob&) = delete;
    ModelDownloadJob& operator=(const ModelDownloadJob&) = delete;

    void start(std::string url, std::string destPath);
    void cancel();
    void wait();

    bool isRunning() const { return running_.load(); }
    bool isDone() const { return done_.load(); }
    bool succeeded() const { return ok_.load(); }
    float progress() const { return progress_.load(); }
    std::int64_t downloadedBytes() const { return downloaded_.load(); }
    std::int64_t totalBytes() const { return total_.load(); }
    std::string error() const;
    std::string destPath() const;

private:
    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> done_{false};
    std::atomic<bool> ok_{false};
    std::atomic<bool> cancel_{false};
    std::atomic<float> progress_{0.0f};
    std::atomic<std::int64_t> downloaded_{0};
    std::atomic<std::int64_t> total_{0};

    mutable std::mutex mutex_;
    std::string error_;
    std::string destPath_;
};

}  // namespace vcut
