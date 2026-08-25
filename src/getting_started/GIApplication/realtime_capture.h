#ifndef PRT_REALTIME_CAPTURE_H
#define PRT_REALTIME_CAPTURE_H

#include <glad/glad.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

namespace PrtRealtimeCapture
{
struct State
{
    glm::vec3 cameraPosition;
    float cameraYaw;
    float cameraPitch;
    glm::vec3 lightPosition;
    glm::vec3 lightIntensity;
};

inline std::string joinPath(const std::string& directory, const std::string& filename)
{
    if (directory.empty())
        return filename;
    const char tail = directory[directory.size() - 1];
    return directory + (tail == '/' || tail == '\\' ? "" : "/") + filename;
}

inline bool directoryExists(const std::string& path)
{
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesA(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat info;
    return stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
#endif
}

inline bool createDirectory(const std::string& path)
{
    if (path.empty() || directoryExists(path))
        return true;
#ifdef _WIN32
    return _mkdir(path.c_str()) == 0 || directoryExists(path);
#else
    return mkdir(path.c_str(), 0755) == 0 || directoryExists(path);
#endif
}

inline bool createDirectories(const std::string& path)
{
    std::string current;
    for (std::size_t index = 0; index < path.size(); ++index)
    {
        const char value = path[index];
        current.push_back(value);
        if ((value == '/' || value == '\\') && current.size() > 1
            && !(current.size() == 3 && current[1] == ':'))
        {
            if (!createDirectory(current.substr(0, current.size() - 1)))
                return false;
        }
    }
    return createDirectory(current);
}


inline std::string parentPath(const std::string& path)
{
    const std::size_t separator = path.find_last_of("/\\");
    return separator == std::string::npos ? std::string() : path.substr(0, separator);
}

inline bool removeFileIfPresent(const std::string& path)
{
    return std::remove(path.c_str()) == 0 || errno == ENOENT;
}

inline bool removeDirectoryIfPresent(const std::string& path)
{
#ifdef _WIN32
    return _rmdir(path.c_str()) == 0 || errno == ENOENT;
#else
    return rmdir(path.c_str()) == 0 || errno == ENOENT;
#endif
}

inline void cleanupCaseDirectory(const std::string& caseDirectory)
{
    removeFileIfPresent(joinPath(caseDirectory, "realtime.png"));
    removeFileIfPresent(joinPath(caseDirectory, "indirect-linear.pfm"));
    removeFileIfPresent(joinPath(caseDirectory, "state.json"));
    removeFileIfPresent(joinPath(caseDirectory, "realtime.png.tmp"));
    removeFileIfPresent(joinPath(caseDirectory, "indirect-linear.pfm.tmp"));
    removeFileIfPresent(joinPath(caseDirectory, "state.json.tmp"));
    removeDirectoryIfPresent(caseDirectory);
}

inline bool commitFile(const std::string& temporaryPath, const std::string& finalPath)
{
#ifdef _WIN32
    return MoveFileExA(temporaryPath.c_str(), finalPath.c_str(),
        MOVEFILE_WRITE_THROUGH) != 0;
#else
    return std::rename(temporaryPath.c_str(), finalPath.c_str()) == 0;
#endif
}

inline std::string statePayload(const State& state)
{
    std::ostringstream output;
    output << std::fixed << std::setprecision(7)
        << "{\"camera\":{\"position\":["
        << state.cameraPosition.x << ',' << state.cameraPosition.y << ',' << state.cameraPosition.z
        << "],\"yawDegrees\":" << state.cameraYaw
        << ",\"pitchDegrees\":" << state.cameraPitch
        << "},\"light\":{\"position\":["
        << state.lightPosition.x << ',' << state.lightPosition.y << ',' << state.lightPosition.z
        << "],\"intensity\":["
        << state.lightIntensity.x << ',' << state.lightIntensity.y << ',' << state.lightIntensity.z
        << "]}}";
    return output.str();
}

inline std::string stateId(const State& state)
{
    const std::string payload = statePayload(state);
    std::uint64_t hash = UINT64_C(14695981039346656037);
    for (std::size_t index = 0; index < payload.size(); ++index)
    {
        hash ^= static_cast<unsigned char>(payload[index]);
        hash *= UINT64_C(1099511628211);
    }
    std::ostringstream output;
    output << "case-" << std::hex << std::setw(16) << std::setfill('0') << hash;
    return output.str();
}

inline std::string stateRecord(const State& state, const std::string& id)
{
    const std::string payload = statePayload(state);
    return std::string("{\"id\":\"") + id + "\"," + payload.substr(1);
}

// Test set 只包含 camera pose 与 light position/intensity。ID 由完整输入状态决定，
// 不使用 wall clock 或采集顺序。
inline bool appendTestCase(const std::string& testSetPath, const State& state,
    std::string& capturedCaseId, bool& duplicate)
{
    capturedCaseId = stateId(state);
    duplicate = false;
    const std::string payload = statePayload(state);
    const std::string directory = parentPath(testSetPath);
    if (!directory.empty() && !createDirectories(directory))
        return false;

    std::vector<std::string> records;
    std::ifstream existing(testSetPath.c_str(), std::ios::binary);
    if (existing.good())
    {
        std::string record;
        while (std::getline(existing, record))
        {
            if (record.empty())
                continue;
            if (record == payload)
            {
                duplicate = true;
                return true;
            }
            records.push_back(record);
        }
    }

    // Canonical sort 去除 append order，避免通过记录顺序推断相对采集时间。
    records.push_back(payload);
    std::sort(records.begin(), records.end());
    std::ofstream output(testSetPath.c_str(), std::ios::binary | std::ios::trunc);
    for (std::size_t index = 0; index < records.size(); ++index)
    {
        output << records[index] << '\n';
        if (!output.good())
        {
            return false;
        }
    }
    return output.good();
}

inline std::uint32_t crc32(const unsigned char* data, std::size_t length)
{
    std::uint32_t crc = UINT32_C(0xffffffff);
    for (std::size_t index = 0; index < length; ++index)
    {
        crc ^= data[index];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320)
                & static_cast<std::uint32_t>(-(static_cast<int>(crc & 1u))));
    }
    return ~crc;
}

