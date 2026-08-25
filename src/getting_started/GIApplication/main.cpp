#include <glad/glad.h>
#include <GLFW/glfw3.h> 
#include <stb_image.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <learnopengl/filesystem.h>
#include <learnopengl/shader_m.h>
#include <learnopengl/camera.h>
#include <GI/probe.h>
#include "realtime_capture.h"
#include "frame_timing.h"
#include "gl_debug_labels.h"
#include "render_contract.h"
#include "renderdoc_capture.h"
#include <iostream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

int bands = 3;

GLFWwindow* demoInit();
bool configureRenderer(int argc, char* argv[]);
const char* rendererName(RendererMode mode);
void framebuffer_size_callback(GLFWwindow* window, int width, int height);
void mouse_callback(GLFWwindow* window, double xpos, double ypos);
void no_mouse_callback(GLFWwindow* window, double xpos, double ypos);
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset);
void processInput(GLFWwindow *window);
unsigned int loadTexture(const char* path);
unsigned int generateTexture3D(std::vector<glm::vec3*>& all_coeffs, int coeffs_offset, int coefficientCount, int width, int height, int depth, char type);
unsigned int generateProbeValidityTexture(const std::vector<Probe>& probes, int width, int height, int depth);
void refreshCoefficientTextures(std::vector<glm::vec3*>& all_coeffs, int coefficientCount, int width, int height, int depth, unsigned int coefficientMaps[3][4]);
void releaseCoefficientTextures(unsigned int coefficientMaps[3][4]);
void releaseCoefficientArrays(std::vector<glm::vec3*>& coefficients);
bool generateDepthMap(unsigned int& depthMapFBO, unsigned int& depthCubemap,const unsigned int SHADOW_WIDTH = 1024, const unsigned int SHADOW_HEIGHT = 1024);
void drawProbes(Shader& probeShader, std::vector<Probe>& probes, std::vector<glm::vec3*>& all_coeffs);
void renderSphere(); 
void renderCube();
bool configureVisualTestMode(GLFWwindow* window, bool strictAutomationContract);
void setRendererUniforms(Shader& shader);
void requestTestCaseCapture();
void captureTestCaseState();
PrtRealtimeCapture::State currentCaptureState();
bool captureRealtimeFrame();

// settings
const unsigned int SCR_WIDTH = PrtRenderContract::OutputWidth;
const unsigned int SCR_HEIGHT = PrtRenderContract::OutputHeight;
const unsigned int SSAA_SCALE = PrtRenderContract::SsaaScale;
const unsigned int SSAA_WIDTH = SCR_WIDTH * SSAA_SCALE;
const unsigned int SSAA_HEIGHT = SCR_HEIGHT * SSAA_SCALE;
const unsigned int SHADOW_WIDTH = 2048;
const unsigned int SHADOW_HEIGHT = 2048;
const double MAX_FRAME_RATE = 70.0;
const std::size_t PERFORMANCE_REPORT_FRAMES = 30;
const int AUTOMATION_CAPTURE_TIMEOUT_FRAMES = 2100;
bool useShadow = true;
bool probe_useShadow = true;
bool shadowsKeyPressed = false;
bool probe_shadowsKeyPressed = false;
bool dynamic = false;
bool dynamicKeyPressed = false;
bool show_directLight = true;
bool directLightKeyPressed = false;
bool show_indirectLight = true;
bool indirectLightKeyPressed = false; 
bool showProbe = false; 
bool showProbeKeyPressed = false; 

bool leftKeyPressed = false;
bool rightKeyPressed = false;
bool forwardKeyPressed = false;
bool backKeyPressed = false;

bool intensityIncreaseKeyPressed = false;
bool intensityDecreaseKeyPressed = false;

bool Key4Pressed = false;
bool Key3Pressed = false;
bool Key2Pressed = false;
bool snapshotKeyPressed = false;
bool testCaseCaptureRequested = false;
bool realtimeFrameCaptureRequested = false;
std::vector<float> realtimeCombinedLinear;
std::vector<float> realtimeIndirectLinear;
PrtRenderDoc::CaptureController renderDocCapture;
void actionKeyPressed(glm::vec3& lightPos, Light& light);
// camera
Camera camera(glm::vec3(0.0f, 1.0f, 5.0f));
float lastX = SCR_WIDTH / 2.0f;
float lastY = SCR_HEIGHT / 2.0f;
bool firstMouse = true;

// timing
float deltaTime = 0.0f;	// time between current frame and last frame
float lastFrame = 0.0f;

// lighting
 
//glm::vec3 lightAmbient(0.05f, 0.05f, 0.05f);
//glm::vec3 lightDiffuse(1.5f, 1.5f, 1.5f);
//glm::vec3 lightSpecular(0.45f, 0.45f, 0.45f);
//float lightConstant(1.0f);
//float lightLinear(0.045f);
//float lightQuadratic(0.016f);
glm::vec3 lightPos(0.0f, 5.0f, 0.0f);
glm::vec3 lightColor(PrtRenderContract::DefaultLightIntensity);
RendererMode rendererMode = RendererMode::PBR;
Light light(lightPos, lightColor);
// 场景表面按哑光涂漆 dielectric 建模：非金属、粗糙表面、常见涂料 binder 的 IOR 约为 1.5。
// AO 保持 1，避免用预烘焙遮蔽重复削弱实时 diffuse GI。
Material generalMaterial(glm::vec3(1.0f), PrtRenderContract::MaterialMetallic,
    PrtRenderContract::MaterialRoughness, PrtRenderContract::MaterialAo,
    16.0f, PrtRenderContract::MaterialIor);
// esc
bool esc_is_pressed = false;
bool escapeKeyPressed = false;

bool use_ambientCube = true;

