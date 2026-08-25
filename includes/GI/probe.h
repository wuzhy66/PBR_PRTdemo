#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
using namespace std;
const float PI = 3.1415926535f;
extern bool probe_useShadow;

enum class RendererMode
{
	Phong = 0,
	PBR = 1
};

// PBR
// ----------------------------------------------------------------------------
float DistributionGGX(glm::vec3 N, glm::vec3 H, float roughness)
{
	const float alpha = max(roughness * roughness, 1.0e-4f);
	const float alpha2 = alpha * alpha;
	const float NdotH = max(glm::dot(N, H), 0.0f);
	const float denominatorTerm = NdotH * NdotH * (alpha2 - 1.0f) + 1.0f;
	return alpha2 / max(PI * denominatorTerm * denominatorTerm, 1.0e-8f);
}
// ----------------------------------------------------------------------------
float SmithGGXG1(float NdotW, float roughness)
{
	if (NdotW <= 0.0f)
		return 0.0f;
	const float alpha = max(roughness * roughness, 1.0e-4f);
	const float alpha2 = alpha * alpha;
	const float NdotW2 = NdotW * NdotW;
	return 2.0f * NdotW
		/ (NdotW + sqrt(alpha2 + (1.0f - alpha2) * NdotW2));
}
// ----------------------------------------------------------------------------
float GeometrySmith(glm::vec3 N, glm::vec3 V, glm::vec3 L, float roughness)
{
	return SmithGGXG1(max(glm::dot(N, V), 0.0f), roughness)
		* SmithGGXG1(max(glm::dot(N, L), 0.0f), roughness);
}
// ----------------------------------------------------------------------------
glm::vec3 fresnelSchlick(float cosTheta, glm::vec3 F0)
{
	return F0 + (1.0f - F0) * pow(1.0f - cosTheta, 5.0f);
}
// ----------------------------------------------------------------------------
glm::vec3 fresnelSchlickRoughness(float cosTheta, glm::vec3 F0, float roughness)
{
	return F0 + (max(glm::vec3(1.0 - roughness), F0) - F0) * pow(1.0f - cosTheta, 5.0f);
}
// ----------------------------------------------------------------------------
class Material {
public:
	glm::vec3 albedo;
	float metallic;
	float roughness;
	float ao;
	float shininess;
	float ior;
	Material() :
		albedo(1.0f), metallic(0.0f), roughness(1.0f), ao(1.0f), shininess(16.0f), ior(1.5f) {}
	Material(glm::vec3 objectColor, float metal, float rough, float a, float shini = 16.0f, float indexOfRefraction = 1.5f) :
		albedo(objectColor), metallic(metal), roughness(rough), ao(a), shininess(shini), ior(indexOfRefraction) {}
};

float dielectricF0FromIor(float ior)
{
	const float ratio = (ior - 1.0f) / (ior + 1.0f);
	return ratio * ratio;
}

class Light {
public:
	RendererMode rendererMode;
	glm::vec3 position;
	glm::vec3 color;
	glm::vec3 ambient;
	glm::vec3 diffuse;
	glm::vec3 specular;
	float constant;
	float linear;
	float quadratic;
	Light() {}
	Light(glm::vec3 pos, glm::vec3 col) :
		rendererMode(RendererMode::PBR), position(pos), color(col),
		ambient(0.0f), diffuse(0.0f), specular(0.0f),
		constant(1.0f), linear(0.0f), quadratic(0.0f) {}
	Light(glm::vec3 pos, glm::vec3 ambi, glm::vec3 diff, glm::vec3 specu, float cons, float lin, float quad) :
		rendererMode(RendererMode::Phong), position(pos), color(0.0f),
		ambient(ambi), diffuse(diff), specular(specu),
		constant(cons), linear(lin), quadratic(quad) {}
};

class TrianglePlane
{
public:
	glm::vec3 v0, v1, v2;
	glm::vec3 normal;
	Material material;
	TrianglePlane() {}
	TrianglePlane(glm::vec3 vertex0, glm::vec3 vertex1, glm::vec3 vertex2, glm::vec3 norm, Material plane_material)
		:v0(vertex0), v1(vertex1), v2(vertex2), normal(norm), material(plane_material) {}
};

class SceneAcceleration;
glm::vec3 getFragColor(glm::vec3& FragPos, glm::vec3& viewPos, glm::vec3& Normal,
	Material& material, Light& light, std::vector<TrianglePlane>& triangleplanes,
	const SceneAcceleration* sceneAcceleration = nullptr);

