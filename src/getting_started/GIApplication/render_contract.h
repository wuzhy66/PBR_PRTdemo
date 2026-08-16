#ifndef PRT_RENDER_CONTRACT_H
#define PRT_RENDER_CONTRACT_H

#include <glm/glm.hpp>

// realtime-render-contract.json 的 compile-time mirror。外部 runner 校验 JSON；
// renderer 和 unit test 共用本文件，防止关键测试参数在实现中发生 drift。
namespace PrtRenderContract
{
static const unsigned int OutputWidth = 800;
static const unsigned int OutputHeight = 600;
static const unsigned int SsaaScale = 2;
static const float VerticalFovDegrees = 45.0f;
static const float NearPlane = 0.1f;
static const float FarPlane = 100.0f;

static const glm::vec3 DefaultLightIntensity(150.0f, 150.0f, 150.0f);
static const float MinimumLightIntensity = 0.0f;
static const float MaximumLightIntensity = 500.0f;
static const float LightIntensityStep = 10.0f;
static const float MaterialMetallic = 0.0f;
static const float MaterialRoughness = 1.0f;
static const float MaterialIor = 1.5f;
static const float MaterialAo = 1.0f;

static const glm::vec3 WallAlbedos[6] = {
    glm::vec3(0.5f, 0.0f, 0.0f),
    glm::vec3(0.5f, 0.5f, 0.5f),
    glm::vec3(0.0f, 0.5f, 0.0f),
    glm::vec3(0.5f, 0.5f, 0.5f),
    glm::vec3(0.0f, 0.0f, 0.5f),
    glm::vec3(0.5f, 0.5f, 0.5f)
};

static const glm::vec3 WallPositions[6] = {
    glm::vec3(0.0f, 0.0f, 10.0f),
    glm::vec3(0.0f, 0.0f, 0.0f),
    glm::vec3(0.0f, 0.0f, -10.0f),
    glm::vec3(0.0f, 10.0f, 0.0f),
    glm::vec3(10.0f, 0.0f, 0.0f),
    glm::vec3(-10.0f, 0.0f, 0.0f)
};

static const glm::vec3 CubeAlbedo(0.5f, 0.5f, 0.5f);
static const glm::vec3 CubePositions[6] = {
    glm::vec3(7.0f, 1.0f, 6.0f),
    glm::vec3(7.0f, 1.0f, 0.0f),
    glm::vec3(7.0f, 1.0f, -6.0f),
    glm::vec3(-7.0f, 1.0f, 6.0f),
    glm::vec3(-7.0f, 1.0f, 0.0f),
    glm::vec3(-7.0f, 1.0f, -6.0f)
};
}

#endif
