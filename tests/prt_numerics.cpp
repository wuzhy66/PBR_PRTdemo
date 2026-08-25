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
    for (std::size_t rayIndex = 0; rayIndex < probe.rays.size(); ++rayIndex)
    {
        const float quadraticSignal = probe.rays[rayIndex].direction.z
            * probe.rays[rayIndex].direction.z;
        probe.surfels.push_back(makeSurfel(glm::vec3(quadraticSignal)));
        probe.surfelRayIndices.push_back(rayIndex);
    }

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    check(std::fabs(coefficients[6].r) > 0.1f,
        "SH3 analytic Lambert convolution 应保留 l=2,m=0 coefficient");
    delete[] coefficients;
}

void testDeterministicProbeDirections()
{
    Probe first(glm::vec3(0.0f));
    Probe second(glm::vec3(2.0f, 1.0f, -3.0f));
    check(first.rays.size() == 256 && second.rays.size() == first.rays.size(),
        "默认 Probe 应使用固定数量的 low-discrepancy directions");
    float maxDirectionError = 0.0f;
    glm::vec3 sampleMean(0.0f);
    for (std::size_t i = 0; i < first.rays.size(); ++i)
    {
        maxDirectionError = std::max(maxDirectionError,
            glm::length(first.rays[i].direction - second.rays[i].direction));
        sampleMean += first.rays[i].direction;
    }
    sampleMean /= static_cast<float>(first.rays.size());
    check(maxDirectionError < 1.0e-7f,
        "Probe directions 不应依赖 position、wall clock 或 global random state");
    check(glm::length(sampleMean) < 1.0e-3f,
        "Spherical Fibonacci sample first moment 应接近零");
}

void testAnalyticLambertBandFactors()
{
    check(std::fabs(LambertIrradianceBandFactor(0) - PI) < 1.0e-6f,
        "Lambert l=0 convolution factor 应为 PI");
    check(std::fabs(LambertIrradianceBandFactor(1) - 2.0f * PI / 3.0f) < 1.0e-6f,
        "Lambert l=1 convolution factor 应为 2PI/3");
    check(std::fabs(LambertIrradianceBandFactor(2) - PI / 4.0f) < 1.0e-6f,
        "Lambert l=2 convolution factor 应为 PI/4");
}

void testDielectricF0UsesIor()
{
    check(std::fabs(dielectricF0FromIor(1.5f) - 0.04f) < 1.0e-6f,
        "IOR=1.5 的 dielectric normal-incidence Fresnel reflectance 应为 0.04");
    check(std::fabs(dielectricF0FromIor(1.0f)) < 1.0e-6f,
        "相同介质边界 IOR=1.0 时 Fresnel reflectance 应为 0");
}

void testExactSmithGGXIsFiniteAndSymmetric()
{
    const glm::vec3 normal(0.0f, 0.0f, 1.0f);
    const glm::vec3 view = glm::normalize(glm::vec3(0.7f, 0.0f, 0.714f));
    const glm::vec3 light = glm::normalize(glm::vec3(-0.4f, 0.3f, 0.866f));
    const float forward = GeometrySmith(normal, view, light, 0.65f);
    const float reverse = GeometrySmith(normal, light, view, 0.65f);
    check(std::isfinite(forward) && forward >= 0.0f && forward <= 1.0f,
        "exact GGX Smith masking-shadowing 应 finite 且位于 [0,1]");
    check(std::fabs(forward - reverse) < 1.0e-7f,
        "GGX Smith masking-shadowing 应满足 V/L reciprocity");
    const glm::vec3 grazing = glm::normalize(glm::vec3(1.0f, 0.0f, 1.0e-7f));
    check(std::isfinite(GeometrySmith(normal, grazing, light, 1.0f)),
        "grazing angle 的 GGX Smith 计算不应产生 NaN/Inf");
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

void testSceneAccelerationMatchesBruteForce()
{
    Material material = makeMaterial();
    std::vector<TrianglePlane> triangles;
    triangles.push_back(TrianglePlane(
        glm::vec3(2.0f, -2.0f, -2.0f),
        glm::vec3(2.0f, 2.0f, -2.0f),
        glm::vec3(2.0f, 0.0f, 2.0f),
        glm::vec3(-1.0f, 0.0f, 0.0f),
        material));
    triangles.push_back(TrianglePlane(
        glm::vec3(5.0f, -2.0f, -2.0f),
        glm::vec3(5.0f, 2.0f, -2.0f),
        glm::vec3(5.0f, 0.0f, 2.0f),
        glm::vec3(-1.0f, 0.0f, 0.0f),
        material));
    SceneAcceleration acceleration(triangles);
    Ray ray(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f));

    glm::vec3 brutePosition;
    float bruteDistance = 0.0f;
    const TrianglePlane* bruteTriangle = nullptr;
    for (const TrianglePlane& triangle : triangles)
    {
        glm::vec3 position;
        float distance;
        if (ray.linearIntersectTriangle(triangle, position, distance) == 0
            && (bruteTriangle == nullptr || distance < bruteDistance))
        {
            bruteTriangle = &triangle;
            brutePosition = position;
            bruteDistance = distance;
        }
    }

    SceneAcceleration::Hit acceleratedHit;
    check(acceleration.nearestHit(ray, acceleratedHit),
        "BVH nearest-hit 应命中测试 triangle");
    check(bruteTriangle != nullptr
        && std::fabs(acceleratedHit.distance - bruteDistance) < 1.0e-6f
        && glm::length(acceleratedHit.position - brutePosition) < 1.0e-6f,
        "BVH nearest-hit 应与 brute-force 结果一致");
    check(!acceleration.anyHit(ray, 1.5f),
        "BVH any-hit 不应报告 maximum distance 之外的 blocker");
    check(acceleration.anyHit(ray, 2.5f),
        "BVH any-hit 应报告 maximum distance 以内的 blocker");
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
    testDeterministicProbeDirections();
    testAnalyticLambertBandFactors();
    testDielectricF0UsesIor();
    testExactSmithGGXIsFiniteAndSymmetric();
    testCompactedSurfelKeepsRayMapping();
    testSceneAccelerationMatchesBruteForce();
    testOccludedPointLightHasNoEnergyLeak();

    if (failures != 0)
    {
        std::cerr << failures << " numerical regression test(s) failed.\n";
        return 1;
    }

    std::cout << "PASS [" << PRT_VARIANT << "]: Irradiance convolution、归一化与 Ray/Surfel mapping\n";
    return 0;
}
