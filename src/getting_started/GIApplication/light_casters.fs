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
uniform sampler3D probeValidityMap;
//-------------------------------
vec3 coeffs[16];
vec3 TexCoord3D;

void AccumulateCoefficientBlock(int offset, vec4 red, vec4 green, vec4 blue, float weight)
{
    coeffs[offset + 0] += weight * vec3(red.x, green.x, blue.x);
    coeffs[offset + 1] += weight * vec3(red.y, green.y, blue.y);
    coeffs[offset + 2] += weight * vec3(red.z, green.z, blue.z);
    coeffs[offset + 3] += weight * vec3(red.w, green.w, blue.w);
}

void AccumulateProbeCoefficients(ivec3 probeIndex, float weight)
{
    AccumulateCoefficientBlock(0,
        texelFetch(coeff3DMapr[0], probeIndex, 0),
        texelFetch(coeff3DMapg[0], probeIndex, 0),
        texelFetch(coeff3DMapb[0], probeIndex, 0), weight);
    if(bands >= 3)
    {
        AccumulateCoefficientBlock(4,
            texelFetch(coeff3DMapr[1], probeIndex, 0),
            texelFetch(coeff3DMapg[1], probeIndex, 0),
            texelFetch(coeff3DMapb[1], probeIndex, 0), weight);
        AccumulateCoefficientBlock(8,
            texelFetch(coeff3DMapr[2], probeIndex, 0),
            texelFetch(coeff3DMapg[2], probeIndex, 0),
            texelFetch(coeff3DMapb[2], probeIndex, 0), weight);
    }
    if(bands == 4)
    {
        AccumulateCoefficientBlock(12,
            texelFetch(coeff3DMapr[3], probeIndex, 0),
            texelFetch(coeff3DMapg[3], probeIndex, 0),
            texelFetch(coeff3DMapb[3], probeIndex, 0), weight);
    }
}

uniform samplerCube depthMap;
uniform float far_plane;

uniform bool useShadow;
uniform bool show_directLight;
uniform bool show_indirectLight;
uniform int rendererMode; // 0 = Phong, 1 = PBR
uniform vec3 probeGridMin;
uniform vec3 probeGridMax;
uniform vec3 probeGridSize;
uniform vec3 probeGridSpacing;

