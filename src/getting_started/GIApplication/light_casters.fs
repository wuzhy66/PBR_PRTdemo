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

float ShadowCalculation(vec3 fragPos)
{
    vec3 lightPos = light.position;
    // get vector between fragment position and light position
    vec3 fragToLight = fragPos - lightPos;
    // ise the fragment to light vector to sample from the depth map    
    float closestDepth = texture(depthMap, fragToLight).r;
    // it is currently in linear range between [0,1], let's re-transform it back to original depth value
    closestDepth *= far_plane;
    // now get current linear depth as the length between the fragment and light position
    float currentDepth = length(fragToLight);
    // test for shadows
    // Depth cubemap 存储 normalized linear distance；bias 随观察角度增加，
    // 只补偿 raster depth quantization，避免固定大 bias 泄漏遮挡能量。
    vec3 N = normalize(Normal);
    vec3 L = normalize(light.position - fragPos);
    float normalOffset = max(0.0, 1.0 - dot(N, L));
    float bias = max(0.0025, 0.01 * normalOffset);
    float shadow = currentDepth - bias > closestDepth ? 1.0 : 0.0;        
    // display closestDepth as debug (to visualize depth cubemap)
    // FragColor = vec4(vec3(closestDepth / far_plane), 1.0);    
    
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

// ----------------------------------------------------------------------------
void main()
{
        vec3 directResult = vec3(0.0);
        vec3 indirectResult = vec3(0.0);
  	    if(show_directLight)
        {
            vec3 N = normalize(Normal);
            vec3 viewVector = viewPos - FragPos;
            vec3 V = dot(viewVector, viewVector) > 1.0e-12
                ? normalize(viewVector) : N;
            vec3 L = normalize(light.position - FragPos);
            float distance = length(light.position - FragPos);
            float shadow = useShadow ? ShadowCalculation(FragPos) : 0.0;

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
                vec3 H = dot(halfVector, halfVector) > 1.0e-12
                    ? normalize(halfVector) : N;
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