inline void appendBigEndian(std::vector<unsigned char>& output, std::uint32_t value)
{
    output.push_back(static_cast<unsigned char>((value >> 24) & 0xff));
    output.push_back(static_cast<unsigned char>((value >> 16) & 0xff));
    output.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
    output.push_back(static_cast<unsigned char>(value & 0xff));
}

inline void appendChunk(std::vector<unsigned char>& png, const char type[4],
    const std::vector<unsigned char>& payload)
{
    appendBigEndian(png, static_cast<std::uint32_t>(payload.size()));
    const std::size_t crcStart = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), payload.begin(), payload.end());
    appendBigEndian(png, crc32(&png[crcStart], png.size() - crcStart));
}

inline unsigned char encodeDisplayChannel(float linearValue)
{
    const float nonNegative = std::max(linearValue, 0.0f);
    const float mapped = nonNegative / (nonNegative + 1.0f);
    const float srgb = mapped <= 0.0031308f
        ? 12.92f * mapped
        : 1.055f * std::pow(mapped, 1.0f / 2.4f) - 0.055f;
    const float quantized = std::floor(std::min(std::max(srgb, 0.0f), 1.0f) * 255.0f + 0.5f);
    return static_cast<unsigned char>(quantized);
}

inline bool writeRgbPng(const std::string& path, const std::vector<unsigned char>& rgb,
    int width, int height)
{
    std::vector<unsigned char> raw;
    raw.reserve(static_cast<std::size_t>(height) * (static_cast<std::size_t>(width) * 3u + 1u));
    for (int y = 0; y < height; ++y)
    {
        raw.push_back(0);
        const int sourceY = height - 1 - y;
        const std::size_t rowStart = static_cast<std::size_t>(sourceY) * width * 3u;
        raw.insert(raw.end(), rgb.begin() + rowStart, rgb.begin() + rowStart + width * 3u);
    }

    std::vector<unsigned char> zlib;
    zlib.push_back(0x78);
    zlib.push_back(0x01);
    std::size_t offset = 0;
    while (offset < raw.size())
    {
        const std::size_t count = std::min<std::size_t>(65535u, raw.size() - offset);
        const bool finalBlock = offset + count == raw.size();
        zlib.push_back(finalBlock ? 0x01 : 0x00);
        const std::uint16_t length = static_cast<std::uint16_t>(count);
        const std::uint16_t inverse = static_cast<std::uint16_t>(~length);
        zlib.push_back(static_cast<unsigned char>(length & 0xff));
        zlib.push_back(static_cast<unsigned char>((length >> 8) & 0xff));
        zlib.push_back(static_cast<unsigned char>(inverse & 0xff));
        zlib.push_back(static_cast<unsigned char>((inverse >> 8) & 0xff));
        zlib.insert(zlib.end(), raw.begin() + offset, raw.begin() + offset + count);
        offset += count;
    }
    std::uint32_t a = 1, b = 0;
    for (std::size_t index = 0; index < raw.size(); ++index)
    {
        a = (a + raw[index]) % 65521u;
        b = (b + a) % 65521u;
    }
    appendBigEndian(zlib, (b << 16) | a);

    std::vector<unsigned char> png;
    const unsigned char signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    png.insert(png.end(), signature, signature + 8);
    std::vector<unsigned char> ihdr;
    appendBigEndian(ihdr, static_cast<std::uint32_t>(width));
    appendBigEndian(ihdr, static_cast<std::uint32_t>(height));
    ihdr.push_back(8); ihdr.push_back(2); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    appendChunk(png, "IHDR", ihdr);
    appendChunk(png, "IDAT", zlib);
    appendChunk(png, "IEND", std::vector<unsigned char>());
    std::ofstream file(path.c_str(), std::ios::binary);
    file.write(reinterpret_cast<const char*>(&png[0]), static_cast<std::streamsize>(png.size()));
    file.flush();
    const bool succeeded = file.good();
    file.close();
    return succeeded && !file.fail();
}

