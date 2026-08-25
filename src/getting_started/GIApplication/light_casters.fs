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
uniform float shadowTexelWorldScale; // 每单位距离对应的 shadow-map texel world size（90° cube face: 2/resolution）

uniform bool useShadow;
uniform bool show_directLight;
uniform bool show_indirectLight;
uniform int rendererMode; // 0 = Phong, 1 = PBR
uniform vec3 probeGridMin;
uniform vec3 probeGridMax;
uniform vec3 probeGridSize;

// Normal-offset hard shadow：point light 无面积，几何阴影应锐利。self-shadow acne 与
// peter-panning 的根源是固定 world bias 与 shadow-map 离散化。这里改用随距离增长的
// texel world size 作为尺度：沿法线把采样点推离表面（消除 acne），并叠加随 grazing
// 角增大的 slope-scaled bias（world units），既不产生固定 bias 造成的阴影脱离。
// 单点采样会让 cast-shadow 边缘出现 shadow-map 量化造成的 stair-stepping；用固定的
// PCF kernel 在 world 空间沿两条与视线正交的切向偏移多次采样，抗锯齿化该离散误差，
// 不引入非物理的软阴影半径（偏移尺度与单个 texel 相当）。
float ShadowCalculation(vec3 fragPos, vec3 N, vec3 L)
{
    vec3 fragToLight = fragPos - light.position;
    float currentDepth = length(fragToLight);
    // 该距离处一个 shadow texel 的 world 尺寸（90° 面：半高≈距离）。
    float texelWorld = currentDepth * shadowTexelWorldScale;
    float NdotL = max(dot(N, L), 0.0);
    float grazing = 1.0 - NdotL;
    // 沿法线偏移采样点，随 grazing 增大——把 lookup 方向推向表面外侧，避免自遮挡。
    vec3 offsetPos = fragPos + N * texelWorld * (1.5 + 3.0 * grazing);
    float bias = texelWorld * (0.75 + 2.5 * grazing);

    // 构造与 fragToLight 正交的两条切向，作为 PCF kernel 的偏移基。
    vec3 dir = normalize(offsetPos - light.position);
    vec3 up = abs(dir.y) < 0.99 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);
    vec3 tangent = normalize(cross(up, dir));
    vec3 bitangent = cross(dir, tangent);
    // kernel 半径约 1 个 texel 的 world 尺寸，仅抗锯齿 shadow-map 离散化，不做人为软化。
    float radius = texelWorld * 1.25;

    const int SAMPLE_COUNT = 5;
    vec2 offsets[SAMPLE_COUNT] = vec2[SAMPLE_COUNT](
        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0));
    float shadow = 0.0;
    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        vec3 sampleVec = (offsetPos - light.position)
            + (tangent * offsets[i].x + bitangent * offsets[i].y) * radius;
        float closestDepth = texture(depthMap, sampleVec).r * far_plane;
        shadow += (currentDepth - bias) > closestDepth ? 1.0 : 0.0;
    }
    return shadow / float(SAMPLE_COUNT);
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
    float a = roughness*roughness;
    float a2 = a*a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH*NdotH;

    float nom   = a2;
    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    denom = PI * denom * denom;

    return nom / denom;
}
// ----------------------------------------------------------------------------
float GeometrySchlickGGX(float NdotV, float roughness)
{

    float r = (roughness + 1.0);
    float k = (r*r) / 8.0;

    float nom   = NdotV;
    float denom = NdotV * (1.0 - k) + k;

    return nom / denom;
}
// ----------------------------------------------------------------------------
float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness)
{
    float NdotV = max(dot(N, V), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float ggx2 = GeometrySchlickGGX(NdotV, roughness);
    float ggx1 = GeometrySchlickGGX(NdotL, roughness);

    return ggx1 * ggx2;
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
            float shadow = useShadow ? ShadowCalculation(FragPos, N, L) : 0.0;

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
                vec3 H = normalize(V + L);
                vec3 F0 = mix(vec3(dielectricF0FromIor(material.ior)), material.albedo, material.metallic);
                vec3 radiance = light.color / (distance * distance);
                float NDF = DistributionGGX(N, H, material.roughness);
                float G = GeometrySmith(N, V, L, material.roughness);
                vec3 F = fresnelSchlick(max(dot(H, V), 0.0), F0);
                vec3 numerator = NDF * G * F;
                float denominator = 4.0 * max(dot(N, V), 0.0) * max(dot(N, L), 0.0) + 0.001;
                vec3 specular = numerator / denominator;
                vec3 kD = (vec3(1.0) - F) * (1.0 - material.metallic);
                float NdotL = max(dot(N, L), 0.0);
                directResult += (1.0 - shadow) * (kD * material.albedo / PI + specular) * radiance * NdotL;
            }
        }
        
    if(show_indirectLight)
    {
        vec3 normalizedGridPosition = clamp(
            (FragPos - probeGridMin) / (probeGridMax - probeGridMin),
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