int main(int argc, char* argv[])
{
    if (!configureRenderer(argc, argv))
        return -1;
    renderDocCapture.initialize(FileSystem::getPath("captures/renderdoc/PRTdemo"));
    GLFWwindow* window = demoInit();
    if(window==NULL)return -1;
    const char* automatedCapture = std::getenv("PRT_REALTIME_CAPTURE_ONCE");
    const bool captureRealtimeOnce = automatedCapture != nullptr && std::string(automatedCapture) == "1";
    if (!configureVisualTestMode(window, captureRealtimeOnce))
    {
        glfwTerminate();
        return 2;
    }
    bool captureRealtimeOnceRequested = false;
    bool captureRealtimeOnceFailed = false;
    int captureRealtimeOnceFrames = 0;
    // configure global opengl state 
    // -----------------------------
    glEnable(GL_DEPTH_TEST); 
    glEnable(GL_CULL_FACE);
    // glCullFace(GL_FRONT);

    // build and compile our shader zprogram
    // ------------------------------------
    // Shader ourShader("camera.vs", "camera.fs"); 
    Shader lightingShader("light_casters.vs", "light_casters.fs");
    Shader CubeShader("light_casters.vs", "light_casters.fs");
    Shader lightSourceShader("light_source.vs", "light_source.fs");
    Shader probeShader("probe.vs", "probe.fs"); 
    Shader simpleDepthShader("point_shadows_depth.vs", "point_shadows_depth.fs", "point_shadows_depth.gs"); 
    Shader ssaaResolveShader("ssaa_resolve.vs", "ssaa_resolve.fs");
    PrtGlDebug::labelObject(GL_PROGRAM, lightingShader.ID, "PBR + PRT GI / Walls Program");
    PrtGlDebug::labelObject(GL_PROGRAM, CubeShader.ID, "PBR + PRT GI / Cubes Program");
    PrtGlDebug::labelObject(GL_PROGRAM, lightSourceShader.ID, "Light Sphere Visualization Program");
    PrtGlDebug::labelObject(GL_PROGRAM, probeShader.ID, "Probe Sphere Visualization Program");
    PrtGlDebug::labelObject(GL_PROGRAM, simpleDepthShader.ID, "Point Light Shadow Cubemap Program");
    PrtGlDebug::labelObject(GL_PROGRAM, ssaaResolveShader.ID, "SSAA Resolve + Tone Mapping Program");

    // configure depth map FBO
    // -----------------------
    unsigned int depthMapFBO;
    unsigned int depthCubemap;
    if (!generateDepthMap(depthMapFBO, depthCubemap, SHADOW_WIDTH, SHADOW_HEIGHT))
    {
        std::cerr << "Point-light shadow framebuffer incomplete.\n";
        glfwTerminate();
        return -1;
    }
    PrtGlDebug::labelObject(GL_FRAMEBUFFER, depthMapFBO, "Shadow Map FBO / Point Light");
    PrtGlDebug::labelObject(GL_TEXTURE, depthCubemap, "Shadow Depth Cubemap / Point Light");
    unsigned int sceneLinearFBO = 0;
    unsigned int sceneCombinedTexture = 0;
    unsigned int sceneIndirectTexture = 0;
    unsigned int sceneLinearDepth = 0;
    glGenFramebuffers(1, &sceneLinearFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, sceneLinearFBO);
    glGenTextures(1, &sceneCombinedTexture);
    glBindTexture(GL_TEXTURE_2D, sceneCombinedTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, SSAA_WIDTH, SSAA_HEIGHT, 0, GL_RGB, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneCombinedTexture, 0);
    glGenTextures(1, &sceneIndirectTexture);
    glBindTexture(GL_TEXTURE_2D, sceneIndirectTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, SSAA_WIDTH, SSAA_HEIGHT, 0, GL_RGB, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, sceneIndirectTexture, 0);
    glGenRenderbuffers(1, &sceneLinearDepth);
    glBindRenderbuffer(GL_RENDERBUFFER, sceneLinearDepth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, SSAA_WIDTH, SSAA_HEIGHT);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneLinearDepth);
    PrtGlDebug::labelObject(GL_FRAMEBUFFER, sceneLinearFBO, "Scene Linear HDR FBO / 2x2 SSAA");
    PrtGlDebug::labelObject(GL_TEXTURE, sceneCombinedTexture, "Scene Combined Linear HDR / 2x2 SSAA");
    PrtGlDebug::labelObject(GL_TEXTURE, sceneIndirectTexture, "Scene Indirect Linear HDR / 2x2 SSAA");
    PrtGlDebug::labelObject(GL_RENDERBUFFER, sceneLinearDepth, "Scene Camera Depth / 2x2 SSAA");
    const GLenum sceneDrawBuffers[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    glDrawBuffers(2, sceneDrawBuffers);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        std::cerr << "SSAA scene RGB32F framebuffer incomplete.\n";
        glfwTerminate();
        return -1;
    }

    unsigned int realtimeLinearFBO = 0;
    unsigned int realtimeLinearTexture = 0;
    unsigned int realtimeCombinedTexture = 0;
    glGenFramebuffers(1, &realtimeLinearFBO);
    glBindFramebuffer(GL_FRAMEBUFFER, realtimeLinearFBO);
    glGenTextures(1, &realtimeLinearTexture);
    glBindTexture(GL_TEXTURE_2D, realtimeLinearTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, SCR_WIDTH, SCR_HEIGHT, 0, GL_RGB, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, realtimeLinearTexture, 0);
    glGenTextures(1, &realtimeCombinedTexture);
    glBindTexture(GL_TEXTURE_2D, realtimeCombinedTexture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB32F, SCR_WIDTH, SCR_HEIGHT, 0, GL_RGB, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, realtimeCombinedTexture, 0);
    PrtGlDebug::labelObject(GL_FRAMEBUFFER, realtimeLinearFBO, "Realtime Export Linear Resolve FBO");
    PrtGlDebug::labelObject(GL_TEXTURE, realtimeLinearTexture, "Realtime Export Indirect Linear HDR");
    PrtGlDebug::labelObject(GL_TEXTURE, realtimeCombinedTexture, "Realtime Export Combined Linear HDR");
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        std::cerr << "Realtime capture: RGB32F framebuffer incomplete.\n";
        glfwTerminate();
        return -1;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);

    unsigned int ssaaResolveVAO = 0;
    glGenVertexArrays(1, &ssaaResolveVAO);
    PrtGlDebug::labelObject(GL_VERTEX_ARRAY, ssaaResolveVAO, "Fullscreen Triangle / SSAA Resolve");
    ssaaResolveShader.use();
    ssaaResolveShader.setInt("sourceImage", 13);
    const auto resolveSsaa = [&](unsigned int sourceTexture, unsigned int targetFramebuffer,
        bool applyDisplayTransform) -> bool {
        while (glGetError() != GL_NO_ERROR) {}
        glBindFramebuffer(GL_FRAMEBUFFER, targetFramebuffer);
        glViewport(0, 0, SCR_WIDTH, SCR_HEIGHT);
        glDisable(GL_DEPTH_TEST);
        ssaaResolveShader.use();
        ssaaResolveShader.setBool("applyDisplayTransform", applyDisplayTransform);
        glActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_2D, sourceTexture);
        glBindVertexArray(ssaaResolveVAO);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        glEnable(GL_DEPTH_TEST);
        return glGetError() == GL_NO_ERROR;
    };
    // set up vertex data (and buffer(s)) and configure vertex attributes
    // ------------------------------------------------------------------
    float wallVertices[] = {
        // positions          // normals           // texture coords
        -10.0f, -10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   0.0f, 0.0f,
         10.0f,  10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   1.0f, 1.0f,
         10.0f, -10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   1.0f, 0.0f,

         10.0f,  10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   1.0f, 1.0f,
        -10.0f, -10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   0.0f, 0.0f,
        -10.0f,  10.0f, -0.1f,  0.0f,  0.0f, -1.0f,   0.0f, 1.0f,

        -10.0f, -10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   0.0f, 0.0f,
         10.0f, -10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   1.0f, 0.0f,
         10.0f,  10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   1.0f, 1.0f,

         10.0f,  10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   1.0f, 1.0f,
        -10.0f,  10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   0.0f, 1.0f,
        -10.0f, -10.0f,  0.1f,  0.0f,  0.0f,  1.0f,   0.0f, 0.0f,

        -10.0f,  10.0f,  0.1f,  -1.0f,  0.0f,  0.0f,   1.0f, 0.0f,
        -10.0f,  10.0f, -0.1f,  -1.0f,  0.0f,  0.0f,   1.0f, 1.0f,
        -10.0f, -10.0f, -0.1f,  -1.0f,  0.0f,  0.0f,   0.0f, 1.0f,
        -10.0f, -10.0f, -0.1f,  -1.0f,  0.0f,  0.0f,   0.0f, 1.0f,
        -10.0f, -10.0f,  0.1f,  -1.0f,  0.0f,  0.0f,   0.0f, 0.0f,
        -10.0f,  10.0f,  0.1f,  -1.0f,  0.0f,  0.0f,   1.0f, 0.0f,

         10.0f,  10.0f,  0.1f,  1.0f,  0.0f,  0.0f,   1.0f, 0.0f,
         10.0f, -10.0f, -0.1f,  1.0f,  0.0f,  0.0f,   0.0f, 1.0f,
         10.0f,  10.0f, -0.1f,  1.0f,  0.0f,  0.0f,   1.0f, 1.0f,

         10.0f, -10.0f, -0.1f,  1.0f,  0.0f,  0.0f,   0.0f, 1.0f,
         10.0f,  10.0f,  0.1f,  1.0f,  0.0f,  0.0f,   1.0f, 0.0f,
         10.0f, -10.0f,  0.1f,  1.0f,  0.0f,  0.0f,   0.0f, 0.0f,

        -10.0f, -10.0f, -0.1f,  0.0f, -1.0f,  0.0f,   0.0f, 1.0f,
         10.0f, -10.0f, -0.1f,  0.0f, -1.0f,  0.0f,   1.0f, 1.0f,
         10.0f, -10.0f,  0.1f,  0.0f, -1.0f,  0.0f,   1.0f, 0.0f,
         10.0f, -10.0f,  0.1f,  0.0f, -1.0f,  0.0f,   1.0f, 0.0f,
        -10.0f, -10.0f,  0.1f,  0.0f, -1.0f,  0.0f,   0.0f, 0.0f,
        -10.0f, -10.0f, -0.1f,  0.0f, -1.0f,  0.0f,   0.0f, 1.0f,

        -10.0f,  10.0f, -0.1f,  0.0f, 1.0f,  0.0f,   0.0f, 1.0f,
         10.0f,  10.0f,  0.1f,  0.0f, 1.0f,  0.0f,   1.0f, 0.0f,
         10.0f,  10.0f, -0.1f,  0.0f, 1.0f,  0.0f,   1.0f, 1.0f,

         10.0f,  10.0f,  0.1f,  0.0f, 1.0f,  0.0f,   1.0f, 0.0f,
        -10.0f,  10.0f, -0.1f,  0.0f, 1.0f,  0.0f,   0.0f, 1.0f,
        -10.0f,  10.0f,  0.1f,  0.0f, 1.0f,  0.0f,   0.0f, 0.0f
    };
    glm::vec3 wall_material_objectColor[] = {
            //glm::vec3(1.0f,0.0f,0.0f)/PI,glm::vec3(1.0f,1.0f,1.0f)/PI,glm::vec3(0.0f,1.0f,0.0f)/PI,
            //glm::vec3(1.0f,1.0f,0.0f)/PI,glm::vec3(1.0f,1.0f,1.0f)/PI,glm::vec3(0.0f,1.0f,1.0f)/PI,

            PrtRenderContract::WallAlbedos[0], PrtRenderContract::WallAlbedos[1],
            PrtRenderContract::WallAlbedos[2], PrtRenderContract::WallAlbedos[3],
            PrtRenderContract::WallAlbedos[4], PrtRenderContract::WallAlbedos[5]
    };
    glm::vec3 wallPositions[] = {
        PrtRenderContract::WallPositions[0], PrtRenderContract::WallPositions[1],
        PrtRenderContract::WallPositions[2], PrtRenderContract::WallPositions[3],
        PrtRenderContract::WallPositions[4], PrtRenderContract::WallPositions[5]
    };
    float wallAngle[] = {
        0.0f,90.0f,0.0f,-90.0f,
        90.0f,-90.0f
    };
    glm::vec3 wallAxis[] = {
        glm::vec3(1.0f,  0.0f,  0.0f),
        glm::vec3(1.0f,  0.0f,  0.0f),
        glm::vec3(1.0f,  0.0f,  0.0f),
        glm::vec3(1.0f,  0.0f,  0.0f),
        glm::vec3(0.0f,  1.0f,  0.0f),
        glm::vec3(0.0f,  1.0f,  0.0f),
    };
    float cubeVertices[] = {
        // positions          // normals           // texture coords
        -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f,
         1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f,
         1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 0.0f,

         1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f,
        -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f,
        -1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 1.0f,

       -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f,
        1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 0.0f,
        1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f,

        1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f,
       -1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 1.0f,
       -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f,

       -1.0f,  1.0f,  1.0f,  -1.0f,  0.0f,  0.0f, 1.0f, 0.0f,
       -1.0f,  1.0f, -1.0f,  -1.0f,  0.0f,  0.0f, 1.0f, 1.0f,
       -1.0f, -1.0f, -1.0f,  -1.0f,  0.0f,  0.0f, 0.0f, 1.0f,
       -1.0f, -1.0f, -1.0f,  -1.0f,  0.0f,  0.0f, 0.0f, 1.0f,
       -1.0f, -1.0f,  1.0f,  -1.0f,  0.0f,  0.0f, 0.0f, 0.0f,
       -1.0f,  1.0f,  1.0f,  -1.0f,  0.0f,  0.0f, 1.0f, 0.0f,

        1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f,
        1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f,
        1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 1.0f,

        1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f,
        1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f,
        1.0f, -1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 0.0f,

        -1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f,
         1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 1.0f,
         1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f,
         1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f,
        -1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 0.0f,
        -1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f,

        -1.0f,  1.0f, -1.0f,  0.0f, 1.0f,  0.0f, 0.0f, 1.0f,
         1.0f,  1.0f,  1.0f,  0.0f, 1.0f,  0.0f, 1.0f, 0.0f,
         1.0f,  1.0f, -1.0f,  0.0f, 1.0f,  0.0f, 1.0f, 1.0f,

         1.0f,  1.0f,  1.0f,  0.0f, 1.0f,  0.0f, 1.0f, 0.0f,
        -1.0f,  1.0f, -1.0f,  0.0f, 1.0f,  0.0f, 0.0f, 1.0f,
        -1.0f,  1.0f,  1.0f,  0.0f, 1.0f,  0.0f, 0.0f, 0.0f
    };
    glm::vec3 cube_material_objectColor[] = {
            PrtRenderContract::CubeAlbedo, PrtRenderContract::CubeAlbedo,
            PrtRenderContract::CubeAlbedo, PrtRenderContract::CubeAlbedo,
            PrtRenderContract::CubeAlbedo, PrtRenderContract::CubeAlbedo
    };
    // world space positions of our cubes 
    glm::vec3 cubePositions[] = {
        PrtRenderContract::CubePositions[0], PrtRenderContract::CubePositions[1],
        PrtRenderContract::CubePositions[2], PrtRenderContract::CubePositions[3],
        PrtRenderContract::CubePositions[4], PrtRenderContract::CubePositions[5]
    };
    int wall_num = 6;
    int cube_num = 6;

    std::vector<TrianglePlane> trianglePlanes =
        GetTrianglePlanes(wall_num,wallVertices,wall_material_objectColor, wallPositions,wallAngle, wallAxis, 
            cube_num, cubeVertices, cube_material_objectColor, cubePositions,generalMaterial);

    std::vector<glm::vec3> probePositions;
    int width=0, height=0, depth=0;
    for (float z = -9.5f; z <= 9.5f+0.1f; z=z+(9.5f+9.5f)/6.0f)
    {
        for (float y = 0.5f; y <= 9.5f+0.1f; y=y+(9.5f-0.5f)/3.0f) 
        {
            for (float x = -9.5f; x <= 9.5f+0.1f; x=x+(9.5f+9.5f)/6.0f)
            {
                probePositions.push_back(glm::vec3(x,y,z));
                width++; 
            }
            height++; 
        }
        depth++;
    }
    width /= height;
    height /= depth;
    
    std::vector<Probe> probes = GenerateProbes(probePositions, trianglePlanes, light);
    improve_probesInCubes(probes, cube_num, cubePositions, trianglePlanes, wall_num, light);

    const glm::vec3 probeGridMin = probePositions.front();
    const glm::vec3 probeGridMax = probePositions.back();
    const glm::vec3 probeGridSize(width, height, depth);
    const glm::vec3 probeGridSpacing = (probeGridMax - probeGridMin) / (probeGridSize - glm::vec3(1.0f));

    std::vector<glm::vec3*> all_coeffs; 
    for (auto& probe : probes)
    {
        glm::vec3* coeffs = ProjectIrradianceFunctionSH(probe, bands);
        all_coeffs.push_back(coeffs);
    }

    unsigned int coefficientMaps[3][4] = {};
    unsigned int probeValidityTexture = generateProbeValidityTexture(probes, width, height, depth);
    PrtGlDebug::labelObject(GL_TEXTURE, probeValidityTexture, "Probe Grid Validity");

    unsigned int VAOs[2], VBOs[2];
    glGenVertexArrays(2, VAOs);
    glGenBuffers(2, VBOs);
    PrtGlDebug::labelObject(GL_VERTEX_ARRAY, VAOs[0], "Walls Geometry VAO");
    PrtGlDebug::labelObject(GL_VERTEX_ARRAY, VAOs[1], "Cubes Geometry VAO");
    PrtGlDebug::labelObject(GL_BUFFER, VBOs[0], "Walls Geometry VBO");
    PrtGlDebug::labelObject(GL_BUFFER, VBOs[1], "Cubes Geometry VBO");
    // first wall's triangle setup
    // -------------------
    glBindVertexArray(VAOs[0]);
    glBindBuffer(GL_ARRAY_BUFFER, VBOs[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof(wallVertices), wallVertices, GL_STATIC_DRAW);
    // position attribute
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    // normal attribute
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    // texture coord attribute
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    // second cube's triangle setup
    // -------------------
    glBindVertexArray(VAOs[1]);
    glBindBuffer(GL_ARRAY_BUFFER, VBOs[1]);
    glBufferData(GL_ARRAY_BUFFER, sizeof(cubeVertices), cubeVertices, GL_STATIC_DRAW);
    // position attribute
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    // normal attribute
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    // texture coord attribute
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(2);

    // third, configure the light's VAO (VBO stays the same; the vertices are the same for the light object which is also a 3D cube)
    unsigned int lightCubeVAO;
    glGenVertexArrays(1, &lightCubeVAO);
    PrtGlDebug::labelObject(GL_VERTEX_ARRAY, lightCubeVAO, "Light Visualization VAO");
    glBindVertexArray(lightCubeVAO);

    glBindBuffer(GL_ARRAY_BUFFER, VBOs[1]);
    // note that we update the lamp's position attribute's stride to reflect the updated buffer data
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    refreshCoefficientTextures(all_coeffs, bands * bands, width, height, depth, coefficientMaps);

    glActiveTexture(GL_TEXTURE12);
    glBindTexture(GL_TEXTURE_CUBE_MAP, depthCubemap);
    glActiveTexture(GL_TEXTURE13);
    glBindTexture(GL_TEXTURE_3D, probeValidityTexture);
    lightingShader.use();
    setRendererUniforms(lightingShader);
    //-------------------------------------------
    for (int i = 0; i < 4; i++)
    {
        lightingShader.setInt("coeff3DMapr[" + std::to_string(i) + "]", i);
        lightingShader.setInt("coeff3DMapg[" + std::to_string(i) + "]", i + 4);
        lightingShader.setInt("coeff3DMapb[" + std::to_string(i) + "]", i + 8);
    }
    lightingShader.setInt("depthMap", 12);
    lightingShader.setInt("probeValidityMap", 13);
    lightingShader.setInt("bands", bands);
    lightingShader.setVec3("probeGridMin", probeGridMin);
    lightingShader.setVec3("probeGridMax", probeGridMax);
    lightingShader.setVec3("probeGridSize", probeGridSize);
    lightingShader.setVec3("probeGridSpacing", probeGridSpacing);
    //-------------------------------------------
    CubeShader.use();
    setRendererUniforms(CubeShader);
    //-------------------------------------------
    for (int i = 0; i < 4; i++)
    {
        CubeShader.setInt("coeff3DMapr[" + std::to_string(i) + "]", i);
        CubeShader.setInt("coeff3DMapg[" + std::to_string(i) + "]", i + 4);
        CubeShader.setInt("coeff3DMapb[" + std::to_string(i) + "]", i + 8);
    }
    
    CubeShader.setInt("depthMap", 12);
    CubeShader.setInt("probeValidityMap", 13);
    CubeShader.setInt("bands", bands);
    CubeShader.setVec3("probeGridMin", probeGridMin);
    CubeShader.setVec3("probeGridMax", probeGridMax);
    CubeShader.setVec3("probeGridSize", probeGridSize);
    CubeShader.setVec3("probeGridSpacing", probeGridSpacing);
    //-------------------------------------------
    //CubeShader.setVec3fv("coeffs", bands* bands, all_coeffs[3]);
    //CubeShader.setVec3("probePos", probes[3].position);

    // render loop 
    // -----------  
    float lightPosBias = PI;
    bool lastUseShadow = useShadow;
    bool probe_lastUseShadow = probe_useShadow;
    int lastbands = bands;

    lastFrame = static_cast<float>(glfwGetTime());
    PrtTiming::FrameLimiter frameLimiter(MAX_FRAME_RATE);
    PrtTiming::FrameStatistics frameStatistics(PERFORMANCE_REPORT_FRAMES);

    int probe_compute_offset = 0;
    std::vector<glm::vec3*> partial_coeffs;
    while (!glfwWindowShouldClose(window))
    {
        const PrtTiming::FrameLimiter::Clock::time_point frameStart =
            PrtTiming::FrameLimiter::Clock::now();
        // per-frame time logic
        // --------------------
        float currentFrame = glfwGetTime();
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;
        if (captureRealtimeOnce && ++captureRealtimeOnceFrames > AUTOMATION_CAPTURE_TIMEOUT_FRAMES)
        {
            std::cerr << "Realtime frame capture timed out before renderer state became stable.\n";
            captureRealtimeOnceFailed = true;
            break;
        }
        if (captureRealtimeOnce && !captureRealtimeOnceRequested && captureRealtimeOnceFrames >= 3)
        {
            realtimeFrameCaptureRequested = true;
            captureRealtimeOnceRequested = true;
        }
        // Automation 不读取 keyboard/mouse state；所有 frame state 只来自已验证的 environment input。
        if (!captureRealtimeOnce)
            processInput(window);

        // render
        // ------
        glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT); 

        // be sure to activate shader when setting uniforms/drawing objects
        if(probe_compute_offset==0)
        actionKeyPressed(lightPos,light);
        
        //shadow----------------------------------------------------------------------------------------------------------------------------
        // 0. create depth cubemap transformation matrices
        // -----------------------------------------------
        const glm::vec3 sceneMinimum(-10.1f, -0.1f, -10.1f);
        const glm::vec3 sceneMaximum(10.1f, 10.1f, 10.1f);
        float far_plane = 0.0f;
        for (int corner = 0; corner < 8; ++corner)
        {
            const glm::vec3 sceneCorner(
                (corner & 1) != 0 ? sceneMaximum.x : sceneMinimum.x,
                (corner & 2) != 0 ? sceneMaximum.y : sceneMinimum.y,
                (corner & 4) != 0 ? sceneMaximum.z : sceneMinimum.z);
            far_plane = std::max(far_plane, glm::length(sceneCorner - lightPos));
        }
        far_plane += 0.1f;
        // Cubemap projection near plane 只排除 point-light singularity；实际 comparison
        // 使用 fragment shader 写入的 linear radial depth。
        const float near_plane = std::max(0.01f, far_plane / 4096.0f);
        glm::mat4 shadowProj = glm::perspective(glm::radians(90.0f), (float)SHADOW_WIDTH / (float)SHADOW_HEIGHT, near_plane, far_plane);
        std::vector<glm::mat4> shadowTransforms;
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)));
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f)));
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)));
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(0.0f, -1.0f, 0.0f), glm::vec3(0.0f, 0.0f, -1.0f)));
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, -1.0f, 0.0f)));
        shadowTransforms.push_back(shadowProj * glm::lookAt(lightPos, lightPos + glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, -1.0f, 0.0f)));

        // 1. render scene to depth cubemap
        // --------------------------------
        if (captureRealtimeOnce)
            while (glGetError() != GL_NO_ERROR) {}
        PrtGlDebug::pushGroup("Shadow Map / Point Light Depth Cubemap (Not Pre-Z)");
        glViewport(0, 0, SHADOW_WIDTH, SHADOW_HEIGHT);
        glBindFramebuffer(GL_FRAMEBUFFER, depthMapFBO);
        glClear(GL_DEPTH_BUFFER_BIT);
        simpleDepthShader.use();
        for (unsigned int i = 0; i < 6; ++i)
            simpleDepthShader.setMat4("shadowMatrices[" + std::to_string(i) + "]", shadowTransforms[i]);
        simpleDepthShader.setFloat("far_plane", far_plane);
        simpleDepthShader.setVec3("lightPos", lightPos);
        // renderScene(simpleDepthShader)----------------------
        // render walls
        glBindVertexArray(VAOs[0]);
        for (unsigned int i = 0; i < wall_num; i++) 
        {
            // calculate the model matrix for each object and pass it to shader before drawing
            glm::mat4 model = glm::mat4(1.0f); // make sure to initialize matrix to identity matrix first
            model = glm::translate(model, wallPositions[i]);
            model = glm::rotate(model, glm::radians(wallAngle[i]), wallAxis[i]);
            simpleDepthShader.setMat4("model", model);
            glDrawArrays(GL_TRIANGLES, 0, 36); 
        }
        // render cubes
        glBindVertexArray(VAOs[1]);
        for (unsigned int i = 0; i < cube_num; i++)
        {
            glm::mat4 model = glm::mat4(1.0f);
            model = glm::translate(model, cubePositions[i]);
            simpleDepthShader.setMat4("model", model);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        // end renderScene(simpleDepthShader)----------------------
        PrtGlDebug::popGroup();
        if (captureRealtimeOnce && glGetError() != GL_NO_ERROR)
        {
            std::cerr << "Point-light shadow render pass failed.\n";
            captureRealtimeOnceFailed = true;
            break;
        }

        if (captureRealtimeOnce)
            while (glGetError() != GL_NO_ERROR) {}
        PrtGlDebug::pushGroup("Scene Shading / PBR + PRT GI / 2x2 SSAA Linear HDR");
        glBindFramebuffer(GL_FRAMEBUFFER, sceneLinearFBO);
         
        // 2. 以固定 2x resolution raster grid 输出 linear HDR；每个目标 pixel 对应四个
        // deterministic subpixel centers，稍后统一 resolve。
        glViewport(0, 0, SSAA_WIDTH, SSAA_HEIGHT);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        lightingShader.use();
        setRendererUniforms(lightingShader);
        lightingShader.setVec3("light.position", light.position);
        lightingShader.setVec3("viewPos", camera.Position);
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom),
            (float)SCR_WIDTH / (float)SCR_HEIGHT,
            PrtRenderContract::NearPlane, PrtRenderContract::FarPlane);
        glm::mat4 view = camera.GetViewMatrix();
        lightingShader.setMat4("projection", projection);
        lightingShader.setMat4("view", view);
        lightingShader.setInt("useShadow", useShadow); // enable/disable shadows by pressing 'SPACE'
        lightingShader.setFloat("far_plane", far_plane);
        lightingShader.setBool("show_directLight", show_directLight);
        lightingShader.setBool("show_indirectLight", show_indirectLight);

        // render walls
        glBindVertexArray(VAOs[0]);
        for (unsigned int i = 0; i < wall_num; i++)
        {
            // calculate the model matrix for each object and pass it to shader before drawing
            glm::mat4 model = glm::mat4(1.0f); // make sure to initialize matrix to identity matrix first
            model = glm::translate(model, wallPositions[i]);

            model = glm::rotate(model, glm::radians(wallAngle[i]), wallAxis[i]);
            lightingShader.setMat4("model", model);
            lightingShader.setVec3("material.albedo", wall_material_objectColor[i]);
            //lightingShader.setVec3("light.diffuse", light.diffuse);
            //lightingShader.setVec3("light.specular", light.specular);

            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        //----------------------------------------------------------------------------------------
        if (bands != lastbands)
        {
            // band 改变时旧 partial generation 的数组长度与新 band 不一致，必须整体丢弃。
            releaseCoefficientArrays(partial_coeffs);
            probe_compute_offset = 0;
            lightingShader.use();
            lightingShader.setInt("bands", bands);
            CubeShader.use();
            CubeShader.setInt("bands", bands);
            releaseCoefficientArrays(all_coeffs);
            for (auto& probe : probes)
            {
                for (int i = 0; i < probe.surfels.size(); i++)
                {
                    probe.surfels[i].SetColor(light, trianglePlanes);
                }
                glm::vec3* coeffs = ProjectIrradianceFunctionSH(probe, bands);
                //glm::vec3* coeffs = ProjectRadianceFunctionSH(probe, bands);
                all_coeffs.push_back(coeffs);
            }
            refreshCoefficientTextures(all_coeffs, bands * bands, width, height, depth, coefficientMaps);
        }
        else if (probe_compute_offset != 0||dynamic/*|| (useShadow != lastUseShadow)*/||(probe_useShadow != probe_lastUseShadow)||
            rightKeyPressed || leftKeyPressed || forwardKeyPressed || backKeyPressed
            || intensityIncreaseKeyPressed || intensityDecreaseKeyPressed)
        {
            // shadow policy 改变后，不能把改变前后的 Probe coefficients 拼成同一个 generation。
            if (probe_compute_offset != 0 && probe_useShadow != probe_lastUseShadow)
            {
                releaseCoefficientArrays(partial_coeffs);
                probe_compute_offset = 0;
            }
            int step_length = 100;
            //all_coeffs.clear();
            for (int count=0; (count<step_length)&&(probe_compute_offset<probes.size()); count++, probe_compute_offset++)
            {
                for (int i = 0; i < probes[probe_compute_offset].surfels.size(); i++)
                {
                    probes[probe_compute_offset].surfels[i].SetColor(light, trianglePlanes);
                }
                glm::vec3* coeffs = ProjectIrradianceFunctionSH(probes[probe_compute_offset], bands);
                //glm::vec3* coeffs = ProjectRadianceFunctionSH(probes[probe_compute_offset], bands);
                //all_coeffs.push_back(coeffs);
                partial_coeffs.push_back(coeffs);
            }
            if (probe_compute_offset == probes.size())
            {
                releaseCoefficientArrays(all_coeffs);
                all_coeffs.swap(partial_coeffs);
                probe_compute_offset = 0;
                refreshCoefficientTextures(all_coeffs, bands * bands, width, height, depth, coefficientMaps);
            }
        }
        //////////////////////////////////////////////////////////////////////////////////////////////
        CubeShader.use();
        setRendererUniforms(CubeShader);
        CubeShader.setVec3("light.position", light.position);
        CubeShader.setVec3("viewPos", camera.Position);

        CubeShader.setMat4("projection", projection);
        CubeShader.setMat4("view", view);
        CubeShader.setInt("useShadow", useShadow); // enable/disable shadows by pressing 'SPACE'
        CubeShader.setFloat("far_plane", far_plane);
        CubeShader.setBool("show_directLight", show_directLight);
        CubeShader.setBool("show_indirectLight", show_indirectLight);

        // render cubes
        glBindVertexArray(VAOs[1]);
        for (unsigned int i = 0; i < cube_num; i++)
        {
            glm::mat4 model = glm::mat4(1.0f);
            model = glm::translate(model, cubePositions[i]);
            CubeShader.setMat4("model", model);
            CubeShader.setVec3("material.albedo", cube_material_objectColor[i]);
            //CubeShader.setVec3("light.diffuse", light.diffuse);
            //CubeShader.setVec3("light.specular", light.specular);
            glDrawArrays(GL_TRIANGLES, 0, 36);
        }
        PrtGlDebug::popGroup();
        if (captureRealtimeOnce && glGetError() != GL_NO_ERROR)
        {
            std::cerr << "Realtime scene shading pass failed.\n";
            captureRealtimeOnceFailed = true;
            break;
        }

        const bool captureFrameStable = probe_compute_offset == 0 && !dynamic
            && !rightKeyPressed && !leftKeyPressed && !forwardKeyPressed && !backKeyPressed
            && !intensityIncreaseKeyPressed && !intensityDecreaseKeyPressed
            && bands == lastbands && probe_useShadow == probe_lastUseShadow;
        if (testCaseCaptureRequested && captureFrameStable)
        {
            captureTestCaseState();
            testCaseCaptureRequested = false;
        }
        if (realtimeFrameCaptureRequested && captureFrameStable)
        {
            PrtGlDebug::pushGroup("Realtime Frame Export / Resolve + GPU Readback");
            glDisable(GL_DITHER);
            glBindFramebuffer(GL_FRAMEBUFFER, realtimeLinearFBO);
            glDrawBuffer(GL_COLOR_ATTACHMENT1);
            const bool combinedResolveSucceeded =
                resolveSsaa(sceneCombinedTexture, realtimeLinearFBO, false);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            const bool indirectResolveSucceeded =
                resolveSsaa(sceneIndirectTexture, realtimeLinearFBO, false);
            const std::size_t resolvedValueCount = static_cast<std::size_t>(SCR_WIDTH) * SCR_HEIGHT * 3u;
            realtimeCombinedLinear.resize(resolvedValueCount);
            realtimeIndirectLinear.resize(resolvedValueCount);
            GLenum combinedReadError = GL_NO_ERROR;
            GLenum indirectReadError = GL_NO_ERROR;
            if (combinedResolveSucceeded && indirectResolveSucceeded)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, realtimeLinearFBO);
                glPixelStorei(GL_PACK_ALIGNMENT, 1);
                while (glGetError() != GL_NO_ERROR) {}
                glReadBuffer(GL_COLOR_ATTACHMENT1);
                glReadPixels(0, 0, SCR_WIDTH, SCR_HEIGHT, GL_RGB, GL_FLOAT, &realtimeCombinedLinear[0]);
                combinedReadError = glGetError();
                glReadBuffer(GL_COLOR_ATTACHMENT0);
                glReadPixels(0, 0, SCR_WIDTH, SCR_HEIGHT, GL_RGB, GL_FLOAT, &realtimeIndirectLinear[0]);
                indirectReadError = glGetError();
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glEnable(GL_DITHER);
            if (!combinedResolveSucceeded || !indirectResolveSucceeded)
            {
                std::cerr << "Realtime frame SSAA resolve failed.\n";
                captureRealtimeOnceFailed = true;
            }
            else if (combinedReadError != GL_NO_ERROR || indirectReadError != GL_NO_ERROR)
            {
                std::cerr << "Realtime frame GPU readback failed.\n";
                captureRealtimeOnceFailed = true;
            }
            else if (!captureRealtimeFrame())
            {
                std::cerr << "Realtime frame capture failed.\n";
                captureRealtimeOnceFailed = true;
            }
            realtimeFrameCaptureRequested = false;
            PrtGlDebug::popGroup();
        }

        // Visualization overlay 在 automation frame export 之后绘制。
        PrtGlDebug::pushGroup("Visualization Overlay / Light Sphere + Optional Probe Spheres");
        glBindFramebuffer(GL_FRAMEBUFFER, sceneLinearFBO);
        glViewport(0, 0, SSAA_WIDTH, SSAA_HEIGHT);
        lightSourceShader.use();
        lightSourceShader.setMat4("projection", projection); 
        lightSourceShader.setMat4("view", view);
        glm::mat4 model = glm::mat4(1.0f);
        model = glm::translate(model, light.position);
        model = glm::scale(model, glm::vec3(0.1f)); // a smaller Sphere
        lightSourceShader.setMat4("model", model);
        lightSourceShader.setVec3("lightColor", rendererMode == RendererMode::PBR ? light.color : light.diffuse);
        renderSphere();
        if(showProbe)
            drawProbes(probeShader, probes, all_coeffs);
        PrtGlDebug::popGroup();

        PrtGlDebug::pushGroup("Present / Deterministic 2x2 SSAA Resolve + Tone Mapping");
        if (!resolveSsaa(sceneCombinedTexture, 0, true))
        {
            std::cerr << "Realtime present SSAA resolve failed.\n";
            if (captureRealtimeOnce)
                captureRealtimeOnceFailed = true;
        }
        PrtGlDebug::popGroup();
        //glBindVertexArray(lightCubeVAO);
        //glDrawArrays(GL_TRIANGLES, 0, 36);
        //drawProbes(lightCubeShader, lightCubeVAO, probes);

        lastUseShadow = useShadow;
        probe_lastUseShadow = probe_useShadow;
        lastbands = bands;

        // glfw: swap buffers and poll IO events (keys pressed/released, mouse moved etc.)
        // -------------------------------------------------------------------------------
        glfwSwapBuffers(window);
        renderDocCapture.pollCompletedCaptures();
        glfwPollEvents();
        if (captureRealtimeOnceRequested && !realtimeFrameCaptureRequested)
            glfwSetWindowShouldClose(window, true);

        // 以完整 frame（render + present + event polling）的起点为 deadline 基准。
        // 高精度 waitable timer 避免 Windows 默认 Sleep granularity 将 70 FPS 错限到更低。
        if (!glfwWindowShouldClose(window))
            frameLimiter.waitUntilFrameDeadline(frameStart);

        const double frameElapsedSeconds = std::chrono::duration<double>(
            PrtTiming::FrameLimiter::Clock::now() - frameStart).count();
        PrtTiming::FrameReport report;
        if (frameStatistics.addFrame(frameElapsedSeconds, report))
        {
            std::ostringstream output;
            output << std::fixed << std::setprecision(2)
                   << "Performance: FPS=" << report.framesPerSecond
                   << " | avg frame=" << report.averageFrameMilliseconds << " ms"
                   << " | " << report.sampleCount << " frames="
                   << report.elapsedSeconds << " s"
                   << " | cap=" << MAX_FRAME_RATE << " FPS";
            std::cout << output.str() << '\n';
        }
        
    }

    // optional: de-allocate all resources once they've outlived their purpose:
    // ------------------------------------------------------------------------
    glDeleteVertexArrays(2, VAOs);
    glDeleteVertexArrays(1, &lightCubeVAO);
    glDeleteVertexArrays(1, &ssaaResolveVAO);
    glDeleteBuffers(2, VBOs);
    glDeleteTextures(1, &depthCubemap);
    glDeleteFramebuffers(1, &depthMapFBO);
    glDeleteRenderbuffers(1, &sceneLinearDepth);
    glDeleteTextures(1, &sceneCombinedTexture);
    glDeleteTextures(1, &sceneIndirectTexture);
    glDeleteFramebuffers(1, &sceneLinearFBO);
    glDeleteTextures(1, &realtimeLinearTexture);
    glDeleteTextures(1, &realtimeCombinedTexture);
    glDeleteFramebuffers(1, &realtimeLinearFBO);
    glDeleteTextures(1, &probeValidityTexture);
    releaseCoefficientTextures(coefficientMaps);
    releaseCoefficientArrays(partial_coeffs);
    releaseCoefficientArrays(all_coeffs);

    // glfw: terminate, clearing all previously allocated GLFW resources.
    // ------------------------------------------------------------------
    glfwTerminate();
    return captureRealtimeOnceFailed ? EXIT_FAILURE : EXIT_SUCCESS;
}