class Ray
{
public:
	glm::vec3 position;
	glm::vec3 direction;
	float theta;
	float phi;
	std::vector<float> sh_functions;
	Ray(glm::vec3 pos, glm::vec3 dir):position(pos), direction(dir)
	{

	}
	Ray(glm::vec3 pos, glm::vec3 dir, float atheta, float aphi) :position(pos), direction(dir), theta(atheta), phi(aphi)
	{

	}
	int linearIntersectTriangle(const TrianglePlane& trianglePlane, glm::vec3& intersection, float& t) const
	{
		const glm::vec3& v0 = trianglePlane.v0;
		const glm::vec3& v1 = trianglePlane.v1;
		const glm::vec3& v2 = trianglePlane.v2;

		float u, v, det;
		glm::vec3 K,M,T;
		glm::vec3 e1 = v1 - v0;
		glm::vec3 e2 = v2 - v0;
		T = position - v0;
		M = glm::cross(direction,e2);
		det = glm::dot(M,e1);
		//If the line is perpendicular to the normal of triangle.
		if (det > -0.00001f && det < 0.00001f)
		{
			if ((glm::dot(glm::cross(e1, e2), T) > -0.00001f)&&(glm::dot(glm::cross(e1, e2), T) < 0.00001f))
				return 1; //The line is on the plane.
			else return 2;//The line is parallel to the plane.
		}
		K = glm::cross(T, e1);
		t = glm::dot(K, e2) / det;
		u = glm::dot(M,T) / det;
		v = glm::dot(K, direction) / det;
		if (((u<0.0f)||(v<0.0f))||((u+v)>1.0f||t< 0.00001f))
			return 3; //disjoint

		glm::vec3&& Q = position + t * direction;
		intersection = Q;
		return 0;//intersecting
	}
	int linearIntersectTriangle(const TrianglePlane& trianglePlane) const
	{
		glm::vec3 intersection;
		float t;
		return linearIntersectTriangle(trianglePlane, intersection, t);
	}
};

class SceneAcceleration
{
public:
	SceneAcceleration() : triangles(nullptr) {}
	explicit SceneAcceleration(const std::vector<TrianglePlane>& sceneTriangles) : triangles(nullptr)
	{
		build(sceneTriangles);
	}

	void build(const std::vector<TrianglePlane>& sceneTriangles)
	{
		triangles = &sceneTriangles;
		triangleIndices.resize(sceneTriangles.size());
		std::iota(triangleIndices.begin(), triangleIndices.end(), size_t(0));
		nodes.clear();
		if (!triangleIndices.empty())
			buildNode(0, triangleIndices.size());
	}

	bool nearestHit(const Ray& ray, float maximumDistance, size_t& triangleIndex,
		glm::vec3& intersection, float& distance) const
	{
		if (triangles == nullptr || nodes.empty())
			return false;

		float nearestDistance = maximumDistance;
		size_t nearestTriangle = 0;
		bool found = false;
		std::vector<int> stack(1, 0);
		while (!stack.empty())
		{
			const int nodeIndex = stack.back();
			stack.pop_back();
			const Node& node = nodes[static_cast<size_t>(nodeIndex)];
			float nodeEntry = 0.0f;
			if (!intersectBounds(ray, node.minimum, node.maximum, nearestDistance, nodeEntry))
				continue;

			if (node.left < 0)
			{
				for (size_t index = node.begin; index < node.end; ++index)
				{
					const size_t candidateIndex = triangleIndices[index];
					glm::vec3 candidateIntersection;
					float candidateDistance;
					const TrianglePlane& candidate = (*triangles)[candidateIndex];
					if (ray.linearIntersectTriangle(candidate, candidateIntersection, candidateDistance) == 0
						&& candidateDistance < nearestDistance)
					{
						nearestDistance = candidateDistance;
						nearestTriangle = candidateIndex;
						intersection = candidateIntersection;
						found = true;
					}
				}
				continue;
			}

			float leftEntry = 0.0f;
			float rightEntry = 0.0f;
			const Node& left = nodes[static_cast<size_t>(node.left)];
			const Node& right = nodes[static_cast<size_t>(node.right)];
			const bool hitsLeft = intersectBounds(ray, left.minimum, left.maximum, nearestDistance, leftEntry);
			const bool hitsRight = intersectBounds(ray, right.minimum, right.maximum, nearestDistance, rightEntry);
			if (hitsLeft && hitsRight)
			{
				const bool leftFirst = leftEntry <= rightEntry;
				stack.push_back(leftFirst ? node.right : node.left);
				stack.push_back(leftFirst ? node.left : node.right);
			}
			else if (hitsLeft)
				stack.push_back(node.left);
			else if (hitsRight)
				stack.push_back(node.right);
		}

		if (found)
		{
			triangleIndex = nearestTriangle;
			distance = nearestDistance;
		}
		return found;
	}

	bool anyHit(const Ray& ray, float maximumDistance) const
	{
		if (triangles == nullptr || nodes.empty())
			return false;

		std::vector<int> stack(1, 0);
		while (!stack.empty())
		{
			const Node& node = nodes[static_cast<size_t>(stack.back())];
			stack.pop_back();
			float nodeEntry = 0.0f;
			if (!intersectBounds(ray, node.minimum, node.maximum, maximumDistance, nodeEntry))
				continue;

			if (node.left < 0)
			{
				for (size_t index = node.begin; index < node.end; ++index)
				{
					glm::vec3 candidateIntersection;
					float candidateDistance;
					const TrianglePlane& candidate = (*triangles)[triangleIndices[index]];
					if (ray.linearIntersectTriangle(candidate, candidateIntersection, candidateDistance) == 0
						&& candidateDistance < maximumDistance)
						return true;
				}
			}
			else
			{
				stack.push_back(node.right);
				stack.push_back(node.left);
			}
		}
		return false;
	}

private:
	struct Node
	{
		glm::vec3 minimum;
		glm::vec3 maximum;
		size_t begin;
		size_t end;
		int left;
		int right;
	};

	const std::vector<TrianglePlane>* triangles;
	std::vector<size_t> triangleIndices;
	std::vector<Node> nodes;

	static glm::vec3 triangleMinimum(const TrianglePlane& triangle)
	{
		return glm::min(triangle.v0, glm::min(triangle.v1, triangle.v2));
	}

