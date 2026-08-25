#include <glm/gtc/matrix_transform.hpp>
#include <GI/probe.h>

#include <cmath>
#include <iostream>
#include <limits>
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
    for (size_t rayIndex = 0; rayIndex < probe.rays.size(); ++rayIndex)
    {
        const float quadraticSignal = probe.rays[rayIndex].direction.z
            * probe.rays[rayIndex].direction.z;
        probe.surfels.push_back(makeSurfel(glm::vec3(quadraticSignal)));
        probe.surfelRayIndices.push_back(rayIndex);
    }

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    check(std::fabs(coefficients[6].r) > 0.1f,
        "SH3 应保留 l=2,m=0 coefficient，而不是退化为 SH2");
    delete[] coefficients;
}

void testDefaultSamplingIsDeterministicAndUniform()
{
    Probe first(glm::vec3(1.0f, 2.0f, 3.0f));
    Probe second(glm::vec3(-4.0f, 5.0f, -6.0f));
    check(first.rays.size() == 256 && second.rays.size() == 256,
        "默认 Probe sampling 应使用固定 256 个方向");
    if (first.rays.size() != second.rays.size() || first.rays.empty())
        return;

    glm::vec3 directionSum(0.0f);
    float maxDirectionDifference = 0.0f;
    float maxLengthError = 0.0f;
    for (size_t index = 0; index < first.rays.size(); ++index)
    {
        directionSum += first.rays[index].direction;
        maxDirectionDifference = std::max(maxDirectionDifference,
            glm::length(first.rays[index].direction - second.rays[index].direction));
        maxLengthError = std::max(maxLengthError,
            std::fabs(glm::length(first.rays[index].direction) - 1.0f));
    }
    check(maxDirectionDifference < 1.0e-7f,
        "不同 Probe 必须使用完全相同的 deterministic sampling directions");
    check(glm::length(directionSum / static_cast<float>(first.rays.size())) < 1.0e-3f,
        "Spherical Fibonacci sample 的一阶球面矩应接近零");
    check(maxLengthError < 1.0e-6f, "所有 sample direction 必须是 unit vector");
}

void testAnalyticLambertConvolution()
{
    Probe probe(glm::vec3(0.0f));
    setFibonacciRays(probe, 2048);
    probe.surfels.clear();
    probe.surfelRayIndices.clear();
    const glm::vec3 radiance(1.0f, 0.5f, 0.25f);
    for (size_t rayIndex = 0; rayIndex < probe.rays.size(); ++rayIndex)
    {
        probe.surfels.push_back(makeSurfel(radiance));
        probe.surfelRayIndices.push_back(rayIndex);
    }

    glm::vec3* coefficients = ProjectIrradianceFunctionSH(probe, 3);
    const glm::vec3 reconstructed = coefficients[0]
        * CalculateSphericalHarmonic(0, 0, 0.0f, 0.0f, 1.0f);
    check(glm::length(reconstructed - PI * radiance) < 2.0e-3f,
        "constant radiance 经 analytic Lambert convolution 应重建为 PI * radiance");
    float directionalEnergy = 0.0f;
    for (int coefficient = 1; coefficient < 9; ++coefficient)
        directionalEnergy += glm::length(coefficients[coefficient]);
    check(directionalEnergy < 0.02f,
        "constant radiance 不应产生显著 directional SH energy");
    delete[] coefficients;
}

Material makeMaterial();
Light makeLight();

void testDielectricF0UsesIor()
{
    check(std::fabs(dielectricF0FromIor(1.5f) - 0.04f) < 1.0e-6f,
        "IOR=1.5 的 dielectric normal-incidence Fresnel reflectance 应为 0.04");
    check(std::fabs(dielectricF0FromIor(1.0f)) < 1.0e-6f,
        "相同介质边界 IOR=1.0 时 Fresnel reflectance 应为 0");
}

float evaluatePolynomial6(float x, const float coefficients[7])
{
    float result = coefficients[6];
    for (int index = 5; index >= 0; --index)
        result = result * x + coefficients[index];
    return result;
}

void testFullyRoughGgxSplitSumFit()
{
    const float coefficientsA[7] = {
        0.59396569f, -0.54032892f, 0.48301635f, -0.43007422f,
        0.32721382f, -0.16524804f, 0.03828067f
    };
    const float coefficientsB[7] = {
        0.01973149f, -0.07277295f, 0.12139635f, -0.12381157f,
        0.08339306f, -0.03443113f, 0.00652854f
    };
    struct Fixture
    {
        float NdotV;
        float expectedDirectionalAlbedo;
    };
    const Fixture fixtures[] = {
        { 0.0f, 0.04348977f },
        { 0.1f, 0.03532671f },
        { 0.5f, 0.01872289f },
        { 1.0f, 0.01230638f }
    };
    for (const Fixture& fixture : fixtures)
    {
        const float A = evaluatePolynomial6(fixture.NdotV, coefficientsA);
        const float B = evaluatePolynomial6(fixture.NdotV, coefficientsB);
        const float directionalAlbedo = 0.04f * A + B;
        check(std::fabs(directionalAlbedo - fixture.expectedDirectionalAlbedo) < 2.0e-6f,
            "fully rough GGX split-sum fit 应匹配 deterministic hemisphere integral");
    }
}

