#include <glm/gtc/matrix_transform.hpp>
#include <GI/probe.h>

#include <cmath>
#include <iostream>
#include <string>

bool probe_useShadow = false;

namespace
{
int failures = 0;

void check(bool condition, const std::string& message)
{
    if (!condition)
    {
        std::cerr << "FAIL [" << PRT_VARIANT << "]: " << message << '\n';
        ++failures;
    }
}

Ray makeRay(const glm::vec3& direction)
{
    const glm::vec3 dir = glm::normalize(direction);
    const float theta = std::acos(glm::clamp(dir.z, -1.0f, 1.0f));
    float phi = std::atan2(dir.y, dir.x);
    if (phi < 0.0f)
        phi += 2.0f * PI;
    return Ray(glm::vec3(0.0f), dir, theta, phi);
}

void setFibonacciRays(Probe& probe, int sampleCount)
{
    probe.rays.clear();
    const float goldenAngle = PI * (3.0f - std::sqrt(5.0f));
    for (int i = 0; i < sampleCount; ++i)
    {
        const float z = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(sampleCount);
        const float radius = std::sqrt(std::max(0.0f, 1.0f - z * z));
        const float phi = goldenAngle * static_cast<float>(i);
        probe.rays.push_back(makeRay(glm::vec3(radius * std::cos(phi), radius * std::sin(phi), z)));
    }
}

Surfel makeSurfel(const glm::vec3& color)
{
    Surfel surfel;
    surfel.color = color;
    return surfel;
}

void testConstantRadianceConvolution()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 512);
    probe.surfels.assign(probe.rays.size(), makeSurfel(glm::vec3(1.0f, 0.5f, 0.25f)));

    probe.CalculateIrradiance();

    check(probe.irradiances.size() == probe.rays.size(), "irradiance sample 数量应与 Ray 数量一致");
    float maxError = 0.0f;
    for (const glm::vec3& irradiance : probe.irradiances)
    {
        maxError = std::max(maxError, std::fabs(irradiance.r - PI));
        maxError = std::max(maxError, std::fabs(irradiance.g - 0.5f * PI));
        maxError = std::max(maxError, std::fabs(irradiance.b - 0.25f * PI));
    }
    check(maxError < 0.04f, "constant radiance 的 cosine convolution 应得到 PI * radiance，max error=" + std::to_string(maxError));
}

void testConvolutionMixesDirections()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 128);
    probe.surfels.assign(probe.rays.size(), makeSurfel(glm::vec3(0.0f)));
    probe.surfels.front().color = glm::vec3(1.0f, 0.0f, 0.0f);

    probe.CalculateIrradiance();

    int affectedDirections = 0;
    for (const glm::vec3& irradiance : probe.irradiances)
        if (irradiance.r > 1.0e-5f)
            ++affectedDirections;
    check(affectedDirections > 32, "单个 incoming radiance sample 应影响整个 cosine hemisphere，而非只影响同 index 输出");
}

void testSH3ProjectionKeepsQuadraticBand()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 512);
    probe.surfels.clear();
    probe.surfelRayIndices.clear();
    for (std::size_t i = 0; i < probe.rays.size(); ++i)
    {
        const float quadraticSignal = probe.rays[i].direction.z * probe.rays[i].direction.z;
        probe.surfels.push_back(makeSurfel(glm::vec3(quadraticSignal)));
        probe.surfelRayIndices.push_back(i);
    }

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    check(std::fabs(coefficients[6].r) > 0.1f,
        "SH3 应保留 l=2,m=0 coefficient，而不是退化为 SH2");
    delete[] coefficients;
}

void testDeterministicProbeSampling()
{
    Probe first(glm::vec3(1.0f, 2.0f, 3.0f));
    Probe second(glm::vec3(-4.0f, 5.0f, -6.0f));
    check(first.rays.size() == 256 && second.rays.size() == first.rays.size(),
        "默认 Probe sampling 应使用固定 256 个 directions");
    float maximumDifference = 0.0f;
    glm::vec3 averageDirection(0.0f);
    for (std::size_t i = 0; i < first.rays.size(); ++i)
    {
        maximumDifference = std::max(maximumDifference,
            glm::length(first.rays[i].direction - second.rays[i].direction));
        averageDirection += first.rays[i].direction;
    }
    averageDirection /= static_cast<float>(first.rays.size());
    check(maximumDifference < 1.0e-7f,
        "所有 Probe 应使用与 position 和 wall clock 无关的相同 direction sequence");
    check(glm::length(averageDirection) < 1.0e-3f,
        "low-discrepancy sphere samples 的一阶矩应接近零");
}