	static glm::vec3 triangleMaximum(const TrianglePlane& triangle)
	{
		return glm::max(triangle.v0, glm::max(triangle.v1, triangle.v2));
	}

	static glm::vec3 triangleCentroid(const TrianglePlane& triangle)
	{
		return (triangle.v0 + triangle.v1 + triangle.v2) / 3.0f;
	}

	static float component(const glm::vec3& value, int axis)
	{
		return axis == 0 ? value.x : (axis == 1 ? value.y : value.z);
	}

	int buildNode(size_t begin, size_t end)
	{
		Node node;
		node.minimum = glm::vec3(std::numeric_limits<float>::max());
		node.maximum = glm::vec3(-std::numeric_limits<float>::max());
		glm::vec3 centroidMinimum(std::numeric_limits<float>::max());
		glm::vec3 centroidMaximum(-std::numeric_limits<float>::max());
		for (size_t index = begin; index < end; ++index)
		{
			const TrianglePlane& triangle = (*triangles)[triangleIndices[index]];
			node.minimum = glm::min(node.minimum, triangleMinimum(triangle));
			node.maximum = glm::max(node.maximum, triangleMaximum(triangle));
			const glm::vec3 centroid = triangleCentroid(triangle);
			centroidMinimum = glm::min(centroidMinimum, centroid);
			centroidMaximum = glm::max(centroidMaximum, centroid);
		}
		node.begin = begin;
		node.end = end;
		node.left = -1;
		node.right = -1;
		const int nodeIndex = static_cast<int>(nodes.size());
		nodes.push_back(node);

		if (end - begin <= 4)
			return nodeIndex;

		const glm::vec3 centroidExtent = centroidMaximum - centroidMinimum;
		int axis = 0;
		if (centroidExtent.y > centroidExtent.x)
			axis = 1;
		if (component(centroidExtent, 2) > component(centroidExtent, axis))
			axis = 2;
		if (component(centroidExtent, axis) <= 1.0e-6f)
			return nodeIndex;

		std::stable_sort(triangleIndices.begin() + static_cast<std::ptrdiff_t>(begin),
			triangleIndices.begin() + static_cast<std::ptrdiff_t>(end),
			[this, axis](size_t left, size_t right)
			{
				const float leftCentroid = component(triangleCentroid((*triangles)[left]), axis);
				const float rightCentroid = component(triangleCentroid((*triangles)[right]), axis);
				return leftCentroid < rightCentroid
					|| (leftCentroid == rightCentroid && left < right);
			});
		const size_t middle = begin + (end - begin) / 2;
		const int left = buildNode(begin, middle);
		const int right = buildNode(middle, end);
		nodes[static_cast<size_t>(nodeIndex)].left = left;
		nodes[static_cast<size_t>(nodeIndex)].right = right;
		return nodeIndex;
	}

	static bool intersectBounds(const Ray& ray, const glm::vec3& minimum,
		const glm::vec3& maximum, float maximumDistance, float& entryDistance)
	{
		float entry = 0.0f;
		float exit = maximumDistance;
		for (int axis = 0; axis < 3; ++axis)
		{
			const float origin = component(ray.position, axis);
			const float direction = component(ray.direction, axis);
			const float lower = component(minimum, axis);
			const float upper = component(maximum, axis);
			if (std::fabs(direction) <= 1.0e-12f)
			{
				if (origin < lower || origin > upper)
					return false;
				continue;
			}
			float nearDistance = (lower - origin) / direction;
			float farDistance = (upper - origin) / direction;
			if (nearDistance > farDistance)
				std::swap(nearDistance, farDistance);
			entry = std::max(entry, nearDistance);
			exit = std::min(exit, farDistance);
			if (entry > exit)
				return false;
		}
		entryDistance = entry;
		return exit >= 0.0f;
	}
};

