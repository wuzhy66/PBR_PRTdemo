#pragma once
#include <glm/glm.hpp>
#include <vector>
#include <iostream>
#include <algorithm>
#include <cmath>
#include <cstdint>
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
	float a = roughness * roughness;
	float a2 = a * a;
	float NdotH = max(glm::dot(N, H), 0.0f);
	float NdotH2 = NdotH * NdotH;

	float nom = a2;
	float denom = (NdotH2 * (a2 - 1.0f) + 1.0f);
	denom = PI * denom * denom;

	return nom / denom;
}
// ----------------------------------------------------------------------------
float GeometrySchlickGGX(float NdotV, float roughness)
{

	float r = (roughness + 1.0f);
	float k = (r * r) / 8.0f;

	float nom = NdotV;
	float denom = NdotV * (1.0f - k) + k;

	return nom / denom;
}
// ----------------------------------------------------------------------------
float GeometrySmith(glm::vec3 N, glm::vec3 V, glm::vec3 L, float roughness)
{
	float NdotV = max(glm::dot(N, V), 0.0f);
	float NdotL = max(glm::dot(N, L), 0.0f);
	float ggx2 = GeometrySchlickGGX(NdotV, roughness);
	float ggx1 = GeometrySchlickGGX(NdotL, roughness);

	return ggx1 * ggx2;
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

glm::vec3 getFragColor(glm::vec3& FragPos, glm::vec3& viewPos, glm::vec3& Normal, Material& material, Light& light, std::vector<TrianglePlane>& triangleplanes);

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
	int linearIntersectTriangle(TrianglePlane& trianglePlane, glm::vec3& intersection, float& t) const
	{
		glm::vec3& v0 = trianglePlane.v0;
		glm::vec3& v1 = trianglePlane.v1;
		glm::vec3& v2 = trianglePlane.v2;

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
	int linearIntersectTriangle(TrianglePlane& trianglePlane) const
	{
		glm::vec3 intersection;
		float t;
		return linearIntersectTriangle(trianglePlane, intersection, t);
	}
};

glm::vec3 getFragColor(glm::vec3& FragPos,glm::vec3& viewPos, glm::vec3& Normal, Material& material, Light& light, std::vector<TrianglePlane>& trianglePlanes)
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
		const glm::vec3 H = glm::normalize(V + L);
		glm::vec3 F0(dielectricF0FromIor(material.ior));
		F0 = glm::mix(F0, material.albedo, material.metallic);
		const glm::vec3 radiance = light.color / (lightDistance * lightDistance);
		const float NDF = DistributionGGX(N, H, material.roughness);
		const float G = GeometrySmith(N, V, L, material.roughness);
		const glm::vec3 F = fresnelSchlick(max(glm::dot(H, V), 0.0f), F0);
		const glm::vec3 numerator = NDF * G * F;
		const float denominator = 4.0f * max(glm::dot(N, V), 0.0f) * max(glm::dot(N, L), 0.0f) + 0.001f;
		const glm::vec3 specular = numerator / denominator;
		glm::vec3 kD = (glm::vec3(1.0f) - F) * (1.0f - material.metallic);
		const float NdotL = max(glm::dot(N, L), 0.0f);
		result = (kD * material.albedo / PI + specular) * radiance * NdotL;
	}

	if (probe_useShadow)
	{
		// 该 epsilon 仅用于避免 shadow ray 与发射面自相交，不改变光照能量。
		const float rayEpsilon = 1.0e-4f;
		Ray ray(FragPos + N * rayEpsilon, L);
		for (TrianglePlane& trianglePlane : trianglePlanes)
		{
			glm::vec3 intersection;
			float t;
			int interType = ray.linearIntersectTriangle(trianglePlane, intersection, t);
			if (interType == 0 && t < lightDistance - rayEpsilon)
			{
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
	Surfel(glm::vec3 pos, glm::vec3 probePos, glm::vec3 norm, Material& material, Light& light, std::vector<TrianglePlane>& triangleplanes) :position(pos), probePosition(probePos), normal(norm)
	{
		surfel_material = material;
		color = getFragColor(position, probePosition, normal, material, light, triangleplanes);
	}

	Surfel(glm::vec3 pos, glm::vec3 probePos, TrianglePlane& trianglePlane, Light& light, std::vector<TrianglePlane>& triangleplanes) :position(pos), probePosition(probePos), normal(trianglePlane.normal)
	{
		surfel_material = trianglePlane.material;
		color = getFragColor(position, probePosition, normal, trianglePlane.material, light, triangleplanes);
	}
	
	void SetColor(Light& light, vector<TrianglePlane>& triangleplanes)
	{
		color = getFragColor(position, probePosition, normal, surfel_material, light, triangleplanes);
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
		GenerateSurfels(trianglePlanes,light);
		CalculateIrradiance();
	}

	void GenerateSampleRays(int N=10)
	{
		rays.clear();
		const int sampleCount = N * N;
		if (sampleCount <= 0)
			return;

		// Deterministic spherical Fibonacci sequence：每个 probe 使用稳定的 phase，
		// 避免 rand()/wall clock 造成跨运行不一致，也避免所有 probe 共享完全相同的样本纹理。
		const std::uint32_t seed = static_cast<std::uint32_t>(
			std::abs(static_cast<int>(std::floor(position.x * 17.0f))) * 73856093u
			^ std::abs(static_cast<int>(std::floor(position.y * 31.0f))) * 19349663u
			^ std::abs(static_cast<int>(std::floor(position.z * 47.0f))) * 83492791u);
		const float phase = static_cast<float>(seed % 100000u) / 100000.0f;
		const float goldenAngle = PI * (3.0f - std::sqrt(5.0f));
		for (int sample = 0; sample < sampleCount; ++sample)
		{
			const float u = (static_cast<float>(sample) + 0.5f) / static_cast<float>(sampleCount);
			const float z = 1.0f - 2.0f * u;
			const float radius = std::sqrt(std::max(0.0f, 1.0f - z * z));
			const float phi = goldenAngle * static_cast<float>(sample) + phase * 2.0f * PI;
			const glm::vec3 dir(radius * std::cos(phi), radius * std::sin(phi), z);
			const float theta = std::acos(glm::clamp(z, -1.0f, 1.0f));
			rays.push_back(Ray(position, dir, theta, phi));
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
	void GenerateSurfels(std::vector<TrianglePlane>& trianglePlanes, Light& light)
	{
		surfels.clear();
		surfelRayIndices.clear();
		for (size_t rayIndex = 0; rayIndex < rays.size(); ++rayIndex)
		{
			Ray& ray = rays[rayIndex];
			Surfel surfel;
			float t=-0.0001f;
			for (TrianglePlane& trianglePlane : trianglePlanes)
			{
				glm::vec3 intersection;
				float t_tmp;
				int interType = ray.linearIntersectTriangle(trianglePlane, intersection, t_tmp);
				if (interType == 0)
				{
					Surfel surfel_tmp(intersection, position, trianglePlane, light, trianglePlanes);
					if (t < 0.0f) { t = t_tmp; surfel = surfel_tmp; }
					else
					{
						if (t_tmp < t) { t = t_tmp; surfel = surfel_tmp; }
					}
				}
			}
			if (t > 0.0f)
			{
				surfels.push_back(surfel);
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

std::vector<Probe> GenerateProbes(std::vector<glm::vec3>& probePositions, std::vector<TrianglePlane>& trianglePlanes, Light& light)
{
	std::vector<Probe> probes;
	for (glm::vec3& probePosition : probePositions)
	{
		Probe probe(probePosition, trianglePlanes, light);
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
	for (Ray& ray : probe.rays)
	{
		ray.sh_functions.resize(bands * bands);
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

// 直接对 incoming radiance 做 SH 投影，再应用 Lambertian cosine convolution。
// 对 real SH，cosine kernel 的 band factors 为 A0=PI、A1=2PI/3、A2=PI/4；
// l>=3 的理想 Lambertian convolution 为 0，因此避免 irradiance 的二次 Monte Carlo 投影噪声。
glm::vec3* ProjectIrradianceConvolvedSH(Probe& probe, int bands)
{
	glm::vec3* coeffs = ProjectRadianceFunctionSH(probe, bands);
	for (int l = 0; l < bands; ++l)
	{
		float convolutionFactor = 0.0f;
		if (l == 0)
			convolutionFactor = PI;
		else if (l == 1)
			convolutionFactor = 2.0f * PI / 3.0f;
		else if (l == 2)
			convolutionFactor = PI / 4.0f;

		for (int m = -l; m <= l; ++m)
		{
			const int coefficientIndex = l * (l + 1) + m;
			coeffs[coefficientIndex] *= convolutionFactor;
		}
	}
	return coeffs;
}

glm::vec3* ProjectIrradianceFunctionSH(Probe& probe, int bands)
{
	glm::vec3* coeffs = new glm::vec3[bands * bands];
	PrecomputeSHFunctions(probe, bands);
	for (int i = 0; i < bands * bands; i++)
	{
		coeffs[i].r = 0.0f;
		coeffs[i].g = 0.0f;
		coeffs[i].b = 0.0f;
	}
	const size_t sampleCount = std::min(probe.irradiances.size(), probe.rays.size());
	for (size_t i = 0; i < sampleCount; ++i)
	{
		glm::vec3& irradience = probe.irradiances[i];
		for (int j = 0; j < bands * bands; j++)
		{
			float sh_function = probe.rays[i].sh_functions[j];
			coeffs[j].r += (irradience.r * sh_function);
			coeffs[j].g += (irradience.g * sh_function);
			coeffs[j].b += (irradience.b * sh_function);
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
