#include "render_contract.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
void require(bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << "render contract test failed: " << message << '\n';
        std::exit(EXIT_FAILURE);
    }
}

bool equal(const glm::vec3& actual, const glm::vec3& expected)
{
    return glm::length(actual - expected) <= 1.0e-6f;
}
}

int main()
{
    require(PrtRenderContract::OutputWidth == 800 && PrtRenderContract::OutputHeight == 600,
        "output 与 viewport 必须是 800x600");
    require(PrtRenderContract::SsaaScale == 2, "必须使用 deterministic 2x2 SSAA");
    require(std::fabs(PrtRenderContract::VerticalFovDegrees - 45.0f) <= 1.0e-6f,
        "vertical FOV 必须是 45 degrees");
    require(std::fabs(PrtRenderContract::NearPlane - 0.1f) <= 1.0e-6f
        && std::fabs(PrtRenderContract::FarPlane - 100.0f) <= 1.0e-6f,
        "camera clipping planes 不一致");
    require(equal(PrtRenderContract::DefaultLightIntensity, glm::vec3(150.0f))
        && PrtRenderContract::MinimumLightIntensity == 0.0f
        && PrtRenderContract::MaximumLightIntensity == 500.0f
        && PrtRenderContract::LightIntensityStep == 10.0f,
        "point-light intensity contract 不一致");
    require(PrtRenderContract::MaterialMetallic == 0.0f
        && PrtRenderContract::MaterialRoughness == 1.0f
        && PrtRenderContract::MaterialIor == 1.5f
        && PrtRenderContract::MaterialAo == 1.0f,
        "PBR material 不一致");
    require(equal(PrtRenderContract::WallAlbedos[0], glm::vec3(0.5f, 0.0f, 0.0f))
        && equal(PrtRenderContract::WallAlbedos[2], glm::vec3(0.0f, 0.5f, 0.0f))
        && equal(PrtRenderContract::WallAlbedos[4], glm::vec3(0.0f, 0.0f, 0.5f)),
        "room albedo 不一致");
    require(equal(PrtRenderContract::CubePositions[0], glm::vec3(7.0f, 1.0f, 6.0f))
        && equal(PrtRenderContract::CubePositions[5], glm::vec3(-7.0f, 1.0f, -6.0f))
        && equal(PrtRenderContract::CubeAlbedo, glm::vec3(0.5f)),
        "cube scene contract 不一致");
    std::cout << "realtime render contract tests passed\n";
    return EXIT_SUCCESS;
}