glm::vec3 getFragColor(glm::vec3& FragPos,glm::vec3& viewPos, glm::vec3& Normal,
	Material& material, Light& light, std::vector<TrianglePlane>& trianglePlanes,
	const SceneAcceleration* sceneAcceleration)
{
	glm::vec3 N = glm::normalize(Normal);
	const glm::vec3 toLight = light.position - FragPos;
	const float lightDistance = glm::length(toLight);
	if (lightDistance <= 1.0e-6f)
		return glm::vec3(0.0f);

	const glm::vec3 V = glm::normalize(viewPos - FragPos);
	const glm::vec3 L = toLight / lightDistance;
	glm::vec3 result(0.0f);
	glm::vec3 occludedResult(0.0f);

	if (light.rendererMode == RendererMode::Phong)
	{
		// Phong adapter 使用与 PBR 相同的 linear albedo，并显式应用 Lambertian 1/PI。
		const glm::vec3 diffuseReflectance = material.albedo / PI;
		const float attenuation = 1.0f / (light.constant + light.linear * lightDistance + light.quadratic * lightDistance * lightDistance);
		const glm::vec3 ambient = light.ambient * diffuseReflectance * attenuation;
		const float NdotL = max(glm::dot(N, L), 0.0f);
		const glm::vec3 diffuse = light.diffuse * NdotL * diffuseReflectance * attenuation;
		const glm::vec3 reflected = glm::reflect(-L, N);
		const float specularFactor = NdotL > 0.0f
			? pow(max(glm::dot(V, reflected), 0.0f), material.shininess)
			: 0.0f;
		const glm::vec3 specular = light.specular * specularFactor * material.albedo * attenuation;
		result = ambient + diffuse + specular;
		occludedResult = ambient;
	}
	else
	{
		const float NdotV = max(glm::dot(N, V), 0.0f);
		const float NdotL = max(glm::dot(N, L), 0.0f);
		if (NdotV <= 0.0f || NdotL <= 0.0f)
			return glm::vec3(0.0f);
		const glm::vec3 halfVector = V + L;
		const float halfLength2 = glm::dot(halfVector, halfVector);
		const glm::vec3 H = halfLength2 > 1.0e-12f ? halfVector / sqrt(halfLength2) : N;
		glm::vec3 F0(dielectricF0FromIor(material.ior));
		F0 = glm::mix(F0, material.albedo, material.metallic);
		const glm::vec3 radiance = light.color / (lightDistance * lightDistance);
		const float NDF = DistributionGGX(N, H, material.roughness);
		const float G = GeometrySmith(N, V, L, material.roughness);
		const glm::vec3 F = fresnelSchlick(max(glm::dot(H, V), 0.0f), F0);
		const glm::vec3 specular = NDF * G * F / max(4.0f * NdotV * NdotL, 1.0e-8f);
		const glm::vec3 kD = (glm::vec3(1.0f) - F) * (1.0f - material.metallic);
		result = (kD * material.albedo / PI + specular) * radiance * NdotL;
	}

	if (probe_useShadow)
	{
		// 该 epsilon 仅用于避免 shadow ray 与发射面自相交，不改变光照能量。
		const float rayEpsilon = 1.0e-4f;
		Ray ray(FragPos + N * rayEpsilon, L);
		if (sceneAcceleration != nullptr)
		{
			if (sceneAcceleration->anyHit(ray, lightDistance - rayEpsilon))
				return occludedResult;
		}
		else
		{
			for (TrianglePlane& trianglePlane : trianglePlanes)
			{
				glm::vec3 intersection;
				float t;
				int interType = ray.linearIntersectTriangle(trianglePlane, intersection, t);
				if (interType == 0 && t < lightDistance - rayEpsilon)
					return occludedResult;
			}
		}
	}

	return result;
}

class Surfel
{
public:
	glm::vec3 position;
	glm::vec3 probePosition;
	glm::vec3 normal;
	Material surfel_material;
	glm::vec3 color;
	Surfel(){}
	Surfel(glm::vec3 pos, glm::vec3 probePos, glm::vec3 norm, Material& material,
		Light& light, std::vector<TrianglePlane>& triangleplanes,
		const SceneAcceleration* sceneAcceleration = nullptr) :position(pos), probePosition(probePos), normal(norm)
	{
		surfel_material = material;
		color = getFragColor(position, probePosition, normal, material, light, triangleplanes, sceneAcceleration);
	}

	Surfel(glm::vec3 pos, glm::vec3 probePos, TrianglePlane& trianglePlane,
		Light& light, std::vector<TrianglePlane>& triangleplanes,
		const SceneAcceleration* sceneAcceleration = nullptr) :position(pos), probePosition(probePos), normal(trianglePlane.normal)
	{
		surfel_material = trianglePlane.material;
		color = getFragColor(position, probePosition, normal, trianglePlane.material, light, triangleplanes, sceneAcceleration);
	}

	void SetColor(Light& light, vector<TrianglePlane>& triangleplanes,
		const SceneAcceleration* sceneAcceleration = nullptr)
	{
		color = getFragColor(position, probePosition, normal, surfel_material, light, triangleplanes, sceneAcceleration);
	}
};

class Probe
{
public:
	glm::vec3 position;
	std::vector<Ray> rays;
	std::vector<Surfel> surfels;
	// compacted Surfel 通过此索引保持与原始 Ray sample 的一一映射。
	std::vector<size_t> surfelRayIndices;
	std::vector<glm::vec3> irradiances;
	
	Probe(glm::vec3 pos) :position(pos)
	{
		GenerateSampleRays();
	}

	Probe(glm::vec3 pos, std::vector<TrianglePlane>& trianglePlanes,Light& light) :position(pos)
	{
		GenerateSampleRays();
		GenerateSurfels(trianglePlanes, light, nullptr);
	}

