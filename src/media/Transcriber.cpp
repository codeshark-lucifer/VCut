#include "media/Transcriber.hpp"

#include <curl/curl.h>
#include <ggml-backend.h>
#include <whisper.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "core/PathUtil.hpp"
#include "core/TimelineOps.hpp"
#include "engine/AudioMixer.hpp"

namespace vcut {

namespace {

void quietWhisperLog(enum ggml_log_level level, const char* text, void* /*user_data*/) {
    if (level == GGML_LOG_LEVEL_ERROR && text) {
        std::fprintf(stderr, "[whisper] %s", text);
    }
}

void ensureWhisperInit() {
    static std::once_flag flag;
    std::call_once(flag, []() {
        whisper_log_set(quietWhisperLog, nullptr);
        ggml_backend_load_all();
#ifdef _WIN32
        if (ggml_backend_dev_count() == 0 &&
            std::filesystem::exists("D:\\msys64\\ucrt64\\bin")) {
            ggml_backend_load_all_from_path("D:\\msys64\\ucrt64\\bin");
        }
#endif
    });
}

void ensureCurlInit() {
    static std::once_flag flag;
    std::call_once(flag, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

std::string trimWs(std::string s) {
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' ||
                          s.back() == '\n')) {
        s.pop_back();
    }
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
    if (i > 0) s.erase(0, i);
    return s;
}

bool isPureAsciiPath(const std::string& s) {
    for (unsigned char c : s) {
        if (c >= 0x80) return false;
    }
    return true;
}

struct WhisperSession {
    whisper_context* ctx = nullptr;
    std::vector<uint8_t> modelBuf;  // fallback storage only for non-ASCII paths on Windows
    bool usedGpu = false;

