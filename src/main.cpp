// Added point light support and simple projected shadow
// - Builds a shadow projection matrix from the plane equation and the light position
// - Renders the shadow (projected cube geometry) as a separate pass with blending
// - Draw order: plane -> shadows (blend) -> cubies
#include <SDL3/SDL.h>
#include <geGL/geGL.h>
#include <geGL/StaticCalls.h>
#include <cmath>
#include <map>
#include <iostream>
#include <vector>
#include <string>
#include <cstring>

struct Vertex {
    float position[3];
    float color[3];
};

Vertex cubeVertices[] = {
    // Front (red)
    {{-0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
    {{ 0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
    {{ 0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
    {{-0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
    // Back (blue)
    {{ 0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
    {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
    {{-0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
    {{ 0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
    // Left (white)
    {{-0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}},
    {{-0.5f, -0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}},
    {{-0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 1.0f}},
    {{-0.5f,  0.5f, -0.5f}, {1.0f, 1.0f, 1.0f}},
    // Right (orange)
    {{ 0.5f, -0.5f,  0.5f}, {1.0f, 0.5f, 0.0f}},
    {{ 0.5f, -0.5f, -0.5f}, {1.0f, 0.5f, 0.0f}},
    {{ 0.5f,  0.5f, -0.5f}, {1.0f, 0.5f, 0.0f}},
    {{ 0.5f,  0.5f,  0.5f}, {1.0f, 0.5f, 0.0f}},
    // Top (green)
    {{-0.5f,  0.5f,  0.5f}, {0.0f, 1.0f, 0.0f}},
    {{ 0.5f,  0.5f,  0.5f}, {0.0f, 1.0f, 0.0f}},
    {{ 0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
    {{-0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
    // Bottom (yellow)
    {{-0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 0.0f}},
    {{ 0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 0.0f}},
    {{ 0.5f, -0.5f,  0.5f}, {1.0f, 1.0f, 0.0f}},
    {{-0.5f, -0.5f,  0.5f}, {1.0f, 1.0f, 0.0f}},
};

GLuint cubeIndices[] = {
    0,1,2,2,3,0,
    4,5,6,6,7,4,
    8,9,10,10,11,8,
    12,13,14,14,15,12,
    16,17,18,18,19,16,
    20,21,22,22,23,20
};

// Plane geometry (unit quad centered at origin, y = 0 local)
Vertex planeVertices[] = {
    {{-0.5f, 0.0f, -0.5f}, {0.95f, 0.94f, 0.9f}},
    {{ 0.5f, 0.0f, -0.5f}, {0.95f, 0.94f, 0.9f}},
    {{ 0.5f, 0.0f,  0.5f}, {0.95f, 0.94f, 0.9f}},
    {{-0.5f, 0.0f,  0.5f}, {0.95f, 0.94f, 0.9f}},
};
GLuint planeIndices[] = { 0,1,2, 2,3,0 };

using namespace ge::gl;

void matrixIdentity(float* O) {
    for (int i = 0; i < 16; ++i) O[i] = 0.0f;
    O[0] = O[5] = O[10] = O[15] = 1.0f;
}

void rotateX(float* O, float a) {
    matrixIdentity(O);
    float c = cos(a), s = sin(a);
    O[5] = c;  O[6] = s;
    O[9] = -s; O[10] = c;
}

void rotateY(float* O, float a) {
    matrixIdentity(O);
    float c = cos(a), s = sin(a);
    O[0] = c;  O[2] = s;
    O[8] = -s; O[10] = c;
}

void rotateZ(float* O, float a) {
    matrixIdentity(O);
    float c = cos(a), s = sin(a);
    O[0] = c;  O[1] = -s;
    O[4] = s;  O[5] = c;
}

void translate(float* O, float x, float y, float z) {
    matrixIdentity(O);
    O[12] = x; O[13] = y; O[14] = z;
}

void scale(float* O, float x, float y, float z) {
    matrixIdentity(O);
    O[0] = x; O[5] = y; O[10] = z;
}

void matrixMultiply(float* out, float* A, float* B) {
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r) {
            out[c * 4 + r] = 0;
            for (int i = 0; i < 4; ++i)
                out[c * 4 + r] += A[i * 4 + r] * B[c * 4 + i];
        }
}
//model = Tcenter * R * Trel
void perspective(float* O, float aspect, float fovy, float n, float f) {
    float t = tan(fovy / 2.0f);
    matrixIdentity(O);
    O[0] = 1.0f / (aspect * t);
    O[5] = 1.0f / t;
    O[10] = -(f + n) / (f - n);
    O[11] = -1.0f;
    O[14] = -(2.0f * f * n) / (f - n);
    O[15] = 0.0f;
}

GLuint createShader(GLenum type, const std::string& src) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetShaderInfoLog(s, 1024, nullptr, log);
        std::cerr << "Shader error: " << log << std::endl;
    }
    return s;
}

GLuint createProgram(GLuint vs, GLuint fs) {
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        glGetProgramInfoLog(p, 1024, nullptr, log);
        std::cerr << "Program link error: " << log << std::endl;
    }
    return p;
}

struct Cubie {
    int x, y, z; // each in {-1,0,1}
    // face order: 0=front(+Z),1=back(-Z),2=left(-X),3=right(+X),4=top(+Y),5=bottom(-Y)
    float faceColor[6][3];
};

enum Axis { AX_X = 0, AX_Y = 1, AX_Z = 2 };

// Helper: permute face colors using map[6] where dest[i] = src[ map[i] ]
static void permuteFaceColors(float dest[6][3], const float src[6][3], const int map[6]) {
    float tmp[6][3];
    for (int i = 0; i < 6; ++i) {
        int m = map[i];
        tmp[i][0] = src[m][0];
        tmp[i][1] = src[m][1];
        tmp[i][2] = src[m][2];
    }
    for (int i = 0; i < 6; ++i) {
        dest[i][0] = tmp[i][0];
        dest[i][1] = tmp[i][1];
        dest[i][2] = tmp[i][2];
    }
}

// Helper: rotate integer position (x,y,z) in 90-degree steps around axis
static void rotatePosition90(int& x, int& y, int& z, Axis axis, int dir) {
    int ox = x, oy = y, oz = z;
    if (axis == AX_Y) {
        if (dir == +1) { x = -oz; z = ox; }
        else { x = oz; z = -ox; }
        // y unchanged
    }
    else if (axis == AX_X) {
        if (dir == +1) { y = -oz; z = oy; }
        else { y = oz; z = -oy; }
        // x unchanged
    }
    else { // AX_Z
        if (dir == +1) { x = oy; y = -ox; }
        else { x = -oy; y = ox; }
        // z unchanged
    }
}

// Helper: build face mapping for a rotation. Produces map such that dest[i] = src[ map[i] ].
static void computeFaceMap(int outMap[6], Axis axis, int dir) {
    int normals[6][3] = {
        { 0, 0,  1}, // front
        { 0, 0, -1}, // back
        {-1, 0,  0}, // left
        { 1, 0,  0}, // right
        { 0, 1,  0}, // top
        { 0,-1,  0}  // bottom
    };
    for (int i = 0; i < 6; ++i) outMap[i] = -1;
    for (int j = 0; j < 6; ++j) {
        int nx = normals[j][0];
        int ny = normals[j][1];
        int nz = normals[j][2];
        rotatePosition90(nx, ny, nz, axis, dir);
        int k = -1;
        for (int t = 0; t < 6; ++t) {
            if (normals[t][0] == nx && normals[t][1] == ny && normals[t][2] == nz) {
                k = t;
                break;
            }
        }
        if (k == -1) {
            for (int t = 0; t < 6; ++t) outMap[t] = t;
            return;
        }
        outMap[k] = j;
    }
}

// Build shadow projection matrix for light and plane:
// S = dot * I - L * plane^T
static void computeShadowMatrix(float out[16], const float light[4], const float plane[4]) {
    float dot = plane[0]*light[0] + plane[1]*light[1] + plane[2]*light[2] + plane[3]*light[3];
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            float val = (i == j ? dot : 0.0f) - light[i] * plane[j];
            out[j*4 + i] = val; // column-major
        }
    }
}

int main() {
    auto window = SDL_CreateWindow("Rubik s Cube", 1024, 768, SDL_WINDOW_OPENGL);
    auto ctx = SDL_GL_CreateContext(window);
    ge::gl::init();

    // Vertex shader (passes position and color)
    std::string vsSrc = R".(
        #version 460
        layout(location=0) in vec3 position;
        layout(location=1) in vec3 color;
        uniform mat4 modelMatrix;
        uniform mat4 viewMatrix;
        uniform mat4 projMatrix;
        out vec3 vColor;
        void main(){
            gl_Position = projMatrix * viewMatrix * modelMatrix * vec4(position, 1.0);
            vColor = color;
        }
    ).";

    // Fragment shader for objects (simple color)
    std::string fsSrc = R".(
        #version 460
        in vec3 vColor;
        out vec4 fragColor;
        void main(){
            fragColor = vec4(vColor, 1.0);
        }
    ).";

    // Vertex shader for shadows (uses same matrices)
    std::string shadowVsSrc = R".(
        #version 460
        layout(location=0) in vec3 position;
        uniform mat4 modelMatrix;
        uniform mat4 viewMatrix;
        uniform mat4 projMatrix;
        void main(){
            gl_Position = projMatrix * viewMatrix * modelMatrix * vec4(position, 1.0);
        }
    ).";

    // Fragment shader for shadows: constant color with alpha
    std::string shadowFsSrc = R".(
        #version 460
        uniform vec4 shadowColor;
        out vec4 fragColor;
        void main(){
            fragColor = shadowColor;
        }
    ).";

    GLuint vs = createShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = createShader(GL_FRAGMENT_SHADER, fsSrc);
    GLuint prg = createProgram(vs, fs);

    GLuint shadowVs = createShader(GL_VERTEX_SHADER, shadowVsSrc);
    GLuint shadowFs = createShader(GL_FRAGMENT_SHADER, shadowFsSrc);
    GLuint shadowPrg = createProgram(shadowVs, shadowFs);

    GLuint vao, vbo, ebo;
    glCreateVertexArrays(1, &vao);
    glCreateBuffers(1, &vbo);
    glCreateBuffers(1, &ebo);
    glNamedBufferData(vbo, sizeof(cubeVertices), cubeVertices, GL_STATIC_DRAW);
    glNamedBufferData(ebo, sizeof(cubeIndices), cubeIndices, GL_STATIC_DRAW);

    glVertexArrayVertexBuffer(vao, 0, vbo, 0, sizeof(Vertex));
    glVertexArrayAttribFormat(vao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glEnableVertexArrayAttrib(vao, 0);
    glVertexArrayAttribBinding(vao, 0, 0);
    glVertexArrayAttribFormat(vao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, color));
    glEnableVertexArrayAttrib(vao, 1);
    glVertexArrayAttribBinding(vao, 1, 0);
    glVertexArrayElementBuffer(vao, ebo);

    // Plane VAO/VBO/EBO
    GLuint planeVao, planeVbo, planeEbo;
    glCreateVertexArrays(1, &planeVao);
    glCreateBuffers(1, &planeVbo);
    glCreateBuffers(1, &planeEbo);
    glNamedBufferData(planeVbo, sizeof(planeVertices), planeVertices, GL_STATIC_DRAW);
    glNamedBufferData(planeEbo, sizeof(planeIndices), planeIndices, GL_STATIC_DRAW);

    glVertexArrayVertexBuffer(planeVao, 0, planeVbo, 0, sizeof(Vertex));
    glVertexArrayAttribFormat(planeVao, 0, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, position));
    glEnableVertexArrayAttrib(planeVao, 0);
    glVertexArrayAttribBinding(planeVao, 0, 0);
    glVertexArrayAttribFormat(planeVao, 1, 3, GL_FLOAT, GL_FALSE, offsetof(Vertex, color));
    glEnableVertexArrayAttrib(planeVao, 1);
    glVertexArrayAttribBinding(planeVao, 1, 0);
    glVertexArrayElementBuffer(planeVao, planeEbo);
    // end plane

    // Initialize cubies (27) and their face colors
    std::vector<Cubie> cubies;
    cubies.reserve(27);
    float faceDefaultColor[6][3];
    for (int f = 0; f < 6; ++f) {
        int idx = f * 4;
        faceDefaultColor[f][0] = cubeVertices[idx].color[0];
        faceDefaultColor[f][1] = cubeVertices[idx].color[1];
        faceDefaultColor[f][2] = cubeVertices[idx].color[2];
    }
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            for (int z = -1; z <= 1; ++z) {
                Cubie c;
                c.x = x; c.y = y; c.z = z;
                for (int f = 0; f < 6; ++f) {
                    c.faceColor[f][0] = faceDefaultColor[f][0];
                    c.faceColor[f][1] = faceDefaultColor[f][1];
                    c.faceColor[f][2] = faceDefaultColor[f][2];
                }
                cubies.push_back(c);
            }

    // Point light (world space, w=1)
    float lightPos[4] = { 5.0f, 7.0f, 5.0f, 1.0f };

    float cameraPos[3] = { 0, 0, 8 };
    float angleX = 0, angleY = 0;
    float view[16], proj[16], VRX[16], VRY[16], VR[16], VT[16];
    matrixIdentity(view); matrixIdentity(proj);
    matrixIdentity(VRX); matrixIdentity(VRY);

    float globalOffsetX = 0.0f;
    float moveSpeed = 0.05f;
    float cameraSpeed = 0.1f;
    float sensitivity = 0.01f;

    std::map<int, bool> keys;

    glEnable(GL_DEPTH_TEST);

    bool rotating = false;
    Axis rotatingAxis = AX_Y;
    int rotatingLayer = 0;
    int rotatingDirection = 1;

    const float PI = 3.14159265f;
    const float rotateTarget = PI / 2.0f;
    const float rotateDuration = 0.6f;
    float rotateElapsed = 0.0f;

    Uint64 perfFreq = SDL_GetPerformanceFrequency();
    Uint64 lastTick = SDL_GetPerformanceCounter();

    bool running = true;
    while (running) {
        Uint64 now = SDL_GetPerformanceCounter();
        float dt = float(now - lastTick) / float(perfFreq);
        lastTick = now;

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) running = false;
            if (e.type == SDL_EVENT_KEY_DOWN) keys[e.key.key] = true;
            if (e.type == SDL_EVENT_KEY_UP) keys[e.key.key] = false;
            if (e.type == SDL_EVENT_MOUSE_MOTION) {
                if (e.motion.state & SDL_BUTTON_LEFT) {
                    angleY -= e.motion.xrel * sensitivity;
                    angleX += e.motion.yrel * sensitivity;
                }
            }
        }

        // Rotation triggers (if no rotation in progress)
        if (!rotating) {
            if (keys[SDLK_U]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = 1;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_Y]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = 1;  rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_I]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = 0;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_O]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = 0;  rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_K]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = -1; rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_P]) { rotating = true; rotatingAxis = AX_Y; rotatingLayer = -1; rotatingDirection = -1; rotateElapsed = 0.0f; }

            else if (keys[SDLK_V]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = -1; rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_B]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = -1; rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_F]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = 0;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_G]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = 0;  rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_R]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = 1;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_T]) { rotating = true; rotatingAxis = AX_X; rotatingLayer = 1;  rotatingDirection = -1; rotateElapsed = 0.0f; }

            else if (keys[SDLK_H]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = 1;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_N]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = 1;  rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_Z]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = 0;  rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_X]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = 0;  rotatingDirection = -1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_C]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = -1; rotatingDirection = +1; rotateElapsed = 0.0f; }
            else if (keys[SDLK_Q]) { rotating = true; rotatingAxis = AX_Z; rotatingLayer = -1; rotatingDirection = -1; rotateElapsed = 0.0f; }
        }

        // Camera movement
        float leftRight = ((int)keys[SDLK_D] - (int)keys[SDLK_A]) * cameraSpeed;
        float forwardBackward = ((int)keys[SDLK_S] - (int)keys[SDLK_W]) * cameraSpeed;
        float upDown = ((int)keys[SDLK_SPACE] - (int)keys[SDLK_LSHIFT]) * cameraSpeed;

        rotateX(VRX, angleX);
        rotateY(VRY, angleY);
        matrixMultiply(VR, VRX, VRY);

        cameraPos[0] += VR[0] * leftRight + VR[2] * forwardBackward;
        cameraPos[1] += VR[4] * leftRight + VR[6] * forwardBackward + upDown;
        cameraPos[2] += VR[8] * leftRight + VR[10] * forwardBackward;

        translate(VT, -cameraPos[0], -cameraPos[1], -cameraPos[2]);
        matrixMultiply(view, VR, VT);
        perspective(proj, 1024.0f / 768.0f, 90.0f * PI / 180.0f, 0.1f, 100.0f);

        // Update animation (time-based + easing)
        float currentAngle = 0.0f;
        bool animating = rotating;
        if (rotating) {
            rotateElapsed += dt;
            float t = rotateElapsed / rotateDuration;
            float s = 0.5f - 0.5f * cosf(t * PI);
            currentAngle = rotatingDirection * rotateTarget * s;
            if (t >= 1.0f) {
                int map[6];
                computeFaceMap(map, rotatingAxis, rotatingDirection);
                for (auto& c : cubies) {
                    bool belongs = false;
                    if (rotatingAxis == AX_X) belongs = (c.x == rotatingLayer);
                    else if (rotatingAxis == AX_Y) belongs = (c.y == rotatingLayer);
                    else if (rotatingAxis == AX_Z) belongs = (c.z == rotatingLayer);
                    if (!belongs) continue;
                    float oldFace[6][3];
                    for (int f = 0; f < 6; ++f) {
                        oldFace[f][0] = c.faceColor[f][0];
                        oldFace[f][1] = c.faceColor[f][1];
                        oldFace[f][2] = c.faceColor[f][2];
                    }
                    rotatePosition90(c.x, c.y, c.z, rotatingAxis, rotatingDirection);
                    permuteFaceColors(c.faceColor, oldFace, map);
                }
                rotating = false;
                rotateElapsed = 0.0f;
                animating = false;
                currentAngle = 0.0f;
            }
        }

        // Render
        glClearColor(0.1, 0.1, 0.1, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        // Use main program for plane and cubies (simple color shader)
        glUseProgram(prg);
        glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "viewMatrix"), 1, GL_FALSE, view);
        glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "projMatrix"), 1, GL_FALSE, proj);

        // Cube center (for layer rotations)
        float centerX = globalOffsetX;
        float centerY = 0.0f;
        float centerZ = 0.0f;

        //Draw plane first
        const float planeY = -2.0f; // adjust if spacing changes
        
            float modelPlane[16], Tplane[16], Splane[16];
            matrixIdentity(modelPlane);
            translate(Tplane, centerX, planeY, centerZ);
            scale(Splane, 20.0f, 1.0f, 20.0f);
            matrixMultiply(modelPlane, Tplane, Splane);
            glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "modelMatrix"), 1, GL_FALSE, modelPlane);
            glBindVertexArray(planeVao);
            glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, nullptr);
        

        //Draw projected shadows
        
            float planeEq[4] = { 0.0f, 1.0f, 0.0f, -planeY };
            float shadowMat[16];
            computeShadowMatrix(shadowMat, lightPos, planeEq);

            // Enable blending and configure depth so the shadow mixes with the plane
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

            // Depth: shadow pass always passes, but we don't write depth
            glEnable(GL_DEPTH_TEST);

            glUseProgram(shadowPrg);
            glProgramUniformMatrix4fv(shadowPrg, glGetUniformLocation(shadowPrg, "viewMatrix"), 1, GL_FALSE, view);
            glProgramUniformMatrix4fv(shadowPrg, glGetUniformLocation(shadowPrg, "projMatrix"), 1, GL_FALSE, proj);

            glProgramUniform4f(shadowPrg, glGetUniformLocation(shadowPrg, "shadowColor"), 0.2f, 0.2f, 0.2f, 1.0f);

            glBindVertexArray(vao);

            const float spacing = 0.003f; // small Y bias to avoid exact depth ties
            for (const auto& c0 : cubies) {
                Cubie c = c0;
                float model[16];
                float Tcenter[16], Trel[16], Rmat[16], tmp[16];
                matrixIdentity(model); matrixIdentity(Tcenter); matrixIdentity(Trel);
                matrixIdentity(Rmat); matrixIdentity(tmp);

                float relX = c.x * 1.1f;
                float relY = c.y * 1.1f;
                float relZ = c.z * 1.1f;
                bool belongsToLayer = false;
                if (rotating) belongsToLayer = ((rotatingAxis == AX_X && c.x == rotatingLayer) ||
                    (rotatingAxis == AX_Y && c.y == rotatingLayer) ||
                    (rotatingAxis == AX_Z && c.z == rotatingLayer));

                if (belongsToLayer) {
                    float angleForRender = currentAngle;
                    translate(Tcenter, centerX, centerY, centerZ);
                    translate(Trel, relX, relY, relZ);
                    if (rotatingAxis == AX_Y) rotateY(Rmat, angleForRender);
                    else if (rotatingAxis == AX_X) rotateX(Rmat, angleForRender);
                    else rotateZ(Rmat, angleForRender);
                    matrixMultiply(tmp, Rmat, Trel);
                    matrixMultiply(model, Tcenter, tmp);
                } else {
                    translate(Tcenter, centerX, centerY, centerZ);
                    translate(Trel, relX, relY, relZ);
                    matrixMultiply(model, Tcenter, Trel);
                }

                float shadowModel[16];
                matrixMultiply(shadowModel, shadowMat, model);

                // Slightly push out from the plane to avoid exact ties (column-major index 13)
                shadowModel[13] += spacing;

                glProgramUniformMatrix4fv(shadowPrg, glGetUniformLocation(shadowPrg, "modelMatrix"), 1, GL_FALSE, shadowModel);
                glDrawElements(GL_TRIANGLES, sizeof(cubeIndices) / sizeof(GLuint), GL_UNSIGNED_INT, nullptr);
            }

            // Restore GL state
            glDisable(GL_BLEND);
        
        // --- end shadows ---

        // --- Draw cubies normally ---
        glUseProgram(prg);
        glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "viewMatrix"), 1, GL_FALSE, view);
        glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "projMatrix"), 1, GL_FALSE, proj);
        glBindVertexArray(vao);

        for (const auto& c0 : cubies) {
            Cubie c = c0;
            Vertex localVertices[24];
            memcpy(localVertices, cubeVertices, sizeof(cubeVertices));

            for (int f = 0; f < 6; ++f) {
                for (int v = 0; v < 4; ++v) {
                    int vidx = f * 4 + v;
                    localVertices[vidx].color[0] = c.faceColor[f][0];
                    localVertices[vidx].color[1] = c.faceColor[f][1];
                    localVertices[vidx].color[2] = c.faceColor[f][2];
                }
            }

            float gray[3] = { 0.3f, 0.3f, 0.3f };
            if (c.x != 1)  for (int i = 12; i < 16; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));
            if (c.x != -1) for (int i = 8; i < 12; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));
            if (c.y != 1)  for (int i = 16; i < 20; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));
            if (c.y != -1) for (int i = 20; i < 24; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));
            if (c.z != 1)  for (int i = 0; i < 4; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));
            if (c.z != -1) for (int i = 4; i < 8; ++i) memcpy(localVertices[i].color, gray, sizeof(gray));

            glNamedBufferSubData(vbo, 0, sizeof(localVertices), localVertices);

            float model[16];
            float Tcenter[16], Trel[16], Rmat[16], tmp[16];
            matrixIdentity(model);
            matrixIdentity(Tcenter);
            matrixIdentity(Trel);
            matrixIdentity(Rmat);
            matrixIdentity(tmp);

            float relX = c.x * 1.1f;
            float relY = c.y * 1.1f;
            float relZ = c.z * 1.1f;

            bool belongsToLayer = false;
            if (rotating) belongsToLayer = ((rotatingAxis == AX_X && c.x == rotatingLayer) ||
                (rotatingAxis == AX_Y && c.y == rotatingLayer) ||
                (rotatingAxis == AX_Z && c.z == rotatingLayer));
            if (belongsToLayer) {
                float angleForRender = currentAngle;
                translate(Tcenter, centerX, centerY, centerZ);
                translate(Trel, relX, relY, relZ);
                if (rotatingAxis == AX_Y) rotateY(Rmat, angleForRender);
                else if (rotatingAxis == AX_X) rotateX(Rmat, angleForRender);
                else rotateZ(Rmat, angleForRender);
                matrixMultiply(tmp, Rmat, Trel);
                matrixMultiply(model, Tcenter, tmp);
            }
            else {
                translate(Tcenter, centerX, centerY, centerZ);
                translate(Trel, relX, relY, relZ);
                matrixMultiply(model, Tcenter, Trel);
            }

            glProgramUniformMatrix4fv(prg, glGetUniformLocation(prg, "modelMatrix"), 1, GL_FALSE, model);
            glDrawElements(GL_TRIANGLES, sizeof(cubeIndices) / sizeof(GLuint), GL_UNSIGNED_INT, nullptr);
        }

        SDL_GL_SwapWindow(window);
    }

    SDL_GL_DestroyContext(ctx);
    SDL_DestroyWindow(window);
    return 0;
}