	void GenerateSampleRays(int sampleCount = 256)
	{
		rays.clear();
		if (sampleCount <= 0)
			return;

		// Spherical Fibonacci sequence 不依赖 wall clock 或 global random state。
		// 所有 Probe 使用同一组低差异方向，避免空间插值混入独立 sampling noise。
		const float goldenAngle = PI * (3.0f - sqrt(5.0f));
		rays.reserve(static_cast<size_t>(sampleCount));
		for (int sampleIndex = 0; sampleIndex < sampleCount; ++sampleIndex)
		{
			const float z = 1.0f - 2.0f
				* (static_cast<float>(sampleIndex) + 0.5f) / static_cast<float>(sampleCount);
			const float radius = sqrt(max(0.0f, 1.0f - z * z));
			const float phi = goldenAngle * static_cast<float>(sampleIndex);
			const glm::vec3 direction(radius * cos(phi), radius * sin(phi), z);
			const float theta = acos(glm::clamp(z, -1.0f, 1.0f));
			rays.push_back(Ray(position, direction, theta, phi));
		}
	};

////生成均匀分布的方向
	//std::vector<glm::vec3> genAverDir(int number=100) {
	//	//srand(time(NULL));
	//	float rangeTheta = PI;
	//	std::vector<glm::vec3> dirs;
	//	//球面坐标系
	//	float thetaInterval = rangeTheta / number;
	//	for (int i = 0; i <= number; i++) {
	//		float theta = i * thetaInterval;
	//		int m = std::max(floor(number * sin(theta)), 1.0f);
	//		float fiInterval = 2 * PI / m;
	//		for (int j = 0; j < m; j++) {
	//			float fi = j * fiInterval;
	//			//对theta和fi加入小随机扰动
	//			//theta += theta * parameter.dirBlur * getUnitRand();
	//			//fi += fi * parameter.dirBlur * getUnitRand();
	//			//生成随机方向
	//			glm::vec3 dir = glm::vec3(sin(theta) * sin(fi), cos(theta), sin(theta) * cos(fi));
	//			dirs.push_back(dir);
	//		}
	//	}
	//	return dirs;
	//}
	//void GenerateRays(int number = 100)
	//{
	//	//srand(time(NULL));
	//	float rangeTheta = PI;
	//	//球面坐标系
	//	float thetaInterval = rangeTheta / number;
	//	for (int i = 0; i <= number; i++) {
	//		float theta = i * thetaInterval;
	//		int m = std::max(floor(number * sin(theta)), 1.0f);
	//		float fiInterval = 2 * PI / m;
	//		for (int j = 0; j < m; j++) {
	//			float fi = j * fiInterval;
	//			//对theta和fi加入小随机扰动
	//			//theta += theta * parameter.dirBlur * getUnitRand();
	//			//fi += fi * parameter.dirBlur * getUnitRand();
	//			//生成随机方向
	//			glm::vec3 dir = glm::vec3(sin(theta) * sin(fi), cos(theta), sin(theta) * cos(fi));
	//			Ray ray(position, dir,theta,fi);
	//			rays.push_back(ray);
	//		}
	//	}
	//}
	void GenerateSurfels(std::vector<TrianglePlane>& trianglePlanes, Light& light,
		const SceneAcceleration* sceneAcceleration = nullptr)
	{
		surfels.clear();
		surfelRayIndices.clear();
		for (size_t rayIndex = 0; rayIndex < rays.size(); ++rayIndex)
		{
			Ray& ray = rays[rayIndex];
			glm::vec3 nearestIntersection(0.0f);
			size_t nearestTriangleIndex = 0;
			float nearestDistance = std::numeric_limits<float>::max();
			bool foundNearest = false;
			if (sceneAcceleration != nullptr)
			{
				foundNearest = sceneAcceleration->nearestHit(ray, nearestDistance,
					nearestTriangleIndex, nearestIntersection, nearestDistance);
			}
			else
			{
				for (size_t triangleIndex = 0; triangleIndex < trianglePlanes.size(); ++triangleIndex)
				{
					glm::vec3 intersection;
					float distance;
					const int interType = ray.linearIntersectTriangle(
						trianglePlanes[triangleIndex], intersection, distance);
					if (interType == 0 && distance < nearestDistance)
					{
						nearestDistance = distance;
						nearestIntersection = intersection;
						nearestTriangleIndex = triangleIndex;
						foundNearest = true;
					}
				}
			}
			if (foundNearest)
			{
				// Geometry 是静态的；nearest hit position/material 在初始化时缓存，
				// dynamic light 只重新计算 source radiance 与 visibility。
				surfels.push_back(Surfel(nearestIntersection, position,
					trianglePlanes[nearestTriangleIndex], light, trianglePlanes, sceneAcceleration));
				surfelRayIndices.push_back(rayIndex);
			}
		}
	}

	void CalculateIrradiance()
	{
		irradiances.assign(rays.size(), glm::vec3(0.0f));
		if (rays.empty())
			return;

		const float sampleWeight = 4.0f * PI / static_cast<float>(rays.size());
		for (size_t i = 0; i < rays.size(); ++i)
		{
			glm::vec3 irradiance = glm::vec3(0.0f);
			for (size_t surfelIndex = 0; surfelIndex < surfels.size(); ++surfelIndex)
			{
				const size_t rayIndex = surfelRayIndices.size() == surfels.size()
					? surfelRayIndices[surfelIndex]
					: surfelIndex;
				if (rayIndex >= rays.size())
					continue;

				const float cosine = max(glm::dot(rays[i].direction, rays[rayIndex].direction), 0.0f);
				irradiance += cosine * surfels[surfelIndex].color;
			}
			irradiances[i] = irradiance * sampleWeight;
		}
	}

};