    ~WhisperSession() {
        if (ctx) {
            whisper_free(ctx);
            ctx = nullptr;
        }
    }
};

bool loadWhisperModel(const std::string& modelPath, bool wantGpu, WhisperSession& out,
                      std::string& error) {
    ensureWhisperInit();
    const std::filesystem::path fsPath = pathFromUtf8(modelPath);
    if (!std::filesystem::exists(fsPath)) {
        error = "Whisper model file not found: " + modelPath;
        return false;
    }

    auto tryInit = [&](bool gpu) -> whisper_context* {
        whisper_context_params cp = whisper_context_default_params();
        cp.use_gpu = gpu;
        cp.flash_attn = gpu;
        if (isPureAsciiPath(modelPath)) {
            if (whisper_context* c = whisper_init_from_file_with_params(modelPath.c_str(), cp)) {
                return c;
            }
        }
        // UTF-8 filesystem fallback (supports non-ASCII user profile directories on Windows)
        if (out.modelBuf.empty()) {
            std::ifstream in(fsPath, std::ios::binary | std::ios::ate);
            if (!in) return nullptr;
            const std::streamsize sz = in.tellg();
            if (sz <= 0) return nullptr;
            out.modelBuf.resize(static_cast<std::size_t>(sz));
            in.seekg(0, std::ios::beg);
            if (!in.read(reinterpret_cast<char*>(out.modelBuf.data()), sz)) {
                out.modelBuf.clear();
                return nullptr;
            }
        }
        return whisper_init_from_buffer_with_params(out.modelBuf.data(), out.modelBuf.size(), cp);
    };

    if (wantGpu) {
        out.ctx = tryInit(true);
        if (out.ctx) {
            out.usedGpu = true;
            return true;
        }
    }
    out.ctx = tryInit(false);
    out.usedGpu = false;
    if (!out.ctx) {
        error = "Failed to initialize Whisper model (invalid or unsupported GGML file).";
        return false;
    }
    return true;
}

struct CurlWriteCtx {
    std::ofstream file;
    bool writeFailed = false;
};

std::size_t curlWriteCallback(char* ptr, std::size_t size, std::size_t nmemb, void* userdata) {
    auto* ctx = static_cast<CurlWriteCtx*>(userdata);
    const std::size_t bytes = size * nmemb;
    if (!ctx || !ctx->file.good()) {
        if (ctx) ctx->writeFailed = true;
        return 0;
    }
    ctx->file.write(ptr, static_cast<std::streamsize>(bytes));
    if (!ctx->file.good()) {
        ctx->writeFailed = true;
        return 0;
    }
    return bytes;
}

struct CurlProgCtx {
    std::atomic<float>* progress = nullptr;
    std::atomic<std::int64_t>* downloaded = nullptr;
    std::atomic<std::int64_t>* total = nullptr;
    const std::atomic<bool>* cancel = nullptr;
};

int curlXferCallback(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t /*ultotal*/,
                     curl_off_t /*ulnow*/) {
    auto* p = static_cast<CurlProgCtx*>(clientp);
    if (!p) return 0;
    if (p->cancel && p->cancel->load()) return 1;
    if (p->downloaded) p->downloaded->store(static_cast<std::int64_t>(dlnow));
    if (p->total) p->total->store(static_cast<std::int64_t>(dltotal));
    if (p->progress && dltotal > 0) {
        const float frac = static_cast<float>(dlnow) / static_cast<float>(dltotal);
        p->progress->store(std::clamp(frac, 0.0f, 1.0f));
    }
    return 0;
}

}  // namespace

const std::vector<WhisperModelInfo>& whisperModelCatalog() {
    static const std::vector<WhisperModelInfo> kCatalog = {
        {"tiny", "Tiny (Multilingual, ~75 MB) - Fastest", "ggml-tiny.bin",
         "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.bin", 75},
        {"base", "Base (Multilingual, ~142 MB) - Balanced", "ggml-base.bin",
         "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin", 142},
        {"small", "Small (Multilingual, ~466 MB) - Accurate", "ggml-small.bin",
         "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin", 466},
        {"medium", "Medium (Multilingual, ~1.5 GB) - High Accuracy", "ggml-medium.bin",
         "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.bin", 1500},
        {"large-v3-turbo-q5_0", "Large v3 Turbo Q5 (Multilingual, ~547 MB) - Best Quality/Speed",
         "ggml-large-v3-turbo-q5_0.bin",
         "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin",
         547},
    };
    return kCatalog;
}

const std::vector<WhisperLangOption>& whisperLanguages() {
    static const std::vector<WhisperLangOption> kLangs = {
        {"auto", "Auto Detect"},
        {"en", "English"},
        {"km", "Khmer"},
        {"th", "Thai"},
        {"vi", "Vietnamese"},
        {"zh", "Chinese"},
        {"ja", "Japanese"},
        {"ko", "Korean"},
        {"fr", "French"},
        {"es", "Spanish"},
        {"de", "German"},
        {"id", "Indonesian"},
        {"ms", "Malay"},
        {"pt", "Portuguese"},
        {"ru", "Russian"},
        {"ar", "Arabic"},
        {"hi", "Hindi"},
    };
    return kLangs;
}

std::string whisperModelPathForPreset(const std::string& modelsDir, int presetIdx) {
    const auto& cat = whisperModelCatalog();
    const int idx = std::clamp(presetIdx, 0, static_cast<int>(cat.size()) - 1);
    return pathToUtf8(pathFromUtf8(modelsDir) / cat[idx].fileName);
}

std::string findBestInstalledWhisperModel(const std::string& modelsDir) {
    const auto& cat = whisperModelCatalog();
    // Prefer larger/better accuracy if multiple presets exist in modelsDir, else local "models/"
    const int order[] = {4, 3, 2, 1, 0};
    for (int idx : order) {
        const std::filesystem::path p = pathFromUtf8(modelsDir) / cat[idx].fileName;
        if (std::filesystem::exists(p) && std::filesystem::file_size(p) > 1024 * 1024) {
            return pathToUtf8(p);
        }
    }
    for (int idx : order) {
        const std::filesystem::path p = std::filesystem::path("models") / cat[idx].fileName;
        if (std::filesystem::exists(p) && std::filesystem::file_size(p) > 1024 * 1024) {
            return pathToUtf8(p);
        }
    }
    return {};
}

std::string whisperRuntimeInfo() {
    ensureWhisperInit();
    const char* info = whisper_print_system_info();
    return info ? std::string(info) : std::string();
}

bool extractProjectAudio16kMono(const Project& project, int clipId, Time& outOriginTime,
                                std::vector<float>& outMono16k, std::atomic<float>* progress,
                                const std::atomic<bool>* cancel, std::string* error) {
    outMono16k.clear();
    outOriginTime = 0;

    Project mixProj;
    Time mixDuration = 0;

    if (clipId != 0) {
        const Track* srcTrack = nullptr;
        const Clip* srcClip = ops::findClip(project, clipId, &srcTrack);
        if (!srcClip) {
            if (error) *error = "Selected clip was not found in the project.";
            return false;
        }
        const MediaAsset* asset = project.findAsset(srcClip->assetId);
        if (!asset || !asset->hasAudio || asset->missing) {
            if (error) *error = "Selected clip has no readable audio stream.";
            return false;
        }

        outOriginTime = srcClip->start;
        mixProj.settings = project.settings;
        mixProj.assets.push_back(*asset);
        Track tr;
        tr.id = 1;
        tr.kind = srcTrack ? srcTrack->kind : TrackKind::Audio;
        Clip isolated = *srcClip;
        isolated.start = 0;
        isolated.muted = false;
        isolated.volume = std::max(0.1f, srcClip->volume);
        mixDuration = isolated.duration();
        tr.clips.push_back(std::move(isolated));
        mixProj.tracks.push_back(std::move(tr));
    } else {
        // Build a lightweight mix project keeping only unmuted tracks with audible assets
        bool hasAnyAudio = false;
        mixProj.settings = project.settings;
        mixProj.assets = project.assets;
        for (const Track& tr : project.tracks) {
            if (tr.muted) continue;
            Track copy = tr;
            copy.clips.clear();
            for (const Clip& c : tr.clips) {
                if (c.isText || c.isShape || c.muted || c.volume <= 0.0f) continue;
                const MediaAsset* a = project.findAsset(c.assetId);
                if (!a || !a->hasAudio || a->missing) continue;
                hasAnyAudio = true;
                mixDuration = std::max(mixDuration, c.end());
                copy.clips.push_back(c);
            }
            if (!copy.clips.empty()) mixProj.tracks.push_back(std::move(copy));
        }
        if (!hasAnyAudio || mixDuration <= 0) {
            if (error) *error = "No unmuted audio clips found on the timeline.";
            return false;
        }
    }

    constexpr int kRate = WHISPER_SAMPLE_RATE;  // 16000 Hz
    const std::int64_t totalFrames =
        std::max<std::int64_t>(1, (mixDuration * kRate) / kSecond);
    outMono16k.reserve(static_cast<std::size_t>(totalFrames));

    AudioMixer mixer;
    constexpr int kChunk = 16000;  // 1-second chunks for responsive progress & cancel
    std::vector<float> stereo(static_cast<std::size_t>(kChunk) * 2);

    std::int64_t posFrames = 0;
    double absSum = 0.0;
    while (posFrames < totalFrames) {
        if (cancel && cancel->load()) {
            if (error) *error = "Transcription canceled.";
            return false;
        }
        const int take = static_cast<int>(std::min<std::int64_t>(kChunk, totalFrames - posFrames));
        const Time t = (posFrames * kSecond) / kRate;
        mixer.mix(mixProj, t, take, kRate, stereo.data());
        for (int i = 0; i < take; ++i) {
            const float mono = 0.5f * (stereo[static_cast<std::size_t>(i) * 2] +
                                       stereo[static_cast<std::size_t>(i) * 2 + 1]);
            outMono16k.push_back(mono);
            absSum += std::fabs(mono);
        }
        posFrames += take;
        if (progress) {
            progress->store(
                0.15f * std::clamp(static_cast<float>(posFrames) / static_cast<float>(totalFrames),
                                   0.0f, 1.0f));
        }
    }

    if (outMono16k.empty() || absSum < 1e-4) {
        if (error) *error = "Audio stream appears silent.";
        return false;
    }

    // Whisper expects >= ~1 second of samples for stable spectral framing
    if (outMono16k.size() < static_cast<std::size_t>(kRate)) {
        outMono16k.resize(kRate, 0.0f);
    }
    return true;
}

// ---------------------------------------------------------------------------
// TranscribeJob
// ---------------------------------------------------------------------------

TranscribeJob::~TranscribeJob() {
    cancel();
    wait();
}

void TranscribeJob::start(Project project, TranscribeOptions opts) {
    wait();
    cancel_.store(false);
    done_.store(false);
    ok_.store(false);
    usedGpu_.store(false);
    progress_.store(0.0f);
    liveSegments_.store(0);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = "Preparing audio...";
        error_.clear();
        detectedLang_.clear();
        segments_.clear();
    }
    running_.store(true);

