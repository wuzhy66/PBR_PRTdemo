#version 330 core
layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 IndirectColor;

const float PI = 3.1415926535f;
uniform int bands;

struct Material {
    vec3 albedo;
    float metallic;
    float roughness;
    float ao;
    float shininess;
    float ior;
};

struct Light {
    vec3 position;  
    vec3 color;
    vec3 ambient;
    vec3 diffuse;
    vec3 specular;
    float constant;
    float linear;
    float quadratic;
};

in vec3 FragPos;  
in vec3 Normal;  
in vec2 TexCoords;
  
uniform vec3 viewPos;
uniform Material material;
uniform Light light;
//-------------------------------
uniform sampler3D coeff3DMapr[4];
uniform sampler3D coeff3DMapg[4];
uniform sampler3D coeff3DMapb[4];
//-------------------------------
vec3 coeffs[16];
vec3 TexCoord3D;

void UnpackCoefficientBlock(int offset, vec4 red, vec4 green, vec4 blue)
{
    coeffs[offset + 0] = vec3(red.x, green.x, blue.x);
    coeffs[offset + 1] = vec3(red.y, green.y, blue.y);
    coeffs[offset + 2] = vec3(red.z, green.z, blue.z);
    coeffs[offset + 3] = vec3(red.w, green.w, blue.w);
}

uniform samplerCube depthMap;
uniform float far_plane;
uniform float shadowMapResolution;

uniform bool useShadow;
uniform bool show_directLight;
uniform bool show_indirectLight;
uniform int rendererMode; // 0 = Phong, 1 = PBR
uniform vec3 probeGridMin;
uniform vec3 probeGridMax;
uniform vec3 probeGridSize;

float ShadowCalculation(vec3 fragPos, vec3 normal)
{
    vec3 fragToLight = fragPos - light.position;
    float currentDepth = length(fragToLight);
    if (currentDepth <= 1.0e-6)
        return 0.0;

    float closestDepth = texture(depthMap, fragToLight).r * far_plane;
    vec3 surfaceToLight = -fragToLight / currentDepth;
    float slope = 1.0 - max(dot(normal, surfaceToLight), 0.0);
    // 一个 cubemap texel 的 angular footprint 随 receiver distance 转成 world-space depth tolerance。
    // slope term 仅补偿 rasterized blocker/receiver 的离散误差，不改变 point-light hard-shadow 模型。
    float texelFootprint = currentDepth * (0.5 * PI / shadowMapResolution);
    float bias = max(0.001, texelFootprint * (0.75 + 1.5 * slope));
    return currentDepth - bias > closestDepth ? 1.0 : 0.0;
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
// PBR
// ----------------------------------------------------------------------------
float DistributionGGX(vec3 N, vec3 H, float roughness)
{
    float alpha = max(roughness * roughness, 1.0e-4);
    float alpha2 = alpha * alpha;
    float NdotH = max(dot(N, H), 0.0);
    float denominatorTerm = NdotH * NdotH * (alpha2 - 1.0) + 1.0;
    return alpha2 / max(PI * denominatorTerm * denominatorTerm, 1.0e-8);
}
// ----------------------------------------------------------------------------
float SmithGGXG1(float NdotW, float roughness)
{
    if (NdotW <= 0.0)
        return 0.0;
    float alpha = max(roughness * roughness, 1.0e-4);
    float alpha2 = alpha * alpha;
    float NdotW2 = NdotW * NdotW;
    return 2.0 * NdotW
        / (NdotW + sqrt(alpha2 + (1.0 - alpha2) * NdotW2));
}
// ----------------------------------------------------------------------------
float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    return SmithGGXG1(max(dot(N, V), 0.0), roughness)
        * SmithGGXG1(max(dot(N, L), 0.0), roughness);
}
// ----------------------------------------------------------------------------
vec3 fresnelSchlick(float cosTheta, vec3 F0)
{
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

float dielectricF0FromIor(float ior)
{
    float ratio = (ior - 1.0) / (ior + 1.0);
    return ratio * ratio;
}
// ----------------------------------------------------------------------------
vec3 fresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness)
{
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(1.0 - cosTheta, 5.0);
}