std::vector<TrianglePlane> GetTrianglePlanes(int wall_num, float wallVertices[], glm::vec3 wall_material_objectColor[],
	glm::vec3 wallPositions[], float wallAngle[], glm::vec3 wallAxis[], 
	int cube_num, float cubeVertices[], glm::vec3 cube_material_objectColor[], glm::vec3 cubePositions[],Material& generalMaterial)
{
	
	glm::vec3 vertexTmp[36];
	glm::vec3 normalTmp[12];
	for (int i = 0; i < 36; i++)
	{
		vertexTmp[i] = glm::vec3(wallVertices[i * 8], wallVertices[i * 8 + 1], wallVertices[i * 8 + 2]);
		if (i % 3 == 0)
			normalTmp[i / 3] = glm::vec3(wallVertices[i * 8 + 3], wallVertices[i * 8 + 4], wallVertices[i * 8 + 5]);
	}
	std::vector<TrianglePlane> localWallTrianglePlanes(12);
	for (int i = 0; i < 12; i++)
	{
		localWallTrianglePlanes[i].v0 = vertexTmp[i * 3];
		localWallTrianglePlanes[i].v1 = vertexTmp[i * 3 + 1];
		localWallTrianglePlanes[i].v2 = vertexTmp[i * 3 + 2];
		localWallTrianglePlanes[i].normal = normalTmp[i];
	}

	std::vector<TrianglePlane> wallTrianglePlanes(12 * wall_num);
	for (int i = 0; i < wall_num; i++)
	{
		glm::mat4 model = glm::mat4(1.0f); // make sure to initialize matrix to identity matrix first
		model = glm::translate(model, wallPositions[i]);
		model = glm::rotate(model, glm::radians(wallAngle[i]), wallAxis[i]);
		
		for (int j = 0; j < 12; j++)
		{
			wallTrianglePlanes[i * 12 + j].v0 = glm::vec3(model * glm::vec4(localWallTrianglePlanes[j].v0, 1.0));
			wallTrianglePlanes[i * 12 + j].v1 = glm::vec3(model * glm::vec4(localWallTrianglePlanes[j].v1, 1.0));
			wallTrianglePlanes[i * 12 + j].v2 = glm::vec3(model * glm::vec4(localWallTrianglePlanes[j].v2, 1.0));
			wallTrianglePlanes[i * 12 + j].normal = glm::mat3(glm::transpose(glm::inverse(model)))*localWallTrianglePlanes[j].normal;
			wallTrianglePlanes[i * 12 + j].material = Material(
				wall_material_objectColor[i], generalMaterial.metallic, generalMaterial.roughness,
				generalMaterial.ao, generalMaterial.shininess, generalMaterial.ior);
		}
	}

	//--------------------------------------------------------------------
	for (int i = 0; i < 36; i++)
	{
		vertexTmp[i] = glm::vec3(cubeVertices[i * 8], cubeVertices[i * 8 + 1], cubeVertices[i * 8 + 2]);
		if (i % 3 == 0)
			normalTmp[i / 3] = glm::vec3(cubeVertices[i * 8 + 3], cubeVertices[i * 8 + 4], cubeVertices[i * 8 + 5]);
	}
	std::vector<TrianglePlane> localcubeTrianglePlanes(12);
	for (int i = 0; i < 12; i++)
	{
		localcubeTrianglePlanes[i].v0 = vertexTmp[i * 3];
		localcubeTrianglePlanes[i].v1 = vertexTmp[i * 3 + 1];
		localcubeTrianglePlanes[i].v2 = vertexTmp[i * 3 + 2];
		localcubeTrianglePlanes[i].normal = normalTmp[i];
	}
	std::vector<TrianglePlane> cubeTrianglePlanes(12 * cube_num);
	for (int i = 0; i < cube_num; i++)
	{
		glm::mat4 model = glm::mat4(1.0f); // make sure to initialize matrix to identity matrix first
		model = glm::translate(model, cubePositions[i]);

		for (int j = 0; j < 12; j++)
		{
			cubeTrianglePlanes[i * 12 + j].v0 = glm::vec3(model * glm::vec4(localcubeTrianglePlanes[j].v0, 1.0));
			cubeTrianglePlanes[i * 12 + j].v1 = glm::vec3(model * glm::vec4(localcubeTrianglePlanes[j].v1, 1.0));
			cubeTrianglePlanes[i * 12 + j].v2 = glm::vec3(model * glm::vec4(localcubeTrianglePlanes[j].v2, 1.0));
			cubeTrianglePlanes[i * 12 + j].normal = localcubeTrianglePlanes[j].normal;
			cubeTrianglePlanes[i * 12 + j].material = Material(
				cube_material_objectColor[i], generalMaterial.metallic, generalMaterial.roughness,
				generalMaterial.ao, generalMaterial.shininess, generalMaterial.ior);
		}
	}
	std::vector<TrianglePlane> trianglePlanes;
	for (auto& trianglePlane : wallTrianglePlanes)
	{
		trianglePlanes.push_back(trianglePlane);
	}
	for (auto& trianglePlane : cubeTrianglePlanes)
	{
		trianglePlanes.push_back(trianglePlane);
	}
	return trianglePlanes;
}

std::vector<Probe> GenerateProbes(std::vector<glm::vec3>& probePositions,
	std::vector<TrianglePlane>& trianglePlanes, Light& light,
	const SceneAcceleration* sceneAcceleration = nullptr)
{
	std::vector<Probe> probes;
	probes.reserve(probePositions.size());
	for (glm::vec3& probePosition : probePositions)
	{
		Probe probe(probePosition);
		probe.GenerateSurfels(trianglePlanes, light, sceneAcceleration);
		probes.push_back(probe);
	}
	return probes;
}

// Spherical Harmonics----------------------------------------------------------------------------
float DoubleFactorial(int n)
{
	if (n <= 1)
		return(1);
	else
		return(n * DoubleFactorial(n - 2));
}
float Legendre(int l, int m, float x)
{
	float result;
	if (l == m + 1)
		result = x * (2 * m + 1) * Legendre(m, m,x);
	else if (l == m)
		result = pow(-1, (float)m) * DoubleFactorial(2 * m-1) * pow((1.0f-x * x), (float)m / 2.0f);
	else
		result = (x * (2 * l-1) * Legendre(l - 1, m,x) - (l + m-1) * Legendre(l - 2, m,x)) / (float)(l - m);
	return(result);
}
int factorial(int n)
{
	if (n <= 1) return 1;
	return std::tgamma(n + 1);
}
float K(int l, int m)
{
	float num = (2 * l + 1) * factorial(l - std::abs(m));
	float denom = 4 * PI * factorial(l + std::abs(m));
	float result = sqrt(num / denom);
	return(result);
}
float SphericalHarmonic(int l, int m, float theta, float phi)
{
	float result;
	if (m > 0)
		result = sqrt(2.0f) * K(l, m) * cos(m * phi) * Legendre(l, m, cos(theta));
	else if (m < 0)
		result = sqrt(2.0f) * K(l, m) * sin(-m * phi) * Legendre(l, -m, cos(theta));
	else
		result = K(l, m) * Legendre(l, 0, cos(theta));
	return(result);
}

