#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "joyeer/native.h"

namespace {

constexpr int32_t AUDIO_OK = 0;
constexpr int32_t AUDIO_ERR_INVALID_ARG = -1;
constexpr int32_t AUDIO_ERR_COM = -2;
constexpr int32_t AUDIO_ERR_NO_DEVICE = -3;
constexpr int32_t AUDIO_ERR_INIT = -4;
constexpr int32_t AUDIO_ERR_DEVICE_LOST = -5;
constexpr int32_t AUDIO_ERR_CLOSED = -6;

struct ComGuard {
    bool shouldUninit = false;
    bool ok = false;

    ComGuard() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            shouldUninit = true;
            ok = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            shouldUninit = false;
            ok = true;
        }
    }

    ~ComGuard() {
        if (shouldUninit) {
            CoUninitialize();
        }
    }
};

template <typename T>
void safeRelease(T*& ptr) {
    if (ptr != nullptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

WAVEFORMATEX makePcm16Format(int32_t sampleRate, int32_t channels) {
    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = static_cast<WORD>(channels);
    fmt.nSamplesPerSec = static_cast<DWORD>(sampleRate);
    fmt.wBitsPerSample = 16;
    fmt.nBlockAlign = static_cast<WORD>(channels * 2);
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
    fmt.cbSize = 0;
    return fmt;
}

void trySetCommunicationsCategory(IAudioClient* client) {
    IAudioClient2* client2 = nullptr;
    if (SUCCEEDED(client->QueryInterface(__uuidof(IAudioClient2), reinterpret_cast<void**>(&client2))) &&
        client2 != nullptr) {
        AudioClientProperties props{};
        props.cbSize = sizeof(AudioClientProperties);
        props.bIsOffload = FALSE;
        props.eCategory = AudioCategory_Communications;
        props.Options = AUDCLNT_STREAMOPTIONS_NONE;
        static_cast<void>(client2->SetClientProperties(&props));
        client2->Release();
    }
}

HRESULT openDefaultEndpoint(IMMDeviceEnumerator* enumerator, EDataFlow flow, IMMDevice** outDevice) {
    HRESULT hr = enumerator->GetDefaultAudioEndpoint(flow, eCommunications, outDevice);
    if (FAILED(hr)) {
        hr = enumerator->GetDefaultAudioEndpoint(flow, eConsole, outDevice);
    }
    return hr;
}

struct PcmRingBuffer {
    std::vector<uint8_t> ring;
    size_t readPos = 0;
    size_t writePos = 0;
    size_t bufferedBytes = 0;
    int32_t blockAlign = 2;

    void init(int32_t sampleRate, int32_t align, size_t secondsCapacity) {
        blockAlign = std::max(2, align);
        const size_t totalBytes =
            static_cast<size_t>(sampleRate) * static_cast<size_t>(blockAlign) * secondsCapacity;
        ring.assign(totalBytes, 0);
        readPos = 0;
        writePos = 0;
        bufferedBytes = 0;
    }

    void clear() {
        readPos = 0;
        writePos = 0;
        bufferedBytes = 0;
    }

    void push(const uint8_t* data, size_t count) {
        if (count == 0 || ring.empty()) return;
        const size_t cap = ring.size();
        const size_t align = static_cast<size_t>(blockAlign);
        const size_t alignedCount = (count / align) * align;
        if (alignedCount == 0) return;

        const uint8_t* src = data;
        size_t toWrite = alignedCount;
        if (toWrite >= cap) {
            src += (toWrite - cap);
            toWrite = cap;
            readPos = 0;
            writePos = 0;
            bufferedBytes = 0;
        } else if (bufferedBytes + toWrite > cap) {
            const size_t overflow = (bufferedBytes + toWrite) - cap;
            const size_t drop = ((overflow + align - 1) / align) * align;
            readPos = (readPos + drop) % cap;
            bufferedBytes = (drop >= bufferedBytes) ? 0 : (bufferedBytes - drop);
        }

        const size_t firstPart = std::min(toWrite, cap - writePos);
        std::memcpy(ring.data() + writePos, src, firstPart);
        if (toWrite > firstPart) {
            std::memcpy(ring.data(), src + firstPart, toWrite - firstPart);
        }
        writePos = (writePos + toWrite) % cap;
        bufferedBytes += toWrite;
    }

    void pushSilence(size_t count) {
        if (count == 0 || ring.empty()) return;
        const size_t cap = ring.size();
        const size_t align = static_cast<size_t>(blockAlign);
        const size_t alignedCount = (count / align) * align;
        if (alignedCount == 0) return;

        size_t toWrite = alignedCount;
        if (toWrite >= cap) {
            toWrite = cap;
            readPos = 0;
            writePos = 0;
            bufferedBytes = 0;
        } else if (bufferedBytes + toWrite > cap) {
            const size_t overflow = (bufferedBytes + toWrite) - cap;
            const size_t drop = ((overflow + align - 1) / align) * align;
            readPos = (readPos + drop) % cap;
            bufferedBytes = (drop >= bufferedBytes) ? 0 : (bufferedBytes - drop);
        }

        const size_t firstPart = std::min(toWrite, cap - writePos);
        std::memset(ring.data() + writePos, 0, firstPart);
        if (toWrite > firstPart) {
            std::memset(ring.data(), 0, toWrite - firstPart);
        }
        writePos = (writePos + toWrite) % cap;
        bufferedBytes += toWrite;
    }

    size_t pop(uint8_t* dest, size_t maxBytes) {
        const size_t avail = std::min(bufferedBytes, maxBytes);
        const size_t align = static_cast<size_t>(blockAlign);
        const size_t aligned = (avail / align) * align;
        if (aligned == 0) return 0;
        const size_t cap = ring.size();
        const size_t firstPart = std::min(aligned, cap - readPos);
        std::memcpy(dest, ring.data() + readPos, firstPart);
        if (aligned > firstPart) {
            std::memcpy(dest + firstPart, ring.data(), aligned - firstPart);
        }
        readPos = (readPos + aligned) % cap;
        bufferedBytes -= aligned;
        return aligned;
    }
};

struct AudioInputContext {
    int32_t sampleRate = 24000;
    int32_t channels = 1;
    int32_t blockAlign = 2;

    std::mutex mutex;
    std::condition_variable dataCv;
    PcmRingBuffer buffer;
    std::vector<uint8_t> readScratch;

    std::atomic<bool> stopRequested{false};
    std::atomic<bool> initReady{false};
    std::atomic<int32_t> initStatus{AUDIO_OK};
    std::atomic<int32_t> runtimeError{AUDIO_OK};

    HANDLE readyEvent = nullptr;
    HANDLE stopEvent = nullptr;
    std::mutex lifecycleMutex;
    std::thread worker;

    void captureLoop() {
        ComGuard com;
        if (!com.ok) {
            initStatus.store(AUDIO_ERR_COM, std::memory_order_release);
            initReady.store(true, std::memory_order_release);
            SetEvent(readyEvent);
            return;
        }

        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;
        HANDLE audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        DWORD mmcssTaskIndex = 0;
        HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTaskIndex);

        auto failInit = [&](int32_t code) {
            safeRelease(capture);
            safeRelease(client);
            safeRelease(device);
            safeRelease(enumerator);
            if (audioEvent != nullptr) CloseHandle(audioEvent);
            if (mmcssHandle != nullptr) AvRevertMmThreadCharacteristics(mmcssHandle);
            initStatus.store(code, std::memory_order_release);
            initReady.store(true, std::memory_order_release);
            SetEvent(readyEvent);
        };

        if (audioEvent == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        HRESULT hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
        if (FAILED(hr) || enumerator == nullptr) {
            failInit(AUDIO_ERR_COM);
            return;
        }

        hr = openDefaultEndpoint(enumerator, eCapture, &device);
        if (FAILED(hr) || device == nullptr) {
            failInit(AUDIO_ERR_NO_DEVICE);
            return;
        }

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
        if (FAILED(hr) || client == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        trySetCommunicationsCategory(client);

        WAVEFORMATEX fmt = makePcm16Format(sampleRate, channels);
        const REFERENCE_TIME bufferDuration = 400000; // 40 ms
        const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration, 0, &fmt, nullptr);
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        hr = client->SetEventHandle(audioEvent);
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
        if (FAILED(hr) || capture == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        hr = client->Start();
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        initStatus.store(AUDIO_OK, std::memory_order_release);
        initReady.store(true, std::memory_order_release);
        SetEvent(readyEvent);

        HANDLE waitHandles[2] = {stopEvent, audioEvent};
        while (!stopRequested.load(std::memory_order_acquire)) {
            const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 25);
            if (waitRes == WAIT_OBJECT_0) {
                break;
            }

            UINT32 packetFrames = 0;
            hr = capture->GetNextPacketSize(&packetFrames);
            if (FAILED(hr)) {
                const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                runtimeError.store(err, std::memory_order_release);
                dataCv.notify_all();
                break;
            }

            bool pushedAny = false;
            while (packetFrames > 0 && !stopRequested.load(std::memory_order_acquire)) {
                BYTE* data = nullptr;
                UINT32 numFrames = 0;
                DWORD pktFlags = 0;
                hr = capture->GetBuffer(&data, &numFrames, &pktFlags, nullptr, nullptr);
                if (FAILED(hr)) {
                    const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                    runtimeError.store(err, std::memory_order_release);
                    dataCv.notify_all();
                    break;
                }

                const size_t packetBytes = static_cast<size_t>(numFrames) * static_cast<size_t>(blockAlign);
                if (packetBytes > 0) {
                    std::lock_guard<std::mutex> lock(mutex);
                    if ((pktFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || data == nullptr) {
                        buffer.pushSilence(packetBytes);
                    } else {
                        buffer.push(data, packetBytes);
                    }
                    pushedAny = true;
                }

                capture->ReleaseBuffer(numFrames);
                hr = capture->GetNextPacketSize(&packetFrames);
                if (FAILED(hr)) {
                    const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                    runtimeError.store(err, std::memory_order_release);
                    dataCv.notify_all();
                    break;
                }
            }

            if (pushedAny) {
                dataCv.notify_all();
            }
            if (runtimeError.load(std::memory_order_acquire) != AUDIO_OK) {
                break;
            }
        }

        client->Stop();
        safeRelease(capture);
        safeRelease(client);
        safeRelease(device);
        safeRelease(enumerator);
        CloseHandle(audioEvent);
        if (mmcssHandle != nullptr) {
            AvRevertMmThreadCharacteristics(mmcssHandle);
        }
    }

    void stop() {
        stopRequested.store(true, std::memory_order_release);
        if (stopEvent != nullptr) {
            SetEvent(stopEvent);
        }
        dataCv.notify_all();
        std::lock_guard<std::mutex> lock(lifecycleMutex);
        if (worker.joinable()) {
            worker.join();
        }
    }

    ~AudioInputContext() {
        stop();
        if (stopEvent != nullptr) {
            CloseHandle(stopEvent);
            stopEvent = nullptr;
        }
        if (readyEvent != nullptr) {
            CloseHandle(readyEvent);
            readyEvent = nullptr;
        }
    }
};

struct AudioOutputContext {
    int32_t sampleRate = 24000;
    int32_t channels = 1;
    int32_t blockAlign = 2;

    std::mutex mutex;
    PcmRingBuffer buffer;

    int16_t lastLeft = 0;
    int16_t lastRight = 0;
    int32_t fadeTotalFrames = 0;
    int32_t fadeRemainingFrames = 0;
    ULONGLONG suppressUntilTick = 0;

    std::atomic<int64_t> playedFrames{0};
    std::atomic<bool> stopRequested{false};
    std::atomic<bool> initReady{false};
    std::atomic<int32_t> initStatus{AUDIO_OK};
    std::atomic<int32_t> runtimeError{AUDIO_OK};

    HANDLE readyEvent = nullptr;
    HANDLE stopEvent = nullptr;
    std::mutex lifecycleMutex;
    std::thread worker;

    void renderLoop() {
        ComGuard com;
        if (!com.ok) {
            initStatus.store(AUDIO_ERR_COM, std::memory_order_release);
            initReady.store(true, std::memory_order_release);
            SetEvent(readyEvent);
            return;
        }

        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioRenderClient* render = nullptr;
        HANDLE audioEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        DWORD mmcssTaskIndex = 0;
        HANDLE mmcssHandle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &mmcssTaskIndex);

        auto failInit = [&](int32_t code) {
            safeRelease(render);
            safeRelease(client);
            safeRelease(device);
            safeRelease(enumerator);
            if (audioEvent != nullptr) CloseHandle(audioEvent);
            if (mmcssHandle != nullptr) AvRevertMmThreadCharacteristics(mmcssHandle);
            initStatus.store(code, std::memory_order_release);
            initReady.store(true, std::memory_order_release);
            SetEvent(readyEvent);
        };

        if (audioEvent == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        HRESULT hr = CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
        if (FAILED(hr) || enumerator == nullptr) {
            failInit(AUDIO_ERR_COM);
            return;
        }

        hr = openDefaultEndpoint(enumerator, eRender, &device);
        if (FAILED(hr) || device == nullptr) {
            failInit(AUDIO_ERR_NO_DEVICE);
            return;
        }

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
        if (FAILED(hr) || client == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        trySetCommunicationsCategory(client);

        WAVEFORMATEX fmt = makePcm16Format(sampleRate, channels);
        const REFERENCE_TIME bufferDuration = 400000; // 40 ms
        const DWORD flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, bufferDuration, 0, &fmt, nullptr);
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        hr = client->SetEventHandle(audioEvent);
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        UINT32 bufferFrames = 0;
        hr = client->GetBufferSize(&bufferFrames);
        if (FAILED(hr) || bufferFrames == 0) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render));
        if (FAILED(hr) || render == nullptr) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        // Pre-fill initial buffer with silence before starting playback.
        BYTE* initData = nullptr;
        if (SUCCEEDED(render->GetBuffer(bufferFrames, &initData)) && initData != nullptr) {
            std::memset(initData, 0, static_cast<size_t>(bufferFrames) * static_cast<size_t>(blockAlign));
            render->ReleaseBuffer(bufferFrames, AUDCLNT_BUFFERFLAGS_SILENT);
        }

        hr = client->Start();
        if (FAILED(hr)) {
            failInit(AUDIO_ERR_INIT);
            return;
        }

        initStatus.store(AUDIO_OK, std::memory_order_release);
        initReady.store(true, std::memory_order_release);
        SetEvent(readyEvent);

        HANDLE waitHandles[2] = {stopEvent, audioEvent};
        while (!stopRequested.load(std::memory_order_acquire)) {
            const DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 25);
            if (waitRes == WAIT_OBJECT_0) {
                break;
            }

            UINT32 paddingFrames = 0;
            hr = client->GetCurrentPadding(&paddingFrames);
            if (FAILED(hr)) {
                const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                runtimeError.store(err, std::memory_order_release);
                break;
            }
            if (paddingFrames >= bufferFrames) {
                continue;
            }
            const UINT32 availFrames = bufferFrames - paddingFrames;
            BYTE* outBuf = nullptr;
            hr = render->GetBuffer(availFrames, &outBuf);
            if (FAILED(hr) || outBuf == nullptr) {
                const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                runtimeError.store(err, std::memory_order_release);
                break;
            }

            bool hadAudio = false;
            {
                std::lock_guard<std::mutex> lock(mutex);
                UINT32 frameOffset = 0;
                if (fadeRemainingFrames > 0) {
                    auto* samples = reinterpret_cast<int16_t*>(outBuf);
                    const int32_t total = std::max(1, fadeTotalFrames);
                    const UINT32 fadeCount =
                        std::min<UINT32>(availFrames, static_cast<UINT32>(fadeRemainingFrames));
                    for (UINT32 f = 0; f < fadeCount; ++f) {
                        const float gain = static_cast<float>(fadeRemainingFrames) / static_cast<float>(total);
                        samples[f * channels] = static_cast<int16_t>(static_cast<float>(lastLeft) * gain);
                        if (channels > 1) {
                            samples[f * channels + 1] = static_cast<int16_t>(static_cast<float>(lastRight) * gain);
                        }
                        --fadeRemainingFrames;
                    }
                    hadAudio = true;
                    frameOffset = fadeCount;
                    if (fadeRemainingFrames == 0) {
                        lastLeft = 0;
                        lastRight = 0;
                    }
                }

                if (frameOffset < availFrames) {
                    BYTE* remBuf = outBuf + static_cast<size_t>(frameOffset) * static_cast<size_t>(blockAlign);
                    const size_t remBytes =
                        static_cast<size_t>(availFrames - frameOffset) * static_cast<size_t>(blockAlign);
                    const size_t gotBytes = buffer.pop(remBuf, remBytes);
                    if (gotBytes > 0) {
                        hadAudio = true;
                        const size_t gotFrames = gotBytes / static_cast<size_t>(blockAlign);
                        const auto* samples = reinterpret_cast<const int16_t*>(remBuf);
                        lastLeft = samples[(gotFrames - 1) * channels];
                        if (channels > 1) {
                            lastRight = samples[(gotFrames - 1) * channels + 1];
                        }
                        if (gotBytes < remBytes) {
                            std::memset(remBuf + gotBytes, 0, remBytes - gotBytes);
                        }
                        playedFrames.fetch_add(static_cast<int64_t>(gotFrames), std::memory_order_relaxed);
                    } else {
                        std::memset(remBuf, 0, remBytes);
                        lastLeft = 0;
                        lastRight = 0;
                    }
                }
            }

            hr = render->ReleaseBuffer(availFrames, hadAudio ? 0 : AUDCLNT_BUFFERFLAGS_SILENT);
            if (FAILED(hr)) {
                const int32_t err = (hr == AUDCLNT_E_DEVICE_INVALIDATED) ? AUDIO_ERR_DEVICE_LOST : AUDIO_ERR_INIT;
                runtimeError.store(err, std::memory_order_release);
                break;
            }
        }

        client->Stop();
        safeRelease(render);
        safeRelease(client);
        safeRelease(device);
        safeRelease(enumerator);
        CloseHandle(audioEvent);
        if (mmcssHandle != nullptr) {
            AvRevertMmThreadCharacteristics(mmcssHandle);
        }
    }

    void stop() {
        stopRequested.store(true, std::memory_order_release);
        if (stopEvent != nullptr) {
            SetEvent(stopEvent);
        }
        std::lock_guard<std::mutex> lock(lifecycleMutex);
        if (worker.joinable()) {
            worker.join();
        }
    }

    ~AudioOutputContext() {
        stop();
        if (stopEvent != nullptr) {
            CloseHandle(stopEvent);
            stopEvent = nullptr;
        }
        if (readyEvent != nullptr) {
            CloseHandle(readyEvent);
            readyEvent = nullptr;
        }
    }
};

