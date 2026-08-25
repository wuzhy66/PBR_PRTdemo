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

uniform bool useShadow;
uniform bool show_directLight;
uniform bool show_indirectLight;
uniform int rendererMode; // 0 = Phong, 1 = PBR
uniform vec3 probeGridMin;
uniform vec3 probeGridMax;
uniform vec3 probeGridSize;

// Probe irradiance volume 的 tricubic B-spline 重建（Sigg-Hadwiger 8-tap）。
// 硬件 trilinear 只有 C0 连续性：重建场是分段线性的，梯度在每个 cell 边界跳变，
// 人眼把这种梯度不连续放大为 Mach banding（可解释的离散化伪影，而非噪声）。真实
// irradiance 场是光滑的，offline path tracing 不含此结构。cubic B-spline 基函数
// C2 连续，能消除 banding；其权重在每个轴上构成 partition of unity（w0+w1+w2+w3=1），
// 对常量场精确复原、不改变能量，因此不是靠模糊或增益掩盖问题。借助 GPU 的 linear
// 采样把 4x4x4=64 taps 折叠为 8 次 linear-filtered fetch，precompute 成本为零。
vec4 sampleProbeTricubic(sampler3D tex, vec3 coord)
{
    vec3 texSize = probeGridSize;
    // 转到 texel-center 空间（texel center 位于整数坐标）。
    vec3 coordGrid = coord * texSize - 0.5;
    vec3 index = floor(coordGrid);
    vec3 fraction = coordGrid - index;
    vec3 oneFrac = 1.0 - fraction;

    // 三次 B-spline 基函数在四个相邻 texel 上的权重。
    vec3 w0 = (1.0 / 6.0) * oneFrac * oneFrac * oneFrac;
    vec3 w1 = 2.0 / 3.0 - 0.5 * fraction * fraction * (2.0 - fraction);
    vec3 w2 = 2.0 / 3.0 - 0.5 * oneFrac * oneFrac * (2.0 - oneFrac);
    vec3 w3 = (1.0 / 6.0) * fraction * fraction * fraction;

    // 把每轴的两对相邻权重合并为一次 linear fetch，8 taps 覆盖 4^3 支撑域。
    vec3 g0 = w0 + w1;
    vec3 g1 = w2 + w3;
    vec3 mult = 1.0 / texSize;
    vec3 h0 = mult * ((w1 / g0) - 0.5 + index);
    vec3 h1 = mult * ((w3 / g1) + 1.5 + index);

    vec4 t000 = texture(tex, vec3(h0.x, h0.y, h0.z));
    vec4 t100 = texture(tex, vec3(h1.x, h0.y, h0.z));
    vec4 x00 = mix(t100, t000, g0.x);
    vec4 t010 = texture(tex, vec3(h0.x, h1.y, h0.z));
    vec4 t110 = texture(tex, vec3(h1.x, h1.y, h0.z));
    vec4 x10 = mix(t110, t010, g0.x);
    vec4 y0 = mix(x10, x00, g0.y);

    vec4 t001 = texture(tex, vec3(h0.x, h0.y, h1.z));
    vec4 t101 = texture(tex, vec3(h1.x, h0.y, h1.z));
    vec4 x01 = mix(t101, t001, g0.x);
    vec4 t011 = texture(tex, vec3(h0.x, h1.y, h1.z));
    vec4 t111 = texture(tex, vec3(h1.x, h1.y, h1.z));
    vec4 x11 = mix(t111, t011, g0.x);
    vec4 y1 = mix(x11, x01, g0.y);

    return mix(y1, y0, g0.z);
}

