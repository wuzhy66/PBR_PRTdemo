#include "realtime_capture.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "realtime capture test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}
}

int main()
{
    const std::string path = "prt-render-state-test.jsonl";
    std::remove(path.c_str());

    PrtRealtimeCapture::State state;
    state.cameraPosition = glm::vec3(1.0f, 2.0f, 3.0f);
    state.cameraYaw = -90.0f;
    state.cameraPitch = -12.0f;
    state.lightPosition = glm::vec3(4.0f, 5.0f, 6.0f);
    state.lightIntensity = glm::vec3(150.0f);

    std::string id;
    bool duplicate = false;
    require(PrtRealtimeCapture::appendTestCase(path, state, id, duplicate), "首次写入应成功");
    require(!duplicate, "首次写入不应标记为 duplicate");
    require(PrtRealtimeCapture::appendTestCase(path, state, id, duplicate), "重复写入应成功");
    require(duplicate, "相同 render state 应被识别为 duplicate");

    PrtRealtimeCapture::State brighterState = state;
    brighterState.lightIntensity = glm::vec3(160.0f);
    require(PrtRealtimeCapture::appendTestCase(path, brighterState, id, duplicate),
        "不同 light intensity 应写入");
    require(!duplicate, "不同 light intensity 不应被识别为 duplicate");

    PrtRealtimeCapture::State earlierState = state;
    earlierState.cameraPosition.x = 0.0f;
    require(PrtRealtimeCapture::appendTestCase(path, earlierState, id, duplicate), "不同 pose 应写入");
    require(!duplicate, "不同 pose 不应标记为 duplicate");

    std::ifstream input(path.c_str(), std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    const std::string record = contents.str();
    require(record.find("\"camera\"") != std::string::npos, "应包含 camera");
    require(record.find("\"light\"") != std::string::npos, "应包含 light");
    require(record.find("\"intensity\":[150.0000000,150.0000000,150.0000000]")
        != std::string::npos, "应包含采集时的 light intensity");
    require(record.find("\"id\"") == std::string::npos, "test set 不应保存 ID");
    require(record.find("time") == std::string::npos, "test set 不应保存采集时间");
    require(record.find("image") == std::string::npos, "test set 不应保存 image path");
    require(static_cast<std::size_t>(std::count(record.begin(), record.end(), '\n')) == 3,
        "应保存三个不同 render state");
    require(record.find("\"position\":[0.0000000") < record.find("\"position\":[1.0000000"),
        "记录应按 render state 排序，而不是保存采集顺序");

    const std::string outputRoot = "prt-realtime-capture-output";
    const std::string existingCase = PrtRealtimeCapture::joinPath(
        PrtRealtimeCapture::joinPath(outputRoot, "cases"), "case-existing");
    require(PrtRealtimeCapture::createDirectories(existingCase), "应能创建 existing case fixture");
    const std::vector<float> onePixel(3u, 0.0f);
    require(!PrtRealtimeCapture::captureFrame(
        outputRoot, "case-existing", state, 1, 1, onePixel, onePixel),
        "existing case directory 必须在写出前被拒绝");

    const std::string staleTemporaryCase = PrtRealtimeCapture::joinPath(
        PrtRealtimeCapture::joinPath(outputRoot, "cases"), ".case-stale.tmp");
    require(PrtRealtimeCapture::createDirectories(staleTemporaryCase),
        "应能创建 stale temporary fixture");
    require(!PrtRealtimeCapture::captureFrame(
        outputRoot, "case-stale", state, 1, 1, onePixel, onePixel),
        "stale temporary directory 必须在写出前被拒绝");

    const std::string publishedCase = PrtRealtimeCapture::joinPath(
        PrtRealtimeCapture::joinPath(outputRoot, "cases"), "case-published");
    require(PrtRealtimeCapture::captureFrame(
        outputRoot, "case-published", state, 1, 1, onePixel, onePixel),
        "完整 capture 应通过 temporary directory 原子发布");
    require(PrtRealtimeCapture::directoryExists(publishedCase),
        "成功后最终 case directory 必须存在");
    require(!PrtRealtimeCapture::directoryExists(PrtRealtimeCapture::joinPath(
        PrtRealtimeCapture::joinPath(outputRoot, "cases"), ".case-published.tmp")),
        "成功 publish 后不得残留 temporary directory");

    require(PrtRealtimeCapture::displayEncodeChannel(0.0f) == 0,
        "zero linear value 应编码为 sRGB 0");
    require(PrtRealtimeCapture::displayEncodeChannel(1.0f) == 188,
        "linear 1 经 Reinhard 后应编码为 sRGB8 188");
    require(PrtRealtimeCapture::displayEncodeChannel(-1.0f) == 0,
        "negative linear value 应在 display transform 前 clamp 到 0");
    const std::vector<float> displayFixture = { 0.0f, 1.0f, 3.0f };
    const std::vector<unsigned char> encoded = PrtRealtimeCapture::encodeDisplayRgb(displayFixture);
    require(encoded.size() == 3u && encoded[0] == 0 && encoded[1] == 188 && encoded[2] == 225,
        "CPU display encoding 必须匹配 Reinhard + exact sRGB + nearest RGB8");

    input.close();
    std::remove(path.c_str());
    PrtRealtimeCapture::removePartialCapture(publishedCase);
#ifdef _WIN32
    _rmdir(staleTemporaryCase.c_str());
    _rmdir(existingCase.c_str());
    _rmdir(PrtRealtimeCapture::joinPath(outputRoot, "cases").c_str());
    _rmdir(outputRoot.c_str());
#else
    rmdir(staleTemporaryCase.c_str());
    rmdir(existingCase.c_str());
    rmdir(PrtRealtimeCapture::joinPath(outputRoot, "cases").c_str());
    rmdir(outputRoot.c_str());
#endif
    std::cout << "realtime render-state capture tests passed\n";
    return EXIT_SUCCESS;
}