std::atomic<int64_t> gNextHandleId{1};
std::mutex gInputTableMutex;
std::unordered_map<int64_t, std::shared_ptr<AudioInputContext>> gInputTable;
std::mutex gOutputTableMutex;
std::unordered_map<int64_t, std::shared_ptr<AudioOutputContext>> gOutputTable;

std::shared_ptr<AudioInputContext> lookupInput(int64_t handle) {
    if (handle <= 0) return nullptr;
    std::lock_guard<std::mutex> lock(gInputTableMutex);
    auto it = gInputTable.find(handle);
    return (it != gInputTable.end()) ? it->second : nullptr;
}

std::shared_ptr<AudioOutputContext> lookupOutput(int64_t handle) {
    if (handle <= 0) return nullptr;
    std::lock_guard<std::mutex> lock(gOutputTableMutex);
    auto it = gOutputTable.find(handle);
    return (it != gOutputTable.end()) ? it->second : nullptr;
}

} // namespace

extern "C" {

int64_t joyeer_audio_input_open(int32_t sampleRate, int32_t channels) {
    if (sampleRate < 8000 || sampleRate > 96000 || channels < 1 || channels > 2) {
        return 0;
    }

    auto ctx = std::make_shared<AudioInputContext>();
    ctx->sampleRate = sampleRate;
    ctx->channels = channels;
    ctx->blockAlign = channels * 2;
    ctx->buffer.init(sampleRate, ctx->blockAlign, 2); // 2 seconds of capture buffering
    ctx->readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ctx->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ctx->readyEvent == nullptr || ctx->stopEvent == nullptr) {
        return 0;
    }

    AudioInputContext* raw = ctx.get();
    ctx->worker = std::thread([raw]() { raw->captureLoop(); });
    WaitForSingleObject(ctx->readyEvent, 5000);
    if (!ctx->initReady.load(std::memory_order_acquire) ||
        ctx->initStatus.load(std::memory_order_acquire) != AUDIO_OK) {
        ctx->stop();
        return 0;
    }

    const int64_t id = gNextHandleId.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(gInputTableMutex);
        gInputTable.emplace(id, std::move(ctx));
    }
    return id;
}