float CalculateSphericalHarmonic(int l, int m, float x, float y, float z)
{
	float result = 0;
	if (l == 0 && m == 0)
	{
		result = 0.5f * sqrt(1.0f / PI);
	}
	else if (l == 1)
	{
		if (m == -1) result = 0.5f * sqrt(3.f / PI) * y;
		else if (m == 0) result = sqrt(3.f / (4.f * PI)) * z;
		else if (m == 1) result = 0.5f * sqrt(3.f / PI) * x;
	}
	else if (l == 2)
	{
		if (m == 0) result = 0.25f * sqrt(5.f / PI) * (-x * x - y * y + 2 * z * z);
		else if (m == 1) result = 0.5f * sqrt(15.f / PI) * x * z;
		else if (m == -1) result = 0.5f * sqrt(15.f / PI) * y * z;
		else if (m == 2) result = 0.25f * sqrt(15.f / PI) * (x * x - y * y);
		else if (m == -2) result = 0.5f * sqrt(15.f / PI) * x * y;
	}
	else if (l == 3)
	{
		if (m == -3) result = 0.25f * sqrt(35.f / (2.f * PI)) * (3 * x * x - y * y) * y;
		else if (m == -2) result = 0.5f * sqrt(105.f / PI) * x * y * z;
		else if (m == -1) result = 0.25f * sqrt(21.f / (2.f * PI)) * y * (4 * z * z - x * x - y * y);
		else if (m == 0) result = 0.25f * sqrt(7.f / PI) * z * (2 * z * z - 3 * x * x - 3 * y * y);
		else if (m == 1) result = 0.25f * sqrt(21.f / (2.f * PI)) * x * (4 * z * z - x * x - y * y);
		else if (m == 2) result = 0.25f * sqrt(105.f / (PI)) * (x * x - y * y) * z;
		else if (m == 3) result = 0.25f * sqrt(35.f / (2.f*PI)) * (x * x - 3 * y * y) * x;
	}
	else if (l == 4)
	{
		if (m == -4) result = 0.75f * sqrt(35.f / (PI)) * x * y *(x * x - y * y);
		else if (m == -3) result = 0.75f * sqrt(35.f / (2.f*PI)) * (3*x*x-y*y)*y*z;
		else if (m == -2) result = 0.75f * sqrt(5.f / (PI)) * x * y * (7 * z * z - 1.f);
		else if (m == -1) result = 0.75f * sqrt(5.f / (2.f*PI)) * y * z * (7 * z * z - 3.f);
		else if (m == 0) result = (3.f/16.f) * sqrt(1.f / (PI)) * (35 * z * z * z * z - 30*z*z + 3.f);
		else if (m == 1) result = 0.75f * sqrt(5.f / (2.f*PI)) * x*z*(7*z*z - 3.f);
		else if (m == 2) result = (3.f/8.f) * sqrt(5.f / (PI)) * (x * x - y * y) * (7*z*z-1.f);
		else if (m == 3) result = 0.75f * sqrt(35.f / (2.f * PI)) * (x * x - 3 * y * y) * x*z;
		else if (m == 4) result = (3.f / 16.f) * sqrt(35.f / (PI)) * (x*x*(x * x - 3 * y * y)-y*y*(3*x*x-y*y));
	}
	return result;
}

float CalculateSphericalHarmonic(int l, int m, float theta, float phi)
{
	float x = sin(theta) * cos(phi);
	float y = sin(theta) * sin(phi);
	float z = cos(theta);
	float result = 0;
	if (l == 0 && m == 0)
	{
		result = 0.5f * sqrt(1.0f / PI);
	}
	else if (l == 1)
	{
		if (m == -1) result = 0.5f * sqrt(3.f / PI) * y;
		else if (m == 0) result = sqrt(3.f / (4.f * PI)) * z;
		else if (m == 1) result = 0.5f * sqrt(3.f / PI) * x;
	}
	else if (l == 2)
	{
		if (m == 0) result = 0.25f * sqrt(5.f / PI) * (-x * x - y * y + 2 * z * z);
		else if (m == 1) result = 0.5f * sqrt(15.f / PI) * x * z;
		else if (m == -1) result = 0.5f * sqrt(15.f / PI) * y * z;
		else if (m == 2) result = 0.25f * sqrt(15.f / PI) * (x * x - y * y);
		else if (m == -2) result = 0.5f * sqrt(15.f / PI) * x * y;
	}
	else
	{
		result = CalculateSphericalHarmonic(l, m, x, y, z);
	}
	return result;
}