    worker_ = std::thread([this, proj = std::move(project), opts = std::move(opts)]() mutable {
        auto setStatus = [&](const std::string& st) {
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = st;
        };
        auto finishErr = [&](const std::string& msg) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                error_ = msg;
                status_ = "Failed";
            }
            ok_.store(false);
            done_.store(true);
            running_.store(false);
        };

        Time originTime = 0;
        std::vector<float> pcm16k;
        std::string err;
        setStatus("Extracting 16 kHz audio...");
        if (!extractProjectAudio16kMono(proj, opts.clipId, originTime, pcm16k, &progress_,
                                        &cancel_, &err)) {
            finishErr(err.empty() ? "Failed extracting audio." : err);
            return;
        }
        if (cancel_.load()) {
            finishErr("Transcription canceled.");
            return;
        }

        setStatus("Loading Whisper model...");
        WhisperSession session;
        if (!loadWhisperModel(opts.modelPath, opts.useGpu, session, err)) {
            finishErr(err);
            return;
        }
        usedGpu_.store(session.usedGpu);
        progress_.store(0.18f);

        setStatus(session.usedGpu ? "Transcribing speech (GPU)..."
                                  : "Transcribing speech (CPU)...");

        whisper_full_params wparams = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        const int hwThreads = static_cast<int>(std::thread::hardware_concurrency());
        wparams.n_threads = std::clamp(hwThreads > 0 ? hwThreads : 4, 2, 8);
        wparams.translate = opts.translateToEnglish;
        wparams.language =
            (opts.language.empty() || opts.language == "auto") ? "auto" : opts.language.c_str();
        wparams.print_special = false;
        wparams.print_progress = false;
        wparams.print_realtime = false;
        wparams.print_timestamps = false;
        wparams.suppress_blank = true;
        wparams.suppress_nst = true;