int32_t joyeer_audio_input_read(
    int64_t rawHandle,
    JoyeerArray* outBytes,
    int32_t maxBytes,
    int32_t timeoutMs
) {
    if (rawHandle <= 0 || outBytes == nullptr || maxBytes <= 0) {
        return AUDIO_ERR_INVALID_ARG;
    }
    auto ctx = lookupInput(rawHandle);
    if (!ctx) {
        return AUDIO_ERR_CLOSED;
    }

    const size_t limit = static_cast<size_t>((maxBytes / ctx->blockAlign) * ctx->blockAlign);
    if (limit == 0) {
        return AUDIO_ERR_INVALID_ARG;
    }

    std::unique_lock<std::mutex> lock(ctx->mutex);
    if (ctx->buffer.bufferedBytes == 0 && timeoutMs > 0 &&
        !ctx->stopRequested.load(std::memory_order_acquire) &&
        ctx->runtimeError.load(std::memory_order_acquire) == AUDIO_OK) {
        ctx->dataCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&]() {
            return ctx->buffer.bufferedBytes > 0 ||
                   ctx->stopRequested.load(std::memory_order_acquire) ||
                   ctx->runtimeError.load(std::memory_order_acquire) != AUDIO_OK;
        });
    }

    if (ctx->buffer.bufferedBytes > 0) {
        ctx->readScratch.resize(limit);
        const size_t got = ctx->buffer.pop(ctx->readScratch.data(), limit);
        lock.unlock();
        if (got > 0) {
            joyeer_native_bytes_assign(outBytes, ctx->readScratch.data(), static_cast<int64_t>(got));
        }
        return AUDIO_OK;
    }

    const int32_t err = ctx->runtimeError.load(std::memory_order_acquire);
    if (err != AUDIO_OK) {
        return err;
    }
    if (ctx->stopRequested.load(std::memory_order_acquire)) {
        return AUDIO_ERR_CLOSED;
    }
    return AUDIO_OK;
}