bool configureVisualTestMode(GLFWwindow* window, bool strictAutomationContract)
{
    const char* enabled = std::getenv("PRT_VISUAL_TEST");
    if (strictAutomationContract && (enabled == nullptr || std::string(enabled) != "1"))
    {
        std::cerr << "PRT_REALTIME_CAPTURE_ONCE requires PRT_VISUAL_TEST=1.\n";
        return false;
    }
    if (enabled == nullptr || std::string(enabled) != "1")
        return true;

    if (strictAutomationContract)
    {
        const char* requiredVariables[] = {
            "PRT_RENDERER", "PRT_TEST_MODE", "PRT_DYNAMIC", "PRT_DIRECT_SHADOW",
            "PRT_PROBE_SHADOW", "PRT_BANDS", "PRT_TEST_CAMERA_POSITION",
            "PRT_TEST_CAMERA_YAW", "PRT_TEST_CAMERA_PITCH", "PRT_TEST_CAMERA_FOV",
            "PRT_TEST_LIGHT_POSITION", "PRT_TEST_LIGHT_INTENSITY",
            "PRT_TEST_MATERIAL_METALLIC", "PRT_TEST_MATERIAL_ROUGHNESS",
            "PRT_TEST_MATERIAL_IOR", "PRT_TEST_MATERIAL_AO",
            "PRT_REALTIME_OUTPUT_ROOT", "PRT_REALTIME_CASE_ID"
        };
        for (std::size_t index = 0; index < sizeof(requiredVariables) / sizeof(requiredVariables[0]); ++index)
        {
            const char* value = std::getenv(requiredVariables[index]);
            if (value == nullptr || value[0] == '\0')
            {
                std::cerr << "Missing automation contract variable: " << requiredVariables[index] << "\n";
                return false;
            }
        }
    }

    // 自动视觉测试使用固定 camera，避免鼠标位置导致截图不可重复。
    const char* replayCameraPosition = std::getenv("PRT_TEST_CAMERA_POSITION");
    const char* replayCameraYaw = std::getenv("PRT_TEST_CAMERA_YAW");
    const char* replayCameraPitch = std::getenv("PRT_TEST_CAMERA_PITCH");
    const char* replayCameraFov = std::getenv("PRT_TEST_CAMERA_FOV");
    const char* cameraValue = std::getenv("PRT_TEST_CAMERA");
    const bool cubeTopCamera = cameraValue != nullptr && std::string(cameraValue) == "cube-top";
    if (replayCameraPosition != nullptr && replayCameraYaw != nullptr
        && replayCameraPitch != nullptr && replayCameraFov != nullptr)
    {
        glm::vec3 position;
        char separatorA = 0, separatorB = 0;
        std::istringstream positionStream(replayCameraPosition);
        positionStream >> position.x >> separatorA >> position.y >> separatorB >> position.z;
        std::istringstream yawStream(replayCameraYaw);
        std::istringstream pitchStream(replayCameraPitch);
        std::istringstream fovStream(replayCameraFov);
        float yaw = 0.0f, pitch = 0.0f, fov = 45.0f;
        yawStream >> yaw;
        pitchStream >> pitch;
        fovStream >> fov;
        if (!positionStream || !positionStream.eof() || separatorA != ',' || separatorB != ','
            || !yawStream || !yawStream.eof() || !pitchStream || !pitchStream.eof()
            || !fovStream || !fovStream.eof())
        {
            std::cerr << "PRT replay camera state 无效。\n";
            glfwSetWindowShouldClose(window, true);
            return false;
        }
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
            || !std::isfinite(yaw) || !std::isfinite(pitch) || !std::isfinite(fov)
            || pitch <= -90.0f || pitch >= 90.0f || fov <= 0.0f || fov >= 180.0f)
        {
            std::cerr << "PRT replay camera state 超出有效范围。\n";
            return false;
        }
        camera = Camera(position, glm::vec3(0.0f, 1.0f, 0.0f), yaw, pitch);
        camera.Zoom = fov;
    }
    else if (cubeTopCamera)
    {
        camera = Camera(glm::vec3(4.0f, 4.0f, -3.0f), glm::vec3(0.0f, 1.0f, 0.0f), 45.0f, -25.0f);
        camera.Zoom = 60.0f;
    }
    else
    {
        camera = Camera(glm::vec3(0.0f, 4.5f, 8.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, -12.0f);
        camera.Zoom = 65.0f;
    }

    const char* replayLightPosition = std::getenv("PRT_TEST_LIGHT_POSITION");
    const char* replayLightIntensity = std::getenv("PRT_TEST_LIGHT_INTENSITY");
    if (replayLightPosition != nullptr && replayLightIntensity != nullptr)
    {
        glm::vec3 position, intensity;
        char pSeparatorA = 0, pSeparatorB = 0, iSeparatorA = 0, iSeparatorB = 0;
        std::istringstream positionStream(replayLightPosition);
        std::istringstream intensityStream(replayLightIntensity);
        positionStream >> position.x >> pSeparatorA >> position.y >> pSeparatorB >> position.z;
        intensityStream >> intensity.x >> iSeparatorA >> intensity.y >> iSeparatorB >> intensity.z;
        if (!positionStream || !positionStream.eof() || pSeparatorA != ',' || pSeparatorB != ','
            || !intensityStream || !intensityStream.eof() || iSeparatorA != ',' || iSeparatorB != ',')
        {
            std::cerr << "PRT replay light state 无效。\n";
            glfwSetWindowShouldClose(window, true);
            return false;
        }
        if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
            || !std::isfinite(intensity.x) || !std::isfinite(intensity.y) || !std::isfinite(intensity.z))
        {
            std::cerr << "PRT replay light state 超出有效范围。\n";
            return false;
        }
        lightPos = position;
        light.position = position;
        light.color = intensity;
    }

    const char* replayMetallic = std::getenv("PRT_TEST_MATERIAL_METALLIC");
    const char* replayRoughness = std::getenv("PRT_TEST_MATERIAL_ROUGHNESS");
    const char* replayIor = std::getenv("PRT_TEST_MATERIAL_IOR");
    const char* replayAo = std::getenv("PRT_TEST_MATERIAL_AO");
    if (replayMetallic != nullptr && replayRoughness != nullptr
        && replayIor != nullptr && replayAo != nullptr)
    {
        std::istringstream metallicStream(replayMetallic);
        std::istringstream roughnessStream(replayRoughness);
        std::istringstream iorStream(replayIor);
        std::istringstream aoStream(replayAo);
        metallicStream >> generalMaterial.metallic;
        roughnessStream >> generalMaterial.roughness;
        iorStream >> generalMaterial.ior;
        aoStream >> generalMaterial.ao;
        if (!metallicStream || !metallicStream.eof() || !roughnessStream || !roughnessStream.eof()
            || !iorStream || !iorStream.eof() || !aoStream || !aoStream.eof())
        {
            std::cerr << "PRT replay material state 无效。\n";
            glfwSetWindowShouldClose(window, true);
            return false;
        }
        if (!std::isfinite(generalMaterial.metallic) || !std::isfinite(generalMaterial.roughness)
            || !std::isfinite(generalMaterial.ior) || !std::isfinite(generalMaterial.ao))
        {
            std::cerr << "PRT replay material state 超出有效范围。\n";
            return false;
        }
    }
    glfwSetCursorPosCallback(window, no_mouse_callback);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    const char* modeValue = std::getenv("PRT_TEST_MODE");
    const std::string mode = modeValue == nullptr ? "combined" : std::string(modeValue);
    if (mode != "combined" && mode != "direct" && mode != "indirect" && mode != "probes")
    {
        std::cerr << "PRT_TEST_MODE 无效。\n";
        return false;
    }
    show_directLight = mode != "indirect";
    show_indirectLight = mode != "direct";
    showProbe = mode == "probes";

    const char* bandsValue = std::getenv("PRT_BANDS");
    if (bandsValue != nullptr)
    {
        const std::string value(bandsValue);
        if (value == "2") bands = 2;
        else if (value == "3") bands = 3;
        else if (value == "4") bands = 4;
        else
        {
            std::cerr << "PRT_BANDS 无效。\n";
            return false;
        }
    }

    const char* dynamicValue = std::getenv("PRT_DYNAMIC");
    if (dynamicValue != nullptr && std::string(dynamicValue) != "0" && std::string(dynamicValue) != "1")
    {
        std::cerr << "PRT_DYNAMIC 无效。\n";
        return false;
    }
    dynamic = dynamicValue != nullptr && std::string(dynamicValue) == "1";

    const char* directShadowValue = std::getenv("PRT_DIRECT_SHADOW");
    if (directShadowValue != nullptr)
    {
        const std::string value(directShadowValue);
        if (value != "0" && value != "1")
        {
            std::cerr << "PRT_DIRECT_SHADOW 无效。\n";
            return false;
        }
        useShadow = value == "1";
    }

    const char* probeShadowValue = std::getenv("PRT_PROBE_SHADOW");
    if (probeShadowValue != nullptr)
    {
        const std::string value(probeShadowValue);
        if (value != "0" && value != "1")
        {
            std::cerr << "PRT_PROBE_SHADOW 无效。\n";
            return false;
        }
        probe_useShadow = value == "1";
    }

    if (strictAutomationContract)
    {
        const bool rendererIsPbr = rendererMode == RendererMode::PBR;
        const bool cameraMatches = std::fabs(camera.Zoom - PrtRenderContract::VerticalFovDegrees) <= 1.0e-6f;
        const bool lightMatches = light.color.x >= PrtRenderContract::MinimumLightIntensity
            && light.color.y >= PrtRenderContract::MinimumLightIntensity
            && light.color.z >= PrtRenderContract::MinimumLightIntensity
            && light.color.x <= PrtRenderContract::MaximumLightIntensity
            && light.color.y <= PrtRenderContract::MaximumLightIntensity
            && light.color.z <= PrtRenderContract::MaximumLightIntensity;
        const bool materialMatches = std::fabs(generalMaterial.metallic - PrtRenderContract::MaterialMetallic) <= 1.0e-6f
            && std::fabs(generalMaterial.roughness - PrtRenderContract::MaterialRoughness) <= 1.0e-6f
            && std::fabs(generalMaterial.ior - PrtRenderContract::MaterialIor) <= 1.0e-6f
            && std::fabs(generalMaterial.ao - PrtRenderContract::MaterialAo) <= 1.0e-6f;
        const bool lightingMatches = mode == "combined" && !dynamic && useShadow
            && probe_useShadow && bands == 3;
        if (!rendererIsPbr || !cameraMatches || !lightMatches || !materialMatches || !lightingMatches)
        {
            std::cerr << "Automation input does not match realtime-render-contract.json.\n";
            return false;
        }
    }
    return true;
}