        wparams.progress_callback = [](struct whisper_context*, struct whisper_state*, int prog,
                                       void* ud) {
            auto* self = static_cast<TranscribeJob*>(ud);
            const float f = std::clamp(static_cast<float>(prog) / 100.0f, 0.0f, 1.0f);
            self->progress_.store(0.18f + 0.80f * f);
        };
        wparams.progress_callback_user_data = this;

        wparams.new_segment_callback = [](struct whisper_context*, struct whisper_state*, int nNew,
                                          void* ud) {
            auto* self = static_cast<TranscribeJob*>(ud);
            self->liveSegments_.fetch_add(std::max(0, nNew));
        };
        wparams.new_segment_callback_user_data = this;

        wparams.encoder_begin_callback = [](struct whisper_context*, struct whisper_state*,
                                            void* ud) -> bool {
            return !static_cast<TranscribeJob*>(ud)->cancel_.load();
        };
        wparams.encoder_begin_callback_user_data = this;

        wparams.abort_callback = [](void* ud) -> bool {
            return static_cast<TranscribeJob*>(ud)->cancel_.load();
        };
        wparams.abort_callback_user_data = this;

        const int rc =
            whisper_full(session.ctx, wparams, pcm16k.data(), static_cast<int>(pcm16k.size()));
        if (cancel_.load()) {
            finishErr("Transcription canceled.");
            return;
        }
        if (rc != 0) {
            finishErr("Whisper transcription failed (error " + std::to_string(rc) + ").");
            return;
        }

        const int nSeg = whisper_full_n_segments(session.ctx);
        const Time maxAudioUs =
            static_cast<Time>((pcm16k.size() * static_cast<std::size_t>(kSecond)) /
                              WHISPER_SAMPLE_RATE);

        std::vector<CaptionSegment> rawSegs;
        rawSegs.reserve(static_cast<std::size_t>(std::max(0, nSeg)));
        for (int i = 0; i < nSeg; ++i) {
            const char* rawText = whisper_full_get_segment_text(session.ctx, i);
            std::string txt = rawText ? trimWs(rawText) : std::string();
            if (txt.empty()) continue;

            // Whisper timestamps are in centiseconds (10 ms = 10,000 us)
            const int64_t t0Cs = std::max<int64_t>(0, whisper_full_get_segment_t0(session.ctx, i));
            const int64_t t1Cs = std::max<int64_t>(t0Cs + 20, whisper_full_get_segment_t1(session.ctx, i));
            const Time relSt = std::min<Time>(maxAudioUs, t0Cs * 10000);
            const Time relEn =
                std::min<Time>(maxAudioUs, std::max<Time>(relSt + 200000, t1Cs * 10000));
            const Time st = originTime + relSt;
            const Time en = originTime + relEn;
            if (en > st) {
                rawSegs.push_back({st, en, std::move(txt), true});
            }
        }