void joyeer_audio_input_close(int64_t rawHandle) {
    if (rawHandle <= 0) return;
    std::shared_ptr<AudioInputContext> ctx;
    {
        std::lock_guard<std::mutex> lock(gInputTableMutex);
        auto it = gInputTable.find(rawHandle);
        if (it != gInputTable.end()) {
            ctx = std::move(it->second);
            gInputTable.erase(it);
        }
    }
    if (ctx) {
        ctx->stop();
    }
}

int64_t joyeer_audio_output_open(int32_t sampleRate, int32_t channels) {
    if (sampleRate < 8000 || sampleRate > 96000 || channels < 1 || channels > 2) {
        return 0;
    }

    auto ctx = std::make_shared<AudioOutputContext>();
    ctx->sampleRate = sampleRate;
    ctx->channels = channels;
    ctx->blockAlign = channels * 2;
    ctx->buffer.init(sampleRate, ctx->blockAlign, 8); // 8 seconds of jitter/burst headroom
    ctx->readyEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ctx->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ctx->readyEvent == nullptr || ctx->stopEvent == nullptr) {
        return 0;
    }

    AudioOutputContext* raw = ctx.get();
    ctx->worker = std::thread([raw]() { raw->renderLoop(); });
    WaitForSingleObject(ctx->readyEvent, 5000);
    if (!ctx->initReady.load(std::memory_order_acquire) ||
        ctx->initStatus.load(std::memory_order_acquire) != AUDIO_OK) {
        ctx->stop();
        return 0;
    }

    const int64_t id = gNextHandleId.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(gOutputTableMutex);
        gOutputTable.emplace(id, std::move(ctx));
    }
    return id;
}

