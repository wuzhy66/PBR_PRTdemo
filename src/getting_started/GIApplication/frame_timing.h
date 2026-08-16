#ifndef PRT_FRAME_TIMING_H
#define PRT_FRAME_TIMING_H

#include <chrono>
#include <cstddef>
#include <thread>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace PrtTiming
{
    struct FrameReport
    {
        std::size_t sampleCount;
        double elapsedSeconds;
        double averageFrameMilliseconds;
        double framesPerSecond;
    };

    class FrameStatistics
    {
    public:
        explicit FrameStatistics(std::size_t reportEveryFrames)
            : reportEveryFrames_(reportEveryFrames), frameCount_(0), elapsedSeconds_(0.0)
        {
        }

        bool addFrame(double elapsedSeconds, FrameReport& report)
        {
            if (elapsedSeconds < 0.0 || reportEveryFrames_ == 0)
                return false;

            elapsedSeconds_ += elapsedSeconds;
            ++frameCount_;
            if (frameCount_ < reportEveryFrames_)
                return false;

            report.sampleCount = frameCount_;
            report.elapsedSeconds = elapsedSeconds_;
            report.averageFrameMilliseconds = elapsedSeconds_ * 1000.0 / static_cast<double>(frameCount_);
            report.framesPerSecond = elapsedSeconds_ > 0.0
                ? static_cast<double>(frameCount_) / elapsedSeconds_
                : 0.0;

            frameCount_ = 0;
            elapsedSeconds_ = 0.0;
            return true;
        }

    private:
        std::size_t reportEveryFrames_;
        std::size_t frameCount_;
        double elapsedSeconds_;
    };

    class FrameLimiter
    {
    public:
        typedef std::chrono::steady_clock Clock;

        explicit FrameLimiter(double maximumFramesPerSecond)
            : frameDuration_(std::chrono::duration_cast<Clock::duration>(
                  std::chrono::duration<double>(1.0 / maximumFramesPerSecond)))
#if defined(_WIN32)
            , waitableTimer_(CreateWaitableTimerExW(
                  nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS))
#endif
        {
#if defined(_WIN32)
            // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 不受默认约 15.6 ms system timer
            // granularity 影响；旧版 Windows 不支持时退回普通 waitable timer。
            if (waitableTimer_ == nullptr)
                waitableTimer_ = CreateWaitableTimerW(nullptr, TRUE, nullptr);
#endif
        }

        ~FrameLimiter()
        {
#if defined(_WIN32)
            if (waitableTimer_ != nullptr)
                CloseHandle(waitableTimer_);
#endif
        }

        void waitUntilFrameDeadline(const Clock::time_point& frameStart)
        {
            const Clock::time_point deadline = frameStart + frameDuration_;
            const Clock::duration finalYieldWindow =
                std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(500));

            Clock::time_point now = Clock::now();
            if (now + finalYieldWindow < deadline)
                sleepFor(deadline - now - finalYieldWindow);

            // 只在最后 0.5 ms 内 yield，避免 Sleep overshoot，同时不持续占满一个 CPU core。
            while (Clock::now() < deadline)
                std::this_thread::yield();
        }

    private:
        void sleepFor(const Clock::duration& duration)
        {
#if defined(_WIN32)
            if (waitableTimer_ != nullptr)
            {
                const std::chrono::nanoseconds nanoseconds =
                    std::chrono::duration_cast<std::chrono::nanoseconds>(duration);
                LARGE_INTEGER dueTime;
                dueTime.QuadPart = -static_cast<LONGLONG>((nanoseconds.count() + 99) / 100);
                if (dueTime.QuadPart == 0)
                    dueTime.QuadPart = -1;

                if (SetWaitableTimer(waitableTimer_, &dueTime, 0, nullptr, nullptr, FALSE) != 0
                    && WaitForSingleObject(waitableTimer_, INFINITE) == WAIT_OBJECT_0)
                {
                    return;
                }
            }
#endif
            std::this_thread::sleep_for(duration);
        }

        Clock::duration frameDuration_;
#if defined(_WIN32)
        HANDLE waitableTimer_;
#endif

        FrameLimiter(const FrameLimiter&);
        FrameLimiter& operator=(const FrameLimiter&);
    };
}

#endif