const char* rendererName(RendererMode mode)
{
    return mode == RendererMode::Phong ? "Phong" : "PBR";
}

bool configureRenderer(int argc, char* argv[])
{
    std::string requested = "pbr";
    if (const char* environmentValue = std::getenv("PRT_RENDERER"))
        requested = environmentValue;

    for (int i = 1; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument == "--renderer" && i + 1 < argc)
            requested = argv[++i];
        else if (argument.find("--renderer=") == 0)
            requested = argument.substr(std::string("--renderer=").size());
    }

    std::transform(requested.begin(), requested.end(), requested.begin(),
        [](unsigned char value) { return static_cast<char>(std::tolower(value)); });

    if (requested == "pbr")
    {
        rendererMode = RendererMode::PBR;
        light = Light(lightPos, glm::vec3(150.0f));
    }
    else if (requested == "phong")
    {
        rendererMode = RendererMode::Phong;
        light = Light(
            lightPos,
            glm::vec3(0.05f),
            glm::vec3(2.0f),
            glm::vec3(0.6f),
            1.0f,
            0.045f,
            0.016f);
    }
    else
    {
        std::cerr << "未知 renderer：" << requested << "。请使用 --renderer pbr 或 --renderer phong。\n";
        return false;
    }

    std::cout << "Renderer: " << rendererName(rendererMode) << '\n';
    return true;
}