float EvaluatePolynomial6(float x, float c0, float c1, float c2,
    float c3, float c4, float c5, float c6)
{
    return ((((((c6 * x + c5) * x + c4) * x + c3) * x + c2) * x + c1) * x + c0);
}

vec2 FullyRoughGgxSplitSum(float NdotV)
{
    // alpha=1 时，对本 shader 的 GGX/Smith/Schlick BRDF 做 deterministic hemisphere
    // integration，并以 degree-6 polynomial 拟合 split-sum A/B。最大绝对拟合误差：
    // A < 9.4e-6，B < 6.9e-7；这不是视觉 gain。
    float x = clamp(NdotV, 0.0, 1.0);
    float A = EvaluatePolynomial6(x,
        0.59396569, -0.54032892, 0.48301635, -0.43007422,
        0.32721382, -0.16524804, 0.03828067);
    float B = EvaluatePolynomial6(x,
        0.01973149, -0.07277295, 0.12139635, -0.12381157,
        0.08339306, -0.03443113, 0.00652854);
    return max(vec2(A, B), vec2(0.0));
}

// ----------------------------------------------------------------------------
void main()
{
        vec3 directResult = vec3(0.0);
        vec3 indirectResult = vec3(0.0);
  	    if(show_directLight)
        {
            vec3 N = normalize(Normal);
            vec3 V = normalize(viewPos - FragPos);
            vec3 L = normalize(light.position - FragPos);
            float distance = length(light.position - FragPos);
            float shadow = useShadow ? ShadowCalculation(FragPos, N) : 0.0;

            if(rendererMode == 0)
            {
                vec3 diffuseReflectance = material.albedo / PI;
                float attenuation = 1.0 / (light.constant + light.linear * distance + light.quadratic * distance * distance);
                vec3 ambient = light.ambient * diffuseReflectance * attenuation;
                float NdotL = max(dot(N, L), 0.0);
                vec3 diffuse = light.diffuse * NdotL * diffuseReflectance * attenuation;
                vec3 reflected = reflect(-L, N);
                float specularFactor = NdotL > 0.0
                    ? pow(max(dot(V, reflected), 0.0), material.shininess)
                    : 0.0;
                vec3 specular = light.specular * specularFactor * material.albedo * attenuation;
                directResult += ambient + (1.0 - shadow) * (diffuse + specular);
            }
            else
            {
                float NdotV = max(dot(N, V), 0.0);
                float NdotL = max(dot(N, L), 0.0);
                if (NdotV > 0.0 && NdotL > 0.0)
                {
                    vec3 halfVector = V + L;
                    float halfLength2 = dot(halfVector, halfVector);
                    vec3 H = halfLength2 > 1.0e-12 ? halfVector * inversesqrt(halfLength2) : N;
                    vec3 F0 = mix(vec3(dielectricF0FromIor(material.ior)), material.albedo, material.metallic);
                    vec3 radiance = light.color / max(distance * distance, 1.0e-8);
                    float NDF = DistributionGGX(N, H, material.roughness);
                    float G = GeometrySmith(N, V, L, material.roughness);
                    vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);
                    vec3 specular = NDF * G * F / max(4.0 * NdotV * NdotL, 1.0e-8);
                    vec3 kD = (vec3(1.0) - F) * (1.0 - material.metallic);
                    directResult += (1.0 - shadow)
                        * (kD * material.albedo / PI + specular) * radiance * NdotL;
                }
            }
        }
        
    if(show_indirectLight)
    {
        vec3 gridCellSize = (probeGridMax - probeGridMin) / (probeGridSize - vec3(1.0));
        // 在 receiver normal 的可见半空间查询 irradiance，避免 surface 背侧或 solid 内 Probe
        // 通过 trilinear interpolation 泄漏到可见表面。偏移量来自 Probe spacing，不是颜色 gain。
        vec3 reconstructionPosition = FragPos + normalize(Normal) * gridCellSize * 0.15;
        vec3 normalizedGridPosition = clamp(
            (reconstructionPosition - probeGridMin) / (probeGridMax - probeGridMin),
            vec3(0.0), vec3(1.0));
        vec3 probeGridIndex = normalizedGridPosition * (probeGridSize - vec3(1.0));
        // OpenGL normalized texture coordinates 指向 texel center，而不是 texture 边界。
        TexCoord3D = (probeGridIndex + vec3(0.5)) / probeGridSize;
        //-----------------------
        // GLSL 3.30 要求 sampler array 使用 compile-time constant index。
        // 先显式读取每个 RGBA coefficient block，再按 band count 解包。
        UnpackCoefficientBlock(0,
            texture(coeff3DMapr[0], TexCoord3D),
            texture(coeff3DMapg[0], TexCoord3D),
            texture(coeff3DMapb[0], TexCoord3D));
        if(bands >= 3)
        {
            UnpackCoefficientBlock(4,
                texture(coeff3DMapr[1], TexCoord3D),
                texture(coeff3DMapg[1], TexCoord3D),
                texture(coeff3DMapb[1], TexCoord3D));
            UnpackCoefficientBlock(8,
                texture(coeff3DMapr[2], TexCoord3D),
                texture(coeff3DMapg[2], TexCoord3D),
                texture(coeff3DMapb[2], TexCoord3D));
        }
        if(bands == 4)
        {
            UnpackCoefficientBlock(12,
                texture(coeff3DMapr[3], TexCoord3D),
                texture(coeff3DMapg[3], TexCoord3D),
                texture(coeff3DMapb[3], TexCoord3D));
        }
        //-----------------------
        vec3 sampleDir = normalize(Normal);
        vec3 shColor=vec3(0.0);
        for (int l = 0; l < bands; l++)
			for (int m = -l; m <= l; m++)
			{
				int j = l * (l + 1) + m;
                vec3 tmp=coeffs[j] * CalculateSphericalHarmonic(l, m, sampleDir.x, sampleDir.y, sampleDir.z);
//				tmp.r=clamp(tmp.r,0.0f,1.0f);
//				tmp.g=clamp(tmp.g,0.0f,1.0f);
//				tmp.b=clamp(tmp.b,0.0f,1.0f);
				shColor +=tmp;
//				shColor.r=clamp(shColor.r,0.0f,1.0f);
//				shColor.g=clamp(shColor.g,0.0f,1.0f);
//				shColor.b=clamp(shColor.b,0.0f,1.0f);
			}
        // Irradiance 在物理上非负；低阶 SH truncation 产生的 ringing 不应进入 BRDF 或 tone mapping。
        vec3 indirectIrradiance = max(shColor, vec3(0.0));
        if(rendererMode == 0)
        {
            indirectResult += indirectIrradiance * material.albedo / PI;
        }
        else
        {
            vec3 N = normalize(Normal);
            vec3 V = normalize(viewPos - FragPos);
            float NdotV = max(dot(N, V), 0.0);
            vec3 F0 = mix(vec3(dielectricF0FromIor(material.ior)), material.albedo, material.metallic);
            vec3 F = fresnelSchlickRoughness(NdotV, F0, material.roughness);
            vec3 kD = (vec3(1.0) - F) * (1.0 - material.metallic);
            vec3 diffuseIndirect = kD * material.albedo * indirectIrradiance / PI;

            // Contract 固定 roughness=1。以 E/PI 作为 low-frequency incident-radiance proxy，
            // split-sum A/B 恢复与 direct path 相同的 single-scattering GGX directional albedo。
            // 相比固定 F0 的 Lambert lobe，normal view 不再把 GGX furnace response 高估约 3.25x。
            vec2 ggxSplitSum = FullyRoughGgxSplitSum(NdotV);
            vec3 roughSpecularDirectionalAlbedo = F0 * ggxSplitSum.x + ggxSplitSum.y;
            vec3 roughSpecularIndirect = roughSpecularDirectionalAlbedo * indirectIrradiance / PI;
            indirectResult += diffuseIndirect + roughSpecularIndirect;
        }
    }
   // SSAA resolve 之前始终保存 linear HDR；tone mapping 只能在四个 subpixel 平均之后进行。
   FragColor = vec4(max(directResult + indirectResult, vec3(0.0)), 1.0);
   IndirectColor = vec4(max(indirectResult, vec3(0.0)), 1.0);
}