void testPbrInverseSquareAndFiniteGrazingResponse()
{
#ifndef PRT_TEST_PHONG
    const bool previousProbeShadow = probe_useShadow;
    probe_useShadow = false;
    Material material = makeMaterial();
    material.roughness = 1.0f;
    Light light = makeLight();
    light.color = glm::vec3(100.0f);
    std::vector<TrianglePlane> triangles;
    glm::vec3 position(0.0f);
    glm::vec3 normal(0.0f, 0.0f, 1.0f);
    glm::vec3 viewPosition(0.0f, 0.0f, 2.0f);

    light.position = glm::vec3(0.0f, 0.0f, 2.0f);
    const glm::vec3 nearResponse = getFragColor(
        position, viewPosition, normal, material, light, triangles);
    light.position = glm::vec3(0.0f, 0.0f, 4.0f);
    const glm::vec3 farResponse = getFragColor(
        position, viewPosition, normal, material, light, triangles);
    check(std::fabs(nearResponse.r / farResponse.r - 4.0f) < 1.0e-4f,
        "point-light PBR response 应严格遵循 inverse-square ratio");

    glm::vec3 grazingView(2.0f, 0.0f, 1.0e-6f);
    light.position = glm::vec3(2.0f, 0.0f, 1.0e-6f);
    const glm::vec3 grazing = getFragColor(
        position, grazingView, normal, material, light, triangles);
    check(std::isfinite(grazing.r) && std::isfinite(grazing.g) && std::isfinite(grazing.b)
        && grazing.r >= 0.0f && grazing.g >= 0.0f && grazing.b >= 0.0f,
        "grazing GGX response 必须 finite 且 non-negative");
    probe_useShadow = previousProbeShadow;
#endif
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

void testBvhMatchesBruteForce()
{
    Material material = makeMaterial();
    std::vector<TrianglePlane> triangles;
    triangles.push_back(TrianglePlane(
        glm::vec3(-2.0f, -2.0f, 3.0f), glm::vec3(2.0f, -2.0f, 3.0f),
        glm::vec3(0.0f, 2.0f, 3.0f), glm::vec3(0.0f, 0.0f, -1.0f), material));
    triangles.push_back(TrianglePlane(
        glm::vec3(-2.0f, -2.0f, 6.0f), glm::vec3(2.0f, -2.0f, 6.0f),
        glm::vec3(0.0f, 2.0f, 6.0f), glm::vec3(0.0f, 0.0f, -1.0f), material));
    triangles.push_back(TrianglePlane(
        glm::vec3(4.0f, -1.0f, 1.0f), glm::vec3(4.0f, 1.0f, 1.0f),
        glm::vec3(4.0f, 0.0f, 4.0f), glm::vec3(-1.0f, 0.0f, 0.0f), material));
    SceneAcceleration acceleration(triangles);

    const glm::vec3 directions[] = {
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(4.0f, 0.0f, 2.0f),
        glm::vec3(-1.0f, 0.0f, 1.0f)
    };
    for (const glm::vec3& direction : directions)
    {
        Ray ray(glm::vec3(0.0f), glm::normalize(direction));
        bool bruteFound = false;
        float bruteDistance = std::numeric_limits<float>::max();
        size_t bruteTriangle = 0;
        glm::vec3 bruteIntersection(0.0f);
        for (size_t triangleIndex = 0; triangleIndex < triangles.size(); ++triangleIndex)
        {
            glm::vec3 intersection;
            float distance;
            if (ray.linearIntersectTriangle(triangles[triangleIndex], intersection, distance) == 0
                && distance < bruteDistance)
            {
                bruteFound = true;
                bruteDistance = distance;
                bruteTriangle = triangleIndex;
                bruteIntersection = intersection;
            }
        }

        size_t bvhTriangle = 0;
        glm::vec3 bvhIntersection(0.0f);
        float bvhDistance = std::numeric_limits<float>::max();
        const bool bvhFound = acceleration.nearestHit(
            ray, bvhDistance, bvhTriangle, bvhIntersection, bvhDistance);
        check(bvhFound == bruteFound, "BVH nearest-hit 的 hit/miss 必须与 brute force 一致");
        if (bvhFound && bruteFound)
        {
            check(bvhTriangle == bruteTriangle
                && std::fabs(bvhDistance - bruteDistance) < 1.0e-6f
                && glm::length(bvhIntersection - bruteIntersection) < 1.0e-6f,
                "BVH nearest-hit 的 triangle、distance 与 position 必须与 brute force 一致");
        }
        check(acceleration.anyHit(ray, 4.0f) == (bruteFound && bruteDistance < 4.0f),
            "BVH any-hit 必须服从 maximum distance");
    }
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
    testDefaultSamplingIsDeterministicAndUniform();
    testAnalyticLambertConvolution();
    testDielectricF0UsesIor();
    testFullyRoughGgxSplitSumFit();
    testPbrInverseSquareAndFiniteGrazingResponse();
    testCompactedSurfelKeepsRayMapping();
    testBvhMatchesBruteForce();
    testOccludedPointLightHasNoEnergyLeak();

    if (failures != 0)
    {
        std::cerr << failures << " numerical regression test(s) failed.\n";
        return 1;
    }

    std::cout << "PASS [" << PRT_VARIANT << "]: Irradiance convolution、归一化与 Ray/Surfel mapping\n";
    return 0;
}