//float CalculateSphericalHarmonic(int l, int m, float x, float y, float z)
//{
//	float result;
//	if (l == 0 && m == 0)
//	{
//		result = 0.5f * sqrt(1.0f / PI);
//	}
//	else if (l == 1)
//	{
//		if (m == -1) result = -0.5f * sqrt(3.f / PI) * y;
//		else if (m == 0) result = sqrt(3.f / (4.f * PI)) * z;
//		else if (m == 1) result = -0.5f * sqrt(3.f / PI) * x;
//	}
//	else if (l == 2)
//	{
//		if (m == 0) result = 0.25f * sqrt(5.f / PI) * (-x * x - y * y + 2 * z * z);
//		else if (m == 1) result = -0.5f * sqrt(15.f / PI) * x * z;
//		else if (m == -1) result = -0.5f * sqrt(15.f / PI) * y * z;
//		else if (m == 2) result = 0.25f * sqrt(15.f / PI) * (x * x - y * y);
//		else if (m == -2) result = 0.5f * sqrt(15.f / PI) * x * y;
//	}
//	return result;
//}
void PrecomputeSHFunctions(Probe& probe, int bands)
{
	const size_t coefficientCount = static_cast<size_t>(bands * bands);
	for (Ray& ray : probe.rays)
	{
		if (ray.sh_functions.size() >= coefficientCount)
			continue;
		ray.sh_functions.resize(coefficientCount);
		for (int l = 0; l < bands; l++)
			for (int m = -l; m <= l; m++)
			{
				int j = l * (l + 1) + m;
				ray.sh_functions[j] = CalculateSphericalHarmonic(l, m, ray.theta, ray.phi);
			}
	}
}

glm::vec3* ProjectRadianceFunctionSH(Probe& probe, int bands)
{
	glm::vec3* coeffs=new glm::vec3[bands * bands];
	PrecomputeSHFunctions(probe, bands);
	for (int i = 0; i < bands * bands; i++)
	{
		coeffs[i].r = 0.0f;
		coeffs[i].g = 0.0f;
		coeffs[i].b = 0.0f;
	}
	for (size_t surfelIndex = 0; surfelIndex < probe.surfels.size(); ++surfelIndex)
	{
		const size_t rayIndex = probe.surfelRayIndices.size() == probe.surfels.size()
			? probe.surfelRayIndices[surfelIndex]
			: surfelIndex;
		if (rayIndex >= probe.rays.size())
			continue;
		Surfel& surfel = probe.surfels[surfelIndex];
		for (int j = 0; j < bands * bands; j++)
		{
			float sh_function = probe.rays[rayIndex].sh_functions[j];
			coeffs[j].r += (surfel.color.r * sh_function);
			coeffs[j].g += (surfel.color.g * sh_function);
			coeffs[j].b += (surfel.color.b * sh_function);
		}
	}
	const float scale = probe.rays.empty() ? 0.0f : 4.0f * PI / static_cast<float>(probe.rays.size());
	for (int i = 0; i < bands * bands; i++)
	{
		coeffs[i].r *= scale;
		coeffs[i].g *= scale;
		coeffs[i].b *= scale;
	}
	return coeffs;
}
float LambertIrradianceBandFactor(int band)
{
	if (band == 0)
		return PI;
	if (band == 1)
		return 2.0f * PI / 3.0f;
	if (band == 2)
		return PI / 4.0f;
	return 0.0f;
}

glm::vec3* ProjectIrradianceFunctionSH(Probe& probe, int bands)
{
	// 先将 incoming radiance 投影到 SH，再以解析 clamped-cosine kernel 卷积。
	// 这与 Lambert irradiance 定义等价，并避免离散 cosine convolution 后再次投影的双重 sampling error。
	glm::vec3* coeffs = ProjectRadianceFunctionSH(probe, bands);
	for (int l = 0; l < bands; ++l)
	{
		const float bandFactor = LambertIrradianceBandFactor(l);
		for (int m = -l; m <= l; ++m)
			coeffs[l * (l + 1) + m] *= bandFactor;
	}
	return coeffs;
}
int probe_is_inCube(Probe& probe, int cube_num, glm::vec3 cubePositions[], float cube_length)
{
	glm::vec3 pos = probe.position;
	for (int i = 0; i < cube_num; i++)
	{
		if (std::fabs(cubePositions[i].x - pos.x) < cube_length / 2.0f
			&& std::fabs(cubePositions[i].y - pos.y) < cube_length / 2.0f
			&& std::fabs(cubePositions[i].z - pos.z) < cube_length / 2.0f) return i; //return Cube id
	}
	return -1;//probe is not in Cubes
}
void improve_probesInCubes(std::vector<Probe>& probes, int cube_num, glm::vec3 cubePositions[], std::vector<TrianglePlane>& trianglePlanes, int wall_num, Light& light)
{
	for (int i = 0; i < probes.size(); i++)
	{
		int id = probe_is_inCube(probes[i], cube_num, cubePositions, 2.0f);
		if (id != -1)
		{
			std::vector<TrianglePlane> trianglePlanes_tmp;
			for (int j = 0; j < trianglePlanes.size(); j++)
			{
				if (!(j >= (12 * wall_num + id * 12) && j < (12 * wall_num + (id + 1) * 12)))
				{
					trianglePlanes_tmp.push_back(trianglePlanes[j]);
				}
			}
			/*trianglePlanes_tmp=GetTrianglePlanes(wall_num, wallVertices, wall_material_objectColor, wallPositions, wallAngle, wallAxis,
				0, cubeVertices, cube_material_objectColor, cubePositions);*/
			probes[i] = Probe(probes[i].position, trianglePlanes_tmp, light);
		}
	}
}