inline bool writeRgbPfm(const std::string& path, const std::vector<float>& rgb,
    int width, int height)
{
    std::ofstream file(path.c_str(), std::ios::binary);
    file << "PF\n" << width << ' ' << height << "\n-1.0\n";
    for (int y = 0; y < height; ++y)
    {
        const std::size_t rowStart = static_cast<std::size_t>(y) * width * 3u;
        file.write(reinterpret_cast<const char*>(&rgb[rowStart]),
            static_cast<std::streamsize>(width * 3u * sizeof(float)));
    }
    file.flush();
    const bool succeeded = file.good();
    file.close();
    return succeeded && !file.fail();
}

// 自动化运行时按需导出 realtime buffers；不会修改 render-state test set。
inline bool captureFrame(const std::string& outputRoot, const std::string& caseId,
    const State& state, int width, int height, const std::vector<float>& combinedLinear,
    const std::vector<float>& indirectLinear)
{
    const std::size_t valueCount = static_cast<std::size_t>(width) * height * 3u;
    if (outputRoot.empty() || caseId.empty()
        || combinedLinear.size() != valueCount || indirectLinear.size() != valueCount)
    {
        return false;
    }
    const std::string caseDirectory = joinPath(joinPath(outputRoot, "cases"), caseId);
    // 拒绝复用 case directory，避免旧文件与本次失败的 export 混在一起。
    if (directoryExists(caseDirectory) || !createDirectories(caseDirectory))
        return false;

    std::vector<unsigned char> pixels(valueCount);
    for (std::size_t index = 0; index < valueCount; ++index)
    {
        if (!std::isfinite(combinedLinear[index]) || !std::isfinite(indirectLinear[index]))
        {
            cleanupCaseDirectory(caseDirectory);
            return false;
        }
        pixels[index] = encodeDisplayChannel(combinedLinear[index]);
    }
    const std::string realtimePath = joinPath(caseDirectory, "realtime.png");
    const std::string indirectPath = joinPath(caseDirectory, "indirect-linear.pfm");
    const std::string statePath = joinPath(caseDirectory, "state.json");
    const std::string realtimeTemporaryPath = realtimePath + ".tmp";
    const std::string indirectTemporaryPath = indirectPath + ".tmp";
    const std::string stateTemporaryPath = statePath + ".tmp";
    if (!writeRgbPng(realtimeTemporaryPath, pixels, width, height)
        || !writeRgbPfm(indirectTemporaryPath, indirectLinear, width, height))
    {
        cleanupCaseDirectory(caseDirectory);
        return false;
    }

    std::ofstream metadata(stateTemporaryPath.c_str(), std::ios::binary);
    metadata << stateRecord(state, caseId) << '\n';
    metadata.flush();
    const bool succeeded = metadata.good();
    metadata.close();
    if (!succeeded || metadata.fail()
        || !commitFile(realtimeTemporaryPath, realtimePath)
        || !commitFile(indirectTemporaryPath, indirectPath)
        || !commitFile(stateTemporaryPath, statePath))
    {
        cleanupCaseDirectory(caseDirectory);
        return false;
    }
    return true;
}
}

#endif