void setRendererUniforms(Shader& shader)
{
    shader.setInt("rendererMode", static_cast<int>(rendererMode));
    shader.setVec3("light.color", light.color);
    shader.setVec3("light.ambient", light.ambient);
    shader.setVec3("light.diffuse", light.diffuse);
    shader.setVec3("light.specular", light.specular);
    shader.setFloat("light.constant", light.constant);
    shader.setFloat("light.linear", light.linear);
    shader.setFloat("light.quadratic", light.quadratic);
    shader.setVec3("material.albedo", generalMaterial.albedo);
    shader.setFloat("material.metallic", generalMaterial.metallic);
    shader.setFloat("material.roughness", generalMaterial.roughness);
    shader.setFloat("material.ao", generalMaterial.ao);
    shader.setFloat("material.shininess", generalMaterial.shininess);
    shader.setFloat("material.ior", generalMaterial.ior);
}

GLFWwindow* demoInit()
{
    // glfw: initialize and configure
    // ------------------------------
    if (!glfwInit())
    {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        return NULL;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const char* automatedCapture = std::getenv("PRT_REALTIME_CAPTURE_ONCE");
    const bool automatedCaptureEnabled = automatedCapture != NULL
        && std::string(automatedCapture) == "1";
    if (automatedCaptureEnabled)
        glfwWindowHint(GLFW_VISIBLE, GL_FALSE);

#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif

    // glfw window creation
    // --------------------
    const std::string title = std::string("PRTdemo - ") + rendererName(rendererMode);
    GLFWwindow* window = glfwCreateWindow(SCR_WIDTH, SCR_HEIGHT, title.c_str(), NULL, NULL);
    if (window == NULL)
    {
        std::cout << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        //return -1;
        return NULL;
    }
    glfwMakeContextCurrent(window);
    glfwSetFramebufferSizeCallback(window, framebuffer_size_callback);
    glfwSetCursorPosCallback(window, automatedCaptureEnabled ? NULL : mouse_callback);
    glfwSetScrollCallback(window, automatedCaptureEnabled ? NULL : scroll_callback);

    // Automation 不注册 cursor callback，也不改变 cursor mode，避免真实鼠标状态进入 capture path。
    if (!automatedCaptureEnabled)
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    // glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
    // glad: load all OpenGL function pointers
    // ---------------------------------------
    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress))
    {
        std::cout << "Failed to initialize GLAD" << std::endl;
        //return -1;
        return NULL;
    }
    return window;
}
// process all input: query GLFW whether relevant keys are pressed/released this frame and react accordingly
// ---------------------------------------------------------------------------------------------------------
void processInput(GLFWwindow *window)
{
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS && !escapeKeyPressed)
    {
        //glfwSetWindowShouldClose(window, true);
        if (esc_is_pressed == true)
        {
            glfwSetCursorPosCallback(window, mouse_callback);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            esc_is_pressed = false;
            firstMouse = true;
        }
        else
        {
            glfwSetCursorPosCallback(window, no_mouse_callback);
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            esc_is_pressed = true;
            firstMouse = true;
        }
        escapeKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_RELEASE)
        escapeKeyPressed = false;
    if (glfwGetKey(window, GLFW_KEY_F5) == GLFW_PRESS && !snapshotKeyPressed)
    {
        requestTestCaseCapture();
        snapshotKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_F5) == GLFW_RELEASE)
    {
        snapshotKeyPressed = false;
    }
    if (esc_is_pressed == true) return;
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        camera.ProcessKeyboard(FORWARD, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        camera.ProcessKeyboard(BACKWARD, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        camera.ProcessKeyboard(LEFT, deltaTime);
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        camera.ProcessKeyboard(RIGHT, deltaTime);
    //------------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS && !shadowsKeyPressed)
    {
        useShadow = !useShadow;
        shadowsKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_RELEASE)
    {
        shadowsKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_TAB) == GLFW_PRESS && !dynamicKeyPressed)
    {
        dynamic = !dynamic;
        dynamicKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_TAB) == GLFW_RELEASE)
    {
        dynamicKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS && !probe_shadowsKeyPressed)
    {
        probe_useShadow = !probe_useShadow;
        probe_shadowsKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_RELEASE)
    {
        probe_shadowsKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_F1) == GLFW_PRESS && !directLightKeyPressed)
    {
        show_directLight = !show_directLight;
        directLightKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_F1) == GLFW_RELEASE)
    {
        directLightKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_F2) == GLFW_PRESS && !showProbeKeyPressed)
    {
        showProbe = !showProbe;
        showProbeKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_F2) == GLFW_RELEASE)
    {
        showProbeKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_F3) == GLFW_PRESS && !indirectLightKeyPressed)
    {
        show_indirectLight = !show_indirectLight;
        indirectLightKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_F3) == GLFW_RELEASE)
    {
        indirectLightKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS && !rightKeyPressed)
    {
        rightKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_RELEASE)
    {
        rightKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS && !leftKeyPressed)
    {
        leftKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_RELEASE)
    {
        leftKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS && !forwardKeyPressed)
    {
        forwardKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_UP) == GLFW_RELEASE)
    {
        forwardKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS && !backKeyPressed)
    {
        backKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_RELEASE)
    {
        backKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_PRESS && !intensityIncreaseKeyPressed)
    {
        intensityIncreaseKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_RIGHT_BRACKET) == GLFW_RELEASE)
    {
        intensityIncreaseKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_PRESS && !intensityDecreaseKeyPressed)
    {
        intensityDecreaseKeyPressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_LEFT_BRACKET) == GLFW_RELEASE)
    {
        intensityDecreaseKeyPressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_4) == GLFW_PRESS && !Key4Pressed)
    {
        bands = 4;
        Key4Pressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_4) == GLFW_RELEASE)
    {
        Key4Pressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_3) == GLFW_PRESS && !Key3Pressed)
    {
        bands = 3;
        Key3Pressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_3) == GLFW_RELEASE)
    {
        Key3Pressed = false;
    }
    //-----------------------------------------------------------------------------
    if (glfwGetKey(window, GLFW_KEY_2) == GLFW_PRESS && !Key2Pressed)
    {
        bands = 2;
        Key2Pressed = true;
    }
    if (glfwGetKey(window, GLFW_KEY_2) == GLFW_RELEASE)
    {
        Key2Pressed = false;
    }
}

