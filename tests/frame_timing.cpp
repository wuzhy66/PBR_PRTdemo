#include "frame_timing.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
    bool nearlyEqual(double left, double right, double tolerance)
    {
        return std::fabs(left - right) <= tolerance;
    }

    void require(bool condition, const char* message)
    {
        if (!condition)
        {
            std::cerr << "frame timing test failed: " << message << '\n';
            std::exit(EXIT_FAILURE);
        }
    }
}

int main()
{
    PrtTiming::FrameStatistics statistics(30);
    PrtTiming::FrameReport report = {};

    for (int frame = 0; frame < 29; ++frame)
        require(!statistics.addFrame(1.0 / 60.0, report), "不应在第 30 帧前输出");

    require(statistics.addFrame(1.0 / 60.0, report), "第 30 帧应输出一次");
    require(report.sampleCount == 30, "sample count 应为 30");
    require(nearlyEqual(report.elapsedSeconds, 0.5, 1e-12), "30 帧耗时应为 0.5 秒");
    require(nearlyEqual(report.averageFrameMilliseconds, 1000.0 / 60.0, 1e-9),
        "平均帧时间应为 16.67 ms");
    require(nearlyEqual(report.framesPerSecond, 60.0, 1e-9), "FPS 应为 60");

    require(!statistics.addFrame(0.25, report), "输出后计数器应重置");
    require(!statistics.addFrame(-1.0, report), "负 elapsed time 应被忽略");

    std::cout << "frame timing tests passed\n";
    return EXIT_SUCCESS;
}