float ShadowCalculation(vec3 fragPos, vec3 N, vec3 L)
{
    vec3 lightPos = light.position;
    // fragment 指向 light 的向量用于采样 depth cubemap。
    vec3 fragToLight = fragPos - lightPos;
    float currentDepth = length(fragToLight);

    // Slope-scaled depth bias：掠射面（N·L 接近 0）需要更大的 bias 以避免 self-shadow
    // acne，正射面用小 bias 避免 peter-panning。表达为世界空间距离偏移，与 far_plane
    // 无关，保持物理一致。
    float NdotL = max(dot(N, L), 0.0);
    float bias = max(0.15 * (1.0 - NdotL), 0.02);

    // 有限分辨率 shadow cubemap 的单次硬比较会产生锯齿状边界与 acne。对灯光到 fragment
    // 方向的邻域做固定 20-tap PCF，把可见度平滑为 [0,1]，逼近离线几何精确的软边界。
    // 采样半径随距离缩放，使近处与远处的 penumbra 在屏幕空间大致一致。
    vec3 sampleOffsetDirections[20] = vec3[]
    (
       vec3( 1,  1,  1), vec3( 1, -1,  1), vec3(-1, -1,  1), vec3(-1,  1,  1),
       vec3( 1,  1, -1), vec3( 1, -1, -1), vec3(-1, -1, -1), vec3(-1,  1, -1),
       vec3( 1,  1,  0), vec3( 1, -1,  0), vec3(-1, -1,  0), vec3(-1,  1,  0),
       vec3( 1,  0,  1), vec3(-1,  0,  1), vec3( 1,  0, -1), vec3(-1,  0, -1),
       vec3( 0,  1,  1), vec3( 0, -1,  1), vec3( 0, -1, -1), vec3( 0,  1, -1)
    );
    float shadow = 0.0;
    int samples = 20;
    float diskRadius = (1.0 + currentDepth / far_plane) * 0.012 * far_plane;
    for (int i = 0; i < samples; ++i)
    {
        float closestDepth = texture(depthMap, fragToLight + sampleOffsetDirections[i] * diskRadius).r;
        closestDepth *= far_plane; // [0,1] 还原到 [near,far] 世界距离
        if (currentDepth - bias > closestDepth)
            shadow += 1.0;
    }
    shadow /= float(samples);
    return shadow;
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

// 解析 environment BRDF（Karis「split-sum」DFG 的多项式拟合）。返回 (scale,bias)，
// 使镜面反射率 = F0*scale + bias。它正是 direct lighting 所用单次散射 Cook-Torrance
// GGX 在整个环境上的积分，因此 indirect specular 与 direct specular 共用同一 BRDF 模型，
// 保持能量与外观一致（含 roughness=1 时 GGX 固有的单次散射能量特性）。
vec2 EnvBRDFApprox(float NdotV, float roughness)
{
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    return vec2(-1.04, 1.04) * a004 + r.zw;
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
        // 先显式读取每个 RGBA coefficient block，再按 band count 解包。tricubic
        // B-spline 重建替代硬件 trilinear，消除 probe cell 边界的梯度不连续。
        UnpackCoefficientBlock(0,
            sampleProbeTricubic(coeff3DMapr[0], TexCoord3D),
            sampleProbeTricubic(coeff3DMapg[0], TexCoord3D),
            sampleProbeTricubic(coeff3DMapb[0], TexCoord3D));
        if(bands >= 3)
        {
            UnpackCoefficientBlock(4,
                sampleProbeTricubic(coeff3DMapr[1], TexCoord3D),
                sampleProbeTricubic(coeff3DMapg[1], TexCoord3D),
                sampleProbeTricubic(coeff3DMapb[1], TexCoord3D));
            UnpackCoefficientBlock(8,
                sampleProbeTricubic(coeff3DMapr[2], TexCoord3D),
                sampleProbeTricubic(coeff3DMapg[2], TexCoord3D),
                sampleProbeTricubic(coeff3DMapb[2], TexCoord3D));
        }
        if(bands == 4)
        {
            UnpackCoefficientBlock(12,
                sampleProbeTricubic(coeff3DMapr[3], TexCoord3D),
                sampleProbeTricubic(coeff3DMapg[3], TexCoord3D),
                sampleProbeTricubic(coeff3DMapb[3], TexCoord3D));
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
            // 漫反射 indirect：入射 irradiance 经 Lambertian 1/PI 出射。
            vec3 diffuseIndirect = indirectIrradiance * kD * material.albedo / PI;
            // 镜面 indirect：direct lighting 已含单次散射 GGX specular，但 indirect 之前
            // 完全丢弃了 Fresnel 反射的那部分入射能量（roughness=1 dielectric 约 4%，
            // 掠射更高），非能量守恒且比 offline 偏暗。用解析 split-sum EnvBRDF 补回，
            // 与 direct 共用同一 BRDF 模型。roughness=1 时 GGX 镜叶几乎覆盖整个半球，
            // 其 prefiltered 入射 radiance 即半球平均 radiance = E/PI；在法线方向估计，
            // 避免掠射反射向量指向表面之下而拾取 SH ringing。
            vec2 envBRDF = EnvBRDFApprox(NdotV, material.roughness);
            vec3 specularIndirect = (indirectIrradiance / PI) * (F0 * envBRDF.x + envBRDF.y);
            indirectResult += diffuseIndirect + max(specularIndirect, vec3(0.0));
        }
    }
   // SSAA resolve 之前始终保存 linear HDR；tone mapping 只能在四个 subpixel 平均之后进行。
   FragColor = vec4(max(directResult + indirectResult, vec3(0.0)), 1.0);
   IndirectColor = vec4(max(indirectResult, vec3(0.0)), 1.0);
}