float ShadowCalculation(vec3 fragPos, vec3 surfaceNormal)
{
    vec3 lightToFragment = fragPos - light.position;
    float currentDepth = length(lightToFragment);
    if(currentDepth <= 1.0e-6)
        return 0.0;

    float closestDepth = texture(depthMap, lightToFragment).r * far_plane;
    vec3 fragmentToLight = -lightToFragment / currentDepth;
    float normalIncidence = max(dot(normalize(surfaceNormal), fragmentToLight), 0.0);
    // 一个 cubemap texel 在距离 d 处约覆盖 d * tan(90° / resolution)；这里使用
    // conservative 2-texel footprint，并随 grazing angle 增加，替代固定 world-space bias。
    float texelFootprint = currentDepth * 0.0007670;
    float bias = max(1.0e-4, texelFootprint * (1.0 + 2.0 * (1.0 - normalIncidence)));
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
    float alphaSquared = alpha * alpha;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denominatorBase = NdotH2 * (alphaSquared - 1.0) + 1.0;
    return alphaSquared / max(PI * denominatorBase * denominatorBase, 1.0e-8);
}
// ----------------------------------------------------------------------------
float SmithGGXMasking(float NdotDirection, float alphaSquared)
{
    if(NdotDirection <= 0.0)
        return 0.0;
    float NdotDirection2 = NdotDirection * NdotDirection;
    float root = sqrt(alphaSquared + (1.0 - alphaSquared) * NdotDirection2);
    return 2.0 * NdotDirection / max(NdotDirection + root, 1.0e-8);
}
// ----------------------------------------------------------------------------
float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    float alpha = max(roughness * roughness, 1.0e-4);
    float alphaSquared = alpha * alpha;
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    return SmithGGXMasking(NdotV, alphaSquared) * SmithGGXMasking(NdotL, alphaSquared);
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
                vec3 halfVector = V + L;
                float halfVectorLengthSquared = dot(halfVector, halfVector);
                vec3 F0 = mix(vec3(dielectricF0FromIor(material.ior)), material.albedo, material.metallic);
                vec3 radiance = light.color / max(distance * distance, 1.0e-8);
                float NdotV = max(dot(N, V), 0.0);
                float NdotL = max(dot(N, L), 0.0);
                vec3 specular = vec3(0.0);
                vec3 F = F0;
                if(halfVectorLengthSquared > 1.0e-12 && NdotV > 0.0 && NdotL > 0.0)
                {
                    vec3 H = halfVector * inversesqrt(halfVectorLengthSquared);
                    float NDF = DistributionGGX(N, H, material.roughness);
                    float G = GeometrySmith(N, V, L, material.roughness);
                    F = fresnelSchlick(clamp(dot(H, V), 0.0, 1.0), F0);
                    float denominator = max(4.0 * NdotV * NdotL, 1.0e-8);
                    specular = NDF * G * F / denominator;
                }
                vec3 kD = (vec3(1.0) - F) * (1.0 - material.metallic);
                directResult += (1.0 - shadow) * (kD * material.albedo / PI + specular) * radiance * NdotL;
            }
        }
        
    if(show_indirectLight)
    {
        vec3 sampleDir = normalize(Normal);
        // 将 lookup 点沿 receiver normal 向 free space 偏移，降低 surface 背侧与 solid 内 Probe
        // 参与 reconstruction 的概率；偏移量由各轴 Probe spacing 决定，不改变 radiance 能量。
        vec3 queryPosition = FragPos + sampleDir * (0.15 * min(probeGridSpacing.x,
            min(probeGridSpacing.y, probeGridSpacing.z)));
        vec3 normalizedGridPosition = clamp(
            (queryPosition - probeGridMin) / (probeGridMax - probeGridMin),
            vec3(0.0), vec3(1.0));
        vec3 probeGridIndex = normalizedGridPosition * (probeGridSize - vec3(1.0));
        ivec3 baseIndex = ivec3(floor(probeGridIndex));
        ivec3 maximumIndex = ivec3(probeGridSize) - ivec3(1);
        baseIndex = clamp(baseIndex, ivec3(0), maximumIndex);
        vec3 fraction = probeGridIndex - vec3(baseIndex);
        if(baseIndex.x == maximumIndex.x) fraction.x = 0.0;
        if(baseIndex.y == maximumIndex.y) fraction.y = 0.0;
        if(baseIndex.z == maximumIndex.z) fraction.z = 0.0;

        for(int coefficientIndex = 0; coefficientIndex < 16; ++coefficientIndex)
            coeffs[coefficientIndex] = vec3(0.0);

        float validWeight = 0.0;
        for(int zOffset = 0; zOffset <= 1; ++zOffset)
        {
            for(int yOffset = 0; yOffset <= 1; ++yOffset)
            {
                for(int xOffset = 0; xOffset <= 1; ++xOffset)
                {
                    ivec3 offset = ivec3(xOffset, yOffset, zOffset);
                    ivec3 probeIndex = min(baseIndex + offset, maximumIndex);
                    vec3 axisWeight = mix(vec3(1.0) - fraction, fraction, vec3(offset));
                    float trilinearWeight = axisWeight.x * axisWeight.y * axisWeight.z;
                    float validity = texelFetch(probeValidityMap, probeIndex, 0).r;
                    float weight = trilinearWeight * validity;
                    if(weight > 0.0)
                    {
                        AccumulateProbeCoefficients(probeIndex, weight);
                        validWeight += weight;
                    }
                }
            }
        }
        if(validWeight > 1.0e-6)
        {
            for(int coefficientIndex = 0; coefficientIndex < 16; ++coefficientIndex)
                coeffs[coefficientIndex] /= validWeight;
        }
        //-----------------------
        // GLSL 3.30 要求 sampler array 使用 compile-time constant index；上面的 helper
        // 对每个有效 corner 做 texelFetch，再用归一化后的 trilinear weights reconstruction。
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
            vec3 F0 = mix(vec3(dielectricF0FromIor(material.ior)), material.albedo, material.metallic);
            vec3 F = fresnelSchlickRoughness(max(dot(N, V), 0.0), F0, material.roughness);
            vec3 kD = (vec3(1.0) - F) * (1.0 - material.metallic);
            indirectResult += indirectIrradiance * kD * material.albedo / PI;
        }
    }
   // SSAA resolve 之前始终保存 linear HDR；tone mapping 只能在四个 subpixel 平均之后进行。
   FragColor = vec4(max(directResult + indirectResult, vec3(0.0)), 1.0);
   IndirectColor = vec4(max(indirectResult, vec3(0.0)), 1.0);
}