void requestTestCaseCapture()
{
    if (rendererMode != RendererMode::PBR)
    {
        std::cerr << "Test case capture: F5 只支持 PBR renderer。\n";
        return;
    }
    if (dynamic)
    {
        std::cerr << "Test case capture: 请先关闭 dynamic light，避免记录不可重复状态。\n";
        return;
    }
    if (!show_directLight || !show_indirectLight || showProbe || !useShadow || !probe_useShadow)
    {
        std::cerr << "Test case capture: 需要 combined mode、隐藏 Probe、开启 direct/probe shadow。\n";
        return;
    }
    testCaseCaptureRequested = true;
    std::cout << "Test case capture queued: 等待 camera/light state 稳定。\n";
}

PrtRealtimeCapture::State currentCaptureState()
{
    PrtRealtimeCapture::State state;
    state.cameraPosition = camera.Position;
    state.cameraYaw = camera.Yaw;
    state.cameraPitch = camera.Pitch;
    state.lightPosition = light.position;
    state.lightIntensity = light.color;
    return state;
}

void captureTestCaseState()
{
    const char* configuredPath = std::getenv("PRT_TEST_SET_PATH");
    const std::string testSetPath = configuredPath != nullptr && configuredPath[0] != '\0'
        ? std::string(configuredPath)
        : FileSystem::getPath("test-set/cases.jsonl");
    std::string caseId;
    bool duplicate = false;
    if (!PrtRealtimeCapture::appendTestCase(testSetPath, currentCaptureState(), caseId, duplicate))
    {
        std::cerr << "Test case capture failed: " << testSetPath << '\n';
        return;
    }
    std::cout << "Test case " << (duplicate ? "already exists: " : "captured: ")
        << caseId << " -> " << testSetPath << '\n';
}