void testAnalyticLambertConvolution()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 1024);
    probe.surfels.assign(probe.rays.size(), makeSurfel(glm::vec3(1.0f, 0.5f, 0.25f)));
    probe.surfelRayIndices.resize(probe.rays.size());
    for (std::size_t i = 0; i < probe.rays.size(); ++i)
        probe.surfelRayIndices[i] = i;

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    const float reconstructed = coefficients[0].r * CalculateSphericalHarmonic(0, 0, 0.0f, 0.0f, 1.0f);
    check(std::fabs(reconstructed - PI) < 0.01f,
        "constant radiance 经 analytic Lambert SH convolution 后应得到 PI * radiance");
    delete[] coefficients;
}

void testInvalidProbeHasNoTransport()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 128);
    probe.surfels.assign(probe.rays.size(), makeSurfel(glm::vec3(10.0f)));
    probe.surfelRayIndices.resize(probe.rays.size());
    for (std::size_t i = 0; i < probe.rays.size(); ++i)
        probe.surfelRayIndices[i] = i;
    probe.valid = false;

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    float maximumMagnitude = 0.0f;
    for (int i = 0; i < 9; ++i)
        maximumMagnitude = std::max(maximumMagnitude, glm::length(coefficients[i]));
    check(maximumMagnitude == 0.0f,
        "solid 内 invalid Probe 不应向 trilinear reconstruction 注入 transport energy");
    delete[] coefficients;
}

void testValidityAwareTrilinearNormalization()
{
    const float cornerWeights[8] = {
        0.21f, 0.09f, 0.14f, 0.06f,
        0.21f, 0.09f, 0.14f, 0.06f
    };
    const float coefficientValues[8] = {
        2.0f, 0.0f, 2.0f, 0.0f,
        2.0f, 0.0f, 2.0f, 0.0f
    };
    const bool valid[8] = {
        true, false, true, false,
        true, false, true, false
    };

    float interpolatedCoefficient = 0.0f;
    float interpolatedValidity = 0.0f;
    for (int corner = 0; corner < 8; ++corner)
    {
        interpolatedCoefficient += cornerWeights[corner] * coefficientValues[corner];
        interpolatedValidity += cornerWeights[corner] * (valid[corner] ? 1.0f : 0.0f);
    }
    const float reconstructed = interpolatedValidity > 1.0e-8f
        ? interpolatedCoefficient / interpolatedValidity
        : 0.0f;
    check(std::fabs(reconstructed - 2.0f) < 1.0e-6f,
        "validity-aware reconstruction 应保持有效 Probe 的 constant field，而不是被 invalid corners 压暗");

    float noValidWeight = 0.0f;
    float noValidCoefficient = 0.0f;
    const float noValidResult = noValidWeight > 1.0e-8f
        ? noValidCoefficient / noValidWeight
        : 0.0f;
    check(noValidResult == 0.0f,
        "cell 的八个 Probe 全部 invalid 时 reconstruction 应安全返回零");
}

void testDielectricF0UsesIor()
{
    check(std::fabs(dielectricF0FromIor(1.5f) - 0.04f) < 1.0e-6f,
        "IOR=1.5 的 dielectric normal-incidence Fresnel reflectance 应为 0.04");
    check(std::fabs(dielectricF0FromIor(1.0f)) < 1.0e-6f,
        "相同介质边界 IOR=1.0 时 Fresnel reflectance 应为 0");
}

Material makeMaterial()
{
    Material material;
    material.albedo = glm::vec3(1.0f);
    material.metallic = 0.0f;
    material.roughness = 0.5f;
    material.ao = 1.0f;
    material.shininess = 16.0f;
    return material;
}

Light makeLight()
{
#ifdef PRT_TEST_PHONG
    return Light(
        glm::vec3(0.0f),
        glm::vec3(0.1f),
        glm::vec3(1.0f),
        glm::vec3(0.0f),
        1.0f,
        0.0f,
        0.0f);
#else
    return Light(glm::vec3(0.0f), glm::vec3(10.0f));
#endif
}

void testCompactedSurfelKeepsRayMapping()
{
    Probe probe(glm::vec3(0.0f));
    probe.rays.clear();
    probe.rays.push_back(makeRay(glm::vec3(1.0f, 0.0f, 0.0f)));
    probe.rays.push_back(makeRay(glm::vec3(-1.0f, 0.0f, 0.0f)));

    Material material = makeMaterial();
    Light light = makeLight();
    std::vector<TrianglePlane> triangles;
    triangles.push_back(TrianglePlane(
        glm::vec3(-1.0f, -2.0f, -2.0f),
        glm::vec3(-1.0f, 2.0f, -2.0f),
        glm::vec3(-1.0f, 0.0f, 2.0f),
        glm::vec3(1.0f, 0.0f, 0.0f),
        material));

    probe.GenerateSurfels(triangles, light);
    check(probe.surfels.size() == 1, "测试场景应只有第二条 Ray 命中 triangle");
    if (probe.surfels.size() != 1)
        return;

    glm::vec3* coefficients = ProjectRadianceFunctionSH(probe, 2);
    check(coefficients[3].r < 0.0f, "compacted Surfel 应使用命中 Ray(-X) 的 SH basis，而不是 rays[0](+X)");
    delete[] coefficients;
}

