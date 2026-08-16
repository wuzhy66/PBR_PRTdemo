#ifndef PRT_RENDERDOC_CAPTURE_H
#define PRT_RENDERDOC_CAPTURE_H

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__) || defined(__FreeBSD__)
#include <dlfcn.h>
#endif

namespace PrtRenderDoc
{

#if defined(_WIN32)
#define PRT_RENDERDOC_CC __cdecl
#else
#define PRT_RENDERDOC_CC
#endif

// RenderDoc 1.0.0 API 的稳定 prefix。这里只声明 TriggerCapture 之前的字段，
// 保持 runtime integration 可选，不要求开发机器安装 RenderDoc SDK 或链接其 library。
typedef void(PRT_RENDERDOC_CC* GetApiVersionFn)(int*, int*, int*);
typedef int(PRT_RENDERDOC_CC* SetCaptureOptionU32Fn)(int, std::uint32_t);
typedef int(PRT_RENDERDOC_CC* SetCaptureOptionF32Fn)(int, float);
typedef std::uint32_t(PRT_RENDERDOC_CC* GetCaptureOptionU32Fn)(int);
typedef float(PRT_RENDERDOC_CC* GetCaptureOptionF32Fn)(int);
enum InputButton
{
    KeyNonPrintable = 0x100,
    KeyDivide,
    KeyMultiply,
    KeySubtract,
    KeyPlus,
    KeyF1,
    KeyF2,
    KeyF3,
    KeyF4,
    KeyF5,
    KeyF6
};

typedef void(PRT_RENDERDOC_CC* SetKeysFn)(InputButton*, int);
typedef std::uint32_t(PRT_RENDERDOC_CC* GetOverlayBitsFn)();
typedef void(PRT_RENDERDOC_CC* MaskOverlayBitsFn)(std::uint32_t, std::uint32_t);
typedef void(PRT_RENDERDOC_CC* VoidFn)();
typedef void(PRT_RENDERDOC_CC* SetCaptureFilePathTemplateFn)(const char*);
typedef const char*(PRT_RENDERDOC_CC* GetCaptureFilePathTemplateFn)();
typedef std::uint32_t(PRT_RENDERDOC_CC* GetNumCapturesFn)();
typedef std::uint32_t(PRT_RENDERDOC_CC* GetCaptureFn)(
    std::uint32_t, char*, std::uint32_t*, std::uint64_t*);

struct Api100
{
    GetApiVersionFn GetAPIVersion;
    SetCaptureOptionU32Fn SetCaptureOptionU32;
    SetCaptureOptionF32Fn SetCaptureOptionF32;
    GetCaptureOptionU32Fn GetCaptureOptionU32;
    GetCaptureOptionF32Fn GetCaptureOptionF32;
    SetKeysFn SetFocusToggleKeys;
    SetKeysFn SetCaptureKeys;
    GetOverlayBitsFn GetOverlayBits;
    MaskOverlayBitsFn MaskOverlayBits;
    VoidFn Shutdown;
    VoidFn UnloadCrashHandler;
    SetCaptureFilePathTemplateFn SetCaptureFilePathTemplate;
    GetCaptureFilePathTemplateFn GetCaptureFilePathTemplate;
    GetNumCapturesFn GetNumCaptures;
    GetCaptureFn GetCapture;
};

typedef int(PRT_RENDERDOC_CC* GetApiFn)(int, void**);

class CaptureController
{
public:
    CaptureController() : api_(NULL), knownCaptureCount_(0)
    {
    }

    void initialize(const std::string& capturePathTemplate)
    {
        capturePathTemplate_ = capturePathTemplate;
        if (!tryConnect())
        {
            std::cout
                << "RenderDoc capture: 未连接；请通过 python tools/launch_renderdoc.py 或 RenderDoc UI 启动程序，F6 抓帧。\n";
        }
    }

    void pollCompletedCaptures()
    {
        if (api_ == NULL)
            return;

        const std::uint32_t captureCount = api_->GetNumCaptures();
        while (knownCaptureCount_ < captureCount)
        {
            std::cout << "RenderDoc capture saved";
            const std::string capturePath = getCapturePath(knownCaptureCount_);
            if (!capturePath.empty())
                std::cout << ": " << capturePath;
            std::cout << '\n';
            ++knownCaptureCount_;
        }
    }

private:
    static GetApiFn findGetApi()
    {
#if defined(_WIN32)
        // 不主动 LoadLibrary：RenderDoc 必须在 graphics API 初始化前 launch/inject 才能可靠 hook。
        HMODULE module = GetModuleHandleA("renderdoc.dll");
        if (module == NULL)
            return NULL;
        return reinterpret_cast<GetApiFn>(GetProcAddress(module, "RENDERDOC_GetAPI"));
#elif defined(__linux__) || defined(__FreeBSD__)
        return reinterpret_cast<GetApiFn>(dlsym(RTLD_DEFAULT, "RENDERDOC_GetAPI"));
#else
        return NULL;
#endif
    }

    bool tryConnect()
    {
        if (api_ != NULL)
            return true;

        GetApiFn getApi = findGetApi();
        if (getApi == NULL)
            return false;

        void* api = NULL;
        const int apiVersion100 = 10000;
        if (getApi(apiVersion100, &api) != 1 || api == NULL)
            return false;

        api_ = static_cast<Api100*>(api);
        InputButton captureKey = KeyF6;
        api_->SetCaptureKeys(&captureKey, 1);
        if (!capturePathTemplate_.empty())
            api_->SetCaptureFilePathTemplate(capturePathTemplate_.c_str());
        knownCaptureCount_ = api_->GetNumCaptures();

        int major = 0;
        int minor = 0;
        int patch = 0;
        api_->GetAPIVersion(&major, &minor, &patch);
        std::cout << "RenderDoc capture: connected to API "
                  << major << '.' << minor << '.' << patch
                  << "; press F6 to capture a frame.\n";
        return true;
    }

    std::string getCapturePath(std::uint32_t index) const
    {
        std::uint32_t pathLength = 0;
        std::uint64_t timestamp = 0;
        if (api_->GetCapture(index, NULL, &pathLength, &timestamp) != 1 || pathLength == 0)
            return std::string();

        std::vector<char> path(pathLength + 1, '\0');
        std::uint32_t bufferLength = static_cast<std::uint32_t>(path.size());
        if (api_->GetCapture(index, &path[0], &bufferLength, &timestamp) != 1)
            return std::string();
        return std::string(&path[0]);
    }

    Api100* api_;
    std::uint32_t knownCaptureCount_;
    std::string capturePathTemplate_;
};

#undef PRT_RENDERDOC_CC

} // namespace PrtRenderDoc

#endif