int32_t joyeer_audio_output_write(int64_t rawHandle, const uint8_t* data, int64_t count) {
    if (rawHandle <= 0 || count < 0 || (count > 0 && data == nullptr)) {
        return AUDIO_ERR_INVALID_ARG;
    }
    auto ctx = lookupOutput(rawHandle);
    if (!ctx || ctx->stopRequested.load(std::memory_order_acquire)) {
        return AUDIO_ERR_CLOSED;
    }
    const int32_t err = ctx->runtimeError.load(std::memory_order_acquire);
    if (err != AUDIO_OK) {
        return err;
    }
    if (count == 0) {
        return AUDIO_OK;
    }
    std::lock_guard<std::mutex> lock(ctx->mutex);
    if (ctx->suppressUntilTick != 0) {
        const ULONGLONG now = GetTickCount64();
        if (now < ctx->suppressUntilTick) {
            return AUDIO_OK;
        }
        ctx->suppressUntilTick = 0;
    }
    ctx->buffer.push(data, static_cast<size_t>(count));
    return AUDIO_OK;
}

void joyeer_audio_output_flush(int64_t rawHandle, int32_t suppressMs) {
    if (rawHandle <= 0) return;
    auto ctx = lookupOutput(rawHandle);
    if (!ctx) return;
    std::lock_guard<std::mutex> lock(ctx->mutex);
    ctx->buffer.clear();
    if (suppressMs > 0) {
        ctx->suppressUntilTick = GetTickCount64() + static_cast<ULONGLONG>(suppressMs);
    } else {
        ctx->suppressUntilTick = 0;
    }
    // 10ms click-free fade-out only when non-silent audio was actually playing.
    if (ctx->lastLeft != 0 || ctx->lastRight != 0) {
        const int32_t fadeFrames = std::max(1, ctx->sampleRate / 100);
        ctx->fadeTotalFrames = fadeFrames;
        ctx->fadeRemainingFrames = fadeFrames;
    } else {
        ctx->fadeTotalFrames = 0;
        ctx->fadeRemainingFrames = 0;
    }
}