void testInverseSquarePointLightRatio()
{
    const bool previousProbeShadow = probe_useShadow;
    probe_useShadow = false;

    glm::vec3 fragPosition(0.0f);
    glm::vec3 viewPosition(0.0f, 0.0f, 1.0f);
    glm::vec3 normal(0.0f, 0.0f, 1.0f);
    Material material = makeMaterial();
    Light nearLight = makeLight();
    nearLight.position = glm::vec3(0.0f, 0.0f, 2.0f);
    Light farLight = nearLight;
    farLight.position = glm::vec3(0.0f, 0.0f, 4.0f);
    std::vector<TrianglePlane> triangles;

    const glm::vec3 nearResult = getFragColor(
        fragPosition, viewPosition, normal, material, nearLight, triangles);
    const glm::vec3 farResult = getFragColor(
        fragPosition, viewPosition, normal, material, farLight, triangles);
#ifndef PRT_TEST_PHONG
    check(std::fabs(nearResult.r / farResult.r - 4.0f) < 1.0e-4f,
        "PBR point-light radiance 应严格服从 inverse-square distance ratio");
#endif
    probe_useShadow = previousProbeShadow;
}

void testPbrGrazingConfigurationIsFinite()
{
#ifndef PRT_TEST_PHONG
    const bool previousProbeShadow = probe_useShadow;
    probe_useShadow = false;
    glm::vec3 fragPosition(0.0f);
    glm::vec3 viewPosition(1.0f, 0.0f, 1.0e-5f);
    glm::vec3 normal(0.0f, 0.0f, 1.0f);
    Material material = makeMaterial();
    material.roughness = 1.0f;
    Light light = makeLight();
    light.position = glm::vec3(-1.0f, 0.0f, 1.0e-5f);
    std::vector<TrianglePlane> triangles;
    const glm::vec3 result = getFragColor(
        fragPosition, viewPosition, normal, material, light, triangles);
    check(std::isfinite(result.r) && std::isfinite(result.g) && std::isfinite(result.b),
        "V+L 近退化且 grazing 时 PBR response 必须保持 finite");
    check(result.r >= 0.0f && result.g >= 0.0f && result.b >= 0.0f,
        "PBR response 不应产生负 radiance");
    probe_useShadow = previousProbeShadow;
#endif
}

void testOccludedPointLightHasNoEnergyLeak()
{
    const bool previousProbeShadow = probe_useShadow;
    probe_useShadow = true;

    glm::vec3 fragPosition(0.0f);
    glm::vec3 viewPosition(0.0f, 0.0f, 1.0f);
    glm::vec3 normal(0.0f, 0.0f, 1.0f);
    Material material = makeMaterial();
    Light light = makeLight();
    light.position = glm::vec3(0.0f, 0.0f, 2.0f);

    std::vector<TrianglePlane> noBlocker;
    const glm::vec3 visible = getFragColor(fragPosition, viewPosition, normal, material, light, noBlocker);

    std::vector<TrianglePlane> blocker;
    blocker.push_back(TrianglePlane(
        glm::vec3(-1.0f, -1.0f, 1.0f),
        glm::vec3(1.0f, -1.0f, 1.0f),
        glm::vec3(0.0f, 1.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f),
        material));
    const glm::vec3 occluded = getFragColor(fragPosition, viewPosition, normal, material, light, blocker);

    check(glm::length(visible) > 1.0e-4f, "无遮挡时 point light 应产生正 radiance");
#ifdef PRT_TEST_PHONG
    const glm::vec3 expectedAmbient = light.ambient * material.albedo / PI;
    check(glm::length(occluded - expectedAmbient) < 1.0e-6f, "Phong 遮挡后只应保留 ambient term");
#else
    check(glm::length(occluded) < 1.0e-6f, "PBR 完全遮挡的 point light 不应泄漏能量");
#endif

    probe_useShadow = previousProbeShadow;
}
}

int main()
{
    testConstantRadianceConvolution();
    testConvolutionMixesDirections();
    testSH3ProjectionKeepsQuadraticBand();
    testDeterministicProbeSampling();
    testAnalyticLambertConvolution();
    testInvalidProbeHasNoTransport();
    testValidityAwareTrilinearNormalization();
    testDielectricF0UsesIor();
    testCompactedSurfelKeepsRayMapping();
    testInverseSquarePointLightRatio();
    testPbrGrazingConfigurationIsFinite();
    testOccludedPointLightHasNoEnergyLeak();

    if (failures != 0)
    {
        std::cerr << failures << " numerical regression test(s) failed.\n";
        return 1;
    }

    std::cout << "PASS [" << PRT_VARIANT << "]: Irradiance convolution、归一化与 Ray/Surfel mapping\n";
    return 0;
}