        std::vector<CaptionSegment> finalSegs =
            ops::splitCaptionSegments(rawSegs, opts.maxCharsPerCaption);

        std::string langStr;
        const int langId = whisper_full_lang_id(session.ctx);
        if (langId >= 0) {
            if (const char* ls = whisper_lang_str_full(langId)) langStr = ls;
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            segments_ = std::move(finalSegs);
            detectedLang_ = std::move(langStr);
            status_ = "Done";
            error_.clear();
        }
        progress_.store(1.0f);
        ok_.store(true);
        done_.store(true);
        running_.store(false);
    });
}

void TranscribeJob::cancel() { cancel_.store(true); }

void TranscribeJob::wait() {
    if (worker_.joinable()) worker_.join();
}

std::string TranscribeJob::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

std::string TranscribeJob::error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

std::string TranscribeJob::detectedLanguage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return detectedLang_;
}

std::vector<CaptionSegment> TranscribeJob::segments() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return segments_;
}

// ---------------------------------------------------------------------------
// ModelDownloadJob
// ---------------------------------------------------------------------------

ModelDownloadJob::~ModelDownloadJob() {
    cancel();
    wait();
}

void ModelDownloadJob::start(std::string url, std::string destPath) {
    wait();
    cancel_.store(false);
    done_.store(false);
    ok_.store(false);
    progress_.store(0.0f);
    downloaded_.store(0);
    total_.store(0);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        error_.clear();
        destPath_ = destPath;
    }
    running_.store(true);

    worker_ = std::thread([this, url = std::move(url), destPath = std::move(destPath)]() {
        auto fail = [&](const std::string& msg) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                error_ = msg;
            }
            ok_.store(false);
            done_.store(true);
            running_.store(false);
        };

        try {
            ensureCurlInit();
            const std::filesystem::path dstFs = pathFromUtf8(destPath);
            if (dstFs.has_parent_path()) {
                std::filesystem::create_directories(dstFs.parent_path());
            }
            const std::filesystem::path partFs = pathFromUtf8(destPath + ".part");

            CurlWriteCtx wctx;
            wctx.file.open(partFs, std::ios::binary | std::ios::trunc);
            if (!wctx.file) {
                fail("Cannot write model file: " + destPath);
                return;
            }

            CURL* curl = curl_easy_init();
            if (!curl) {
                wctx.file.close();
                std::filesystem::remove(partFs);
                fail("Failed to initialize libcurl downloader.");
                return;
            }

            CurlProgCtx pctx{&progress_, &downloaded_, &total_, &cancel_};
            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
            curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 10L);
            curl_easy_setopt(curl, CURLOPT_USERAGENT, "VCut/0.3");
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curlWriteCallback);
            curl_easy_setopt(curl, CURLOPT_WRITEDATA, &wctx);
            curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curlXferCallback);
            curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &pctx);
            curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
            curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 20L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1024L);
            curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 30L);
#ifdef CURLSSLOPT_NATIVE_CA
            curl_easy_setopt(curl, CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
#endif

            const CURLcode res = curl_easy_perform(curl);
            curl_easy_cleanup(curl);
            wctx.file.flush();
            wctx.file.close();

            if (cancel_.load()) {
                std::filesystem::remove(partFs);
                fail("Model download canceled.");
                return;
            }
            if (res != CURLE_OK || wctx.writeFailed) {
                std::filesystem::remove(partFs);
                fail(std::string("Download failed: ") + curl_easy_strerror(res));
                return;
            }

            std::error_code ec;
            std::filesystem::remove(dstFs, ec);
            std::filesystem::rename(partFs, dstFs, ec);
            if (ec) {
                fail("Failed finalizing downloaded model: " + ec.message());
                return;
            }

            progress_.store(1.0f);
            ok_.store(true);
            done_.store(true);
            running_.store(false);
        } catch (const std::exception& ex) {
            fail(ex.what());
        }
    });
}

void ModelDownloadJob::cancel() { cancel_.store(true); }

void ModelDownloadJob::wait() {
    if (worker_.joinable()) worker_.join();
}

std::string ModelDownloadJob::error() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return error_;
}

std::string ModelDownloadJob::destPath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return destPath_;
}

}  // namespace vcut