bool captureRealtimeFrame()
{
    const char* outputRoot = std::getenv("PRT_REALTIME_OUTPUT_ROOT");
    const char* caseId = std::getenv("PRT_REALTIME_CASE_ID");
    if (outputRoot == nullptr || outputRoot[0] == '\0' || caseId == nullptr || caseId[0] == '\0')
    {
        std::cerr << "Realtime frame capture requires PRT_REALTIME_OUTPUT_ROOT and PRT_REALTIME_CASE_ID.\n";
        return false;
    }
    return PrtRealtimeCapture::captureFrame(outputRoot, caseId, currentCaptureState(),
        SCR_WIDTH, SCR_HEIGHT, realtimeCombinedLinear, realtimeIndirectLinear);
}

void actionKeyPressed(glm::vec3& lightPos, Light& light)
{
    if (dynamic)
    {
        lightPos = glm::vec3(0.0f, 5.0f, 0.0f) + glm::vec3(sin(glfwGetTime()*0.1) * 6.0f, 0.0f, 0.0f);
        light.position = lightPos;
    }
    else if (rightKeyPressed)
    {
        lightPos += glm::vec3(0.3f, 0.0f, 0.0f);
        light.position = lightPos;
    }
    else if (leftKeyPressed)
    {
        lightPos -= glm::vec3(0.3f, 0.0f, 0.0f);
        light.position = lightPos;
    }
    else if (forwardKeyPressed)
    {
        lightPos -= glm::vec3(0.0f, 0.0f, 0.3f);
        light.position = lightPos;
    }
    else if (backKeyPressed)
    {
        lightPos += glm::vec3(0.0f, 0.0f, 0.3f);
        light.position = lightPos;
    }
    else if (intensityIncreaseKeyPressed)
    {
        if (rendererMode == RendererMode::PBR
            && (light.color.x < PrtRenderContract::MaximumLightIntensity
                || light.color.y < PrtRenderContract::MaximumLightIntensity
                || light.color.z < PrtRenderContract::MaximumLightIntensity))
        {
            light.color = glm::min(
                light.color + glm::vec3(PrtRenderContract::LightIntensityStep),
                glm::vec3(PrtRenderContract::MaximumLightIntensity));
            std::cout << "Light intensity: [" << light.color.x << ", "
                << light.color.y << ", " << light.color.z << "]\n";
        }
        else if (rendererMode == RendererMode::Phong && light.diffuse.x < 8.0f)
        {
            light.diffuse += glm::vec3(0.2f);
            light.specular += glm::vec3(0.1f);
        }
    }
    else if (intensityDecreaseKeyPressed)
    {
        if (rendererMode == RendererMode::PBR
            && (light.color.x > PrtRenderContract::MinimumLightIntensity
                || light.color.y > PrtRenderContract::MinimumLightIntensity
                || light.color.z > PrtRenderContract::MinimumLightIntensity))
        {
            light.color = glm::max(
                light.color - glm::vec3(PrtRenderContract::LightIntensityStep),
                glm::vec3(PrtRenderContract::MinimumLightIntensity));
            std::cout << "Light intensity: [" << light.color.x << ", "
                << light.color.y << ", " << light.color.z << "]\n";
        }
        else if (rendererMode == RendererMode::Phong && light.diffuse.x > 0.2f)
        {
            light.diffuse -= glm::vec3(0.2f);
            light.specular -= glm::vec3(0.1f);
        }
    }
}

// glfw: whenever the window size changed (by OS or user resize) this callback function executes
// ---------------------------------------------------------------------------------------------
void framebuffer_size_callback(GLFWwindow* window, int width, int height)
{
    // make sure the viewport matches the new window dimensions; note that width and 
    // height will be significantly larger than specified on retina displays.
    glViewport(0, 0, width, height); 
}

// glfw: whenever the mouse moves, this callback is called
// ------------------------------------------------------- 
void mouse_callback(GLFWwindow* window, double xpos, double ypos)  
{
    if (firstMouse)
    {
        lastX = xpos;
        lastY = ypos;
        firstMouse = false;
    }

    float xoffset = xpos - lastX;
    float yoffset = lastY - ypos; // reversed since y-coordinates go from bottom to top

    lastX = xpos;
    lastY = ypos;

    camera.ProcessMouseMovement(xoffset, yoffset);
}
void no_mouse_callback(GLFWwindow* window, double xpos, double ypos)
{

}
// glfw: whenever the mouse scroll wheel scrolls, this callback is called
// ----------------------------------------------------------------------
void scroll_callback(GLFWwindow* window, double xoffset, double yoffset)
{
    camera.ProcessMouseScroll(yoffset);
}

// utility function for loading a 2D texture from file
// ---------------------------------------------------
unsigned int loadTexture(char const* path)
{
    unsigned int textureID;
    glGenTextures(1, &textureID);

    int width, height, nrComponents;
    unsigned char* data = stbi_load(path, &width, &height, &nrComponents, 0);
    if (data)
    {
        GLenum format;
        if (nrComponents == 1)
            format = GL_RED;
        else if (nrComponents == 3)
            format = GL_RGB;
        else if (nrComponents == 4)
            format = GL_RGBA;

        glBindTexture(GL_TEXTURE_2D, textureID);
        glTexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, format, GL_UNSIGNED_BYTE, data);
        glGenerateMipmap(GL_TEXTURE_2D);

        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        stbi_image_free(data);
    }
    else
    {
        std::cout << "Texture failed to load at path: " << path << std::endl;
        stbi_image_free(data);
    }

    return textureID;
}
unsigned int generateProbeValidityTexture(const std::vector<Probe>& probes, int width, int height, int depth)
{
    const int probeCount = width * height * depth;
    std::vector<float> data(static_cast<std::size_t>(probeCount), 0.0f);
    for (int i = 0; i < probeCount && i < static_cast<int>(probes.size()); ++i)
        data[static_cast<std::size_t>(i)] = probes[static_cast<std::size_t>(i)].valid ? 1.0f : 0.0f;

    unsigned int textureID = 0;
    glGenTextures(1, &textureID);
    glBindTexture(GL_TEXTURE_3D, textureID);
    // 使用与 coefficient textures 相同的 floating-point interpolation precision，确保
    // numerator 与 valid-weight denominator 在 cell 边界使用一致的 trilinear weights。
    glTexImage3D(GL_TEXTURE_3D, 0, GL_R32F, width, height, depth, 0, GL_RED, GL_FLOAT, &data[0]);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    // 与 coefficient textures 使用相同 linear interpolation，结果即当前 cell 中
    // valid Probe 的 trilinear weight sum，shader 用它重新归一化 coefficients。
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return textureID;
}