int64_t joyeer_audio_output_buffered_ms(int64_t rawHandle) {
    if (rawHandle <= 0) return 0;
    auto ctx = lookupOutput(rawHandle);
    if (!ctx) return 0;
    std::lock_guard<std::mutex> lock(ctx->mutex);
    const int64_t bytesPerSec =
        static_cast<int64_t>(ctx->sampleRate) * static_cast<int64_t>(ctx->blockAlign);
    if (bytesPerSec <= 0) return 0;
    return (static_cast<int64_t>(ctx->buffer.bufferedBytes) * 1000) / bytesPerSec;
}

int64_t joyeer_audio_output_played_ms(int64_t rawHandle) {
    if (rawHandle <= 0) return 0;
    auto ctx = lookupOutput(rawHandle);
    if (!ctx || ctx->sampleRate <= 0) return 0;
    return (ctx->playedFrames.load(std::memory_order_relaxed) * 1000) / static_cast<int64_t>(ctx->sampleRate);
}

void joyeer_audio_output_close(int64_t rawHandle) {
    if (rawHandle <= 0) return;
    std::shared_ptr<AudioOutputContext> ctx;
    {
        std::lock_guard<std::mutex> lock(gOutputTableMutex);
        auto it = gOutputTable.find(rawHandle);
        if (it != gOutputTable.end()) {
            ctx = std::move(it->second);
            gOutputTable.erase(it);
        }
    }
    if (ctx) {
        ctx->stop();
    }
}

void joyeer_audio_sleep_ms(int32_t ms) {
    if (ms > 0) {
        Sleep(static_cast<DWORD>(ms));
    }
}

} // extern "C"