unsigned int generateTexture3D(std::vector<glm::vec3*>& all_coeffs, int coeffs_offset, int coefficientCount, int width, int height, int depth, char type)
{
    unsigned int textureID;
    glGenTextures(1, &textureID);
    float* data = new float[width * height * depth * 4];
    for (int i = 0; i < width * height * depth; i++)
    {
        for (int component = 0; component < 4; component++)
        {
            const int coefficientIndex = coeffs_offset + component;
            glm::vec3 coefficient(0.0f);
            if (coefficientIndex < coefficientCount)
                coefficient = all_coeffs[i][coefficientIndex];

            data[4 * i + component] = type == 'r'
                ? coefficient.r
                : (type == 'g' ? coefficient.g : coefficient.b);
        }
    }
    
    glBindTexture(GL_TEXTURE_3D, textureID);
    glTexImage3D(GL_TEXTURE_3D,0,GL_RGBA32F,width,height,depth,0,GL_RGBA, GL_FLOAT,data);

    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE); 
    // Probe grid 只需要相邻 8 个 Probe 的 base-level interpolation；mipmap 会在远处额外混合空间区域。
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

    delete[] data;
    return textureID;
}

void refreshCoefficientTextures(std::vector<glm::vec3*>& all_coeffs, int coefficientCount, int width, int height, int depth, unsigned int coefficientMaps[3][4])
{
    const int textureGroupCount = (coefficientCount + 3) / 4;
    const char channels[3] = { 'r', 'g', 'b' };
    for (int channel = 0; channel < 3; channel++)
    {
        for (int group = 0; group < 4; group++)
        {
            if (coefficientMaps[channel][group] != 0)
            {
                glDeleteTextures(1, &coefficientMaps[channel][group]);
                coefficientMaps[channel][group] = 0;
            }
            if (group >= textureGroupCount)
                continue;

            glActiveTexture(GL_TEXTURE0 + channel * 4 + group);
            coefficientMaps[channel][group] = generateTexture3D(
                all_coeffs, group * 4, coefficientCount, width, height, depth, channels[channel]);
            glBindTexture(GL_TEXTURE_3D, coefficientMaps[channel][group]);
        }
    }
}

void releaseCoefficientTextures(unsigned int coefficientMaps[3][4])
{
    for (int channel = 0; channel < 3; channel++)
    {
        for (int group = 0; group < 4; group++)
        {
            if (coefficientMaps[channel][group] != 0)
                glDeleteTextures(1, &coefficientMaps[channel][group]);
            coefficientMaps[channel][group] = 0;
        }
    }
}

void releaseCoefficientArrays(std::vector<glm::vec3*>& coefficients)
{
    for (glm::vec3* coefficientArray : coefficients)
        delete[] coefficientArray;
    coefficients.clear();
}

// generate DepthMap for shadow
bool generateDepthMap(unsigned int& depthMapFBO, unsigned int& depthCubemap, const unsigned int SHADOW_WIDTH, const unsigned int SHADOW_HEIGHT)
{
    glGenFramebuffers(1, &depthMapFBO);
    // create depth cubemap texture
    glGenTextures(1, &depthCubemap);
    glBindTexture(GL_TEXTURE_CUBE_MAP, depthCubemap);
    for (unsigned int i = 0; i < 6; ++i)
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_DEPTH_COMPONENT, SHADOW_WIDTH, SHADOW_HEIGHT, 0, GL_DEPTH_COMPONENT, GL_FLOAT, NULL);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    // attach depth texture as FBO's depth buffer
    glBindFramebuffer(GL_FRAMEBUFFER, depthMapFBO);
    glFramebufferTexture(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, depthCubemap, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return complete && glGetError() == GL_NO_ERROR;
}
// draw probes
void drawProbes(Shader& probeShader, std::vector<Probe>& probes, std::vector<glm::vec3*>& all_coeffs)
{
    //glDisable(GL_CULL_FACE);
    probeShader.use();
    probeShader.setInt("bands", bands);
    glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom),
        (float)SCR_WIDTH / (float)SCR_HEIGHT,
        PrtRenderContract::NearPlane, PrtRenderContract::FarPlane);
    glm::mat4 view = camera.GetViewMatrix();
    probeShader.setMat4("projection", projection);
    probeShader.setMat4("view", view);
    int i=0;
    for (auto& probe : probes)
    {
        glm::mat4 model = glm::mat4(1.0f);
        model = glm::translate(model, probe.position);
        model = glm::scale(model, glm::vec3(0.2f)); // a smaller cube
        probeShader.setMat4("model", model);
        probeShader.setVec3("probePos", probe.position);
        probeShader.setVec3fv("coeffs", bands * bands, all_coeffs[i]);
        renderSphere();
        i++;
    } 
    //glEnable(GL_CULL_FACE);
}

// renders (and builds at first invocation) a sphere
// -------------------------------------------------
unsigned int sphereVAO = 0;
unsigned int indexCount;
void renderSphere()
{
    if (sphereVAO == 0)
    {
        glGenVertexArrays(1, &sphereVAO);

        unsigned int vbo, ebo;
        glGenBuffers(1, &vbo);
        glGenBuffers(1, &ebo);

        std::vector<glm::vec3> positions;
        std::vector<glm::vec2> uv;
        std::vector<glm::vec3> normals;
        std::vector<unsigned int> indices;

        const unsigned int X_SEGMENTS = 64;
        const unsigned int Y_SEGMENTS = 64;
        const float PI = 3.14159265359;
        for (unsigned int y = 0; y <= Y_SEGMENTS; ++y)
        {
            for (unsigned int x = 0; x <= X_SEGMENTS; ++x)
            {
                float xSegment = (float)x / (float)X_SEGMENTS;
                float ySegment = (float)y / (float)Y_SEGMENTS;
                float xPos = std::cos(xSegment * 2.0f * PI) * std::sin(ySegment * PI);
                float yPos = std::cos(ySegment * PI);
                float zPos = std::sin(xSegment * 2.0f * PI) * std::sin(ySegment * PI);

                positions.push_back(glm::vec3(xPos, yPos, zPos));
                uv.push_back(glm::vec2(xSegment, ySegment));
                normals.push_back(glm::vec3(xPos, yPos, zPos));
            }
        }

        bool oddRow = false;
        for (unsigned int y = 0; y < Y_SEGMENTS; ++y)
        {
            if (!oddRow) // even rows: y == 0, y == 2; and so on
            {
                for (unsigned int x = 0; x <= X_SEGMENTS; ++x)
                {
                    indices.push_back(y * (X_SEGMENTS + 1) + x);
                    indices.push_back((y + 1) * (X_SEGMENTS + 1) + x);
                }
            }
            else
            {
                for (int x = X_SEGMENTS; x >= 0; --x)
                {
                    indices.push_back((y + 1) * (X_SEGMENTS + 1) + x);
                    indices.push_back(y * (X_SEGMENTS + 1) + x);
                }
            }
            oddRow = !oddRow;
        }
        indexCount = indices.size();
        std::vector<float> data;
        for (std::size_t i = 0; i < positions.size(); ++i)
        {
            data.push_back(positions[i].x);
            data.push_back(positions[i].y);
            data.push_back(positions[i].z);
            if (uv.size() > 0)
            {
                data.push_back(uv[i].x);
                data.push_back(uv[i].y);
            }
            if (normals.size() > 0)
            {
                data.push_back(normals[i].x);
                data.push_back(normals[i].y);
                data.push_back(normals[i].z);
            }
        }

        std::reverse(indices.begin(), indices.end());
        std::reverse(data.begin(), data.end());

        glBindVertexArray(sphereVAO);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, data.size() * sizeof(float), &data[0], GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, indices.size() * sizeof(unsigned int), &indices[0], GL_STATIC_DRAW);
        float stride = (3 + 2 + 3) * sizeof(float);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, stride, (void*)(5 * sizeof(float)));
    }

    glBindVertexArray(sphereVAO);
    glDrawElements(GL_TRIANGLE_STRIP, indexCount, GL_UNSIGNED_INT, 0);
}

// renderCube() renders a 1x1 3D cube in NDC.
// -------------------------------------------------
unsigned int cubeVAO = 0;
unsigned int cubeVBO = 0;
void renderCube()
{
    // initialize (if necessary)
    if (cubeVAO == 0)
    {
        float vertices[] = {
            // back face
            -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f, // bottom-left
             1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f, // top-right
             1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 0.0f, // bottom-right         
             1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 1.0f, 1.0f, // top-right
            -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 0.0f, // bottom-left
            -1.0f,  1.0f, -1.0f,  0.0f,  0.0f, -1.0f, 0.0f, 1.0f, // top-left
            // front face
            -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, // bottom-left
             1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 0.0f, // bottom-right
             1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f, // top-right
             1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 1.0f, 1.0f, // top-right
            -1.0f,  1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 1.0f, // top-left
            -1.0f, -1.0f,  1.0f,  0.0f,  0.0f,  1.0f, 0.0f, 0.0f, // bottom-left
            // left face
            -1.0f,  1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-right
            -1.0f,  1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 1.0f, // top-left
            -1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-left
            -1.0f, -1.0f, -1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-left
            -1.0f, -1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 0.0f, 0.0f, // bottom-right
            -1.0f,  1.0f,  1.0f, -1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-right
            // right face
             1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-left
             1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-right
             1.0f,  1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 1.0f, // top-right         
             1.0f, -1.0f, -1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 1.0f, // bottom-right
             1.0f,  1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 1.0f, 0.0f, // top-left
             1.0f, -1.0f,  1.0f,  1.0f,  0.0f,  0.0f, 0.0f, 0.0f, // bottom-left     
            // bottom face
            -1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f, // top-right
             1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 1.0f, // top-left
             1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f, // bottom-left
             1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 1.0f, 0.0f, // bottom-left
            -1.0f, -1.0f,  1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 0.0f, // bottom-right
            -1.0f, -1.0f, -1.0f,  0.0f, -1.0f,  0.0f, 0.0f, 1.0f, // top-right
            // top face
            -1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 1.0f, // top-left
             1.0f,  1.0f , 1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 0.0f, // bottom-right
             1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 1.0f, // top-right     
             1.0f,  1.0f,  1.0f,  0.0f,  1.0f,  0.0f, 1.0f, 0.0f, // bottom-right
            -1.0f,  1.0f, -1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 1.0f, // top-left
            -1.0f,  1.0f,  1.0f,  0.0f,  1.0f,  0.0f, 0.0f, 0.0f  // bottom-left        
        };
        glGenVertexArrays(1, &cubeVAO);
        glGenBuffers(1, &cubeVBO);
        // fill buffer
        glBindBuffer(GL_ARRAY_BUFFER, cubeVBO);
        glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
        // link vertex attributes
        glBindVertexArray(cubeVAO);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)(6 * sizeof(float)));
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindVertexArray(0);
    }
    // render Cube
    glBindVertexArray(cubeVAO);
    glDrawArrays(GL_TRIANGLES, 0, 36);
    glBindVertexArray(0);
}
