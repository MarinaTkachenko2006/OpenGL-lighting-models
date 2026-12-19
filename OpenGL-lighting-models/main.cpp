#include <GL/glew.h>
#include <SFML/Graphics.hpp>
#include <SFML/OpenGL.hpp>
#include <iostream>
#include <vector>
#include <cmath>
#include <cstring>

#include "math3d.h"
#include "objloader.h"

GLuint Program = 0;
GLuint fallbackTexture = 0;

Mesh meshes[5];

const float BASE_SCALE[5] = { 0.7f, 0.005f, 0.08f, 1.0f, 0.3f };

const Vec3 OBJECT_POS[5] = {
    Vec3(0.0f,  0.0f,   0.0f),
    Vec3(-0.3f, 0.395f, -0.1f),
    Vec3(-0.1f, 0.315f,  0.1f),
    Vec3(0.1f,  0.37f,  -0.1f),
    Vec3(0.3f,  0.32f,   0.1f)
};

const Vec3 LIGHT_POS = Vec3(-0.5f, 2.5f, 2.0f);



const char* VertexShaderSource = R"(
#version 330 core
#define VERT_POSITION 0
#define VERT_TEXCOORD 1
#define VERT_NORMAL   2

layout(location = VERT_POSITION) in vec3 position;
layout(location = VERT_TEXCOORD) in vec2 texcoord;
layout(location = VERT_NORMAL)   in vec3 normal;

uniform struct Transform {
    mat4 model;
    mat4 viewProjection;
    mat3 normal;
    vec3 viewPosition;
} transform;

uniform struct PointLight {
    vec4 position;
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    vec3 attenuation;
} light;

out Vertex {
    vec2 texcoord;
    vec3 normal;
    vec3 lightDir;
    vec3 viewDir;
    float distance;
} Vert;

void main(void) {
    // координаты вершины в мировой системе координат
    vec4 vertex = transform.model * vec4(position, 1.0);

    // направление от вершины на источник освещения в мировой СК
    vec4 lightDir = light.position - vertex;

    // перевод в однородные
    gl_Position = transform.viewProjection * vertex;

    // параметры во фрагментный шейдер
    Vert.texcoord = texcoord;
    Vert.normal   = transform.normal * normal;
    Vert.lightDir = vec3(lightDir);
    Vert.viewDir  = transform.viewPosition - vec3(vertex);
    Vert.distance = length(lightDir);
}
)";

const char* FragShaderSource = R"(
#version 330 core
#define FRAG_OUTPUT0 0
layout(location = FRAG_OUTPUT0) out vec4 color;

uniform struct PointLight {
    vec4 position;
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    vec3 attenuation;
} light;

uniform struct Material {
    sampler2D texture;
    vec4 ambient;
    vec4 diffuse;
    vec4 specular;
    vec4 emission;
    float shininess;
} material;

in Vertex {
    vec2 texcoord;
    vec3 normal;
    vec3 lightDir;
    vec3 viewDir;
    float distance;
} Vert;

void main(void) {
    // нормализация после интерполяции
    vec3 normal  = normalize(Vert.normal);
    vec3 lightDir = normalize(Vert.lightDir);
    vec3 viewDir  = normalize(Vert.viewDir);

    // коэффициент затухания
    float attenuation = 1.0 / (light.attenuation[0]
                             + light.attenuation[1] * Vert.distance
                             + light.attenuation[2] * Vert.distance * Vert.distance);

    // собственное свечение материала
    color = material.emission;

    // фоновое освещение
    color += material.ambient * light.ambient * attenuation;

    // рассеянный свет
    float Ndot = max(dot(normal, lightDir), 0.0);
    color += material.diffuse * light.diffuse * Ndot * attenuation;

    // отражённый свет (Фонг)
    float RdotVpow = max(pow(dot(reflect(-lightDir, normal), viewDir),
                             material.shininess), 0.0);
    color += material.specular * light.specular * RdotVpow * attenuation;

    // учёт текстуры
    color *= texture(material.texture, Vert.texcoord);
}
)";



struct Mat4 { float m[16]; };
struct Mat3 { float m[9]; };

Mat4 mat4Identity() {
    Mat4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f; return r;
}

Mat4 mat4Translate(float x, float y, float z) {
    Mat4 r = mat4Identity();
    r.m[12] = x; r.m[13] = y; r.m[14] = z; 
    return r;
}

Mat4 mat4Scale(float s) {
    Mat4 r = mat4Identity();
    r.m[0] = s; r.m[5] = s; r.m[10] = s;
    return r;
}

Mat4 mat4Mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k)
                sum += a.m[k * 4 + row] * b.m[col * 4 + k];
            r.m[col * 4 + row] = sum;
        }
    return r;
}

// Поворот вокруг Y (плоскость XZ), затем вокруг X (плоскость YZ), затем вокруг Z (плоскость XY)
Mat4 mat4RotateY(float a) {
    Mat4 r = mat4Identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[0] = c;  r.m[1] = 0; r.m[2] = -s; r.m[3] = 0;
    r.m[4] = 0;  r.m[5] = 1; r.m[6] = 0;  r.m[7] = 0;
    r.m[8] = s;  r.m[9] = 0; r.m[10] = c;  r.m[11] = 0;
    return r;
}

Mat4 mat4RotateX(float a) {
    Mat4 r = mat4Identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[0] = 1; r.m[1] = 0;  r.m[2] = 0;  r.m[3] = 0;
    r.m[4] = 0; r.m[5] = c;  r.m[6] = s;  r.m[7] = 0;
    r.m[8] = 0; r.m[9] = -s; r.m[10] = c;  r.m[11] = 0;
    return r;
}

Mat4 mat4RotateZ(float a) {
    Mat4 r = mat4Identity();
    float c = std::cos(a), s = std::sin(a);
    r.m[0] = c; r.m[1] = s;  r.m[2] = 0; r.m[3] = 0;
    r.m[4] = -s;r.m[5] = c;  r.m[6] = 0; r.m[7] = 0;
    r.m[8] = 0; r.m[9] = 0;  r.m[10] = 1; r.m[11] = 0;
    return r;
}

Mat3 mat3FromMat4(const Mat4& a) {
    Mat3 r{};
    r.m[0] = a.m[0]; r.m[1] = a.m[1]; r.m[2] = a.m[2];
    r.m[3] = a.m[4]; r.m[4] = a.m[5]; r.m[5] = a.m[6];
    r.m[6] = a.m[8]; r.m[7] = a.m[9]; r.m[8] = a.m[10];
    return r;
}

Mat3 mat3InverseTranspose(const Mat3& a) {
    float a00 = a.m[0], a10 = a.m[1], a20 = a.m[2];
    float a01 = a.m[3], a11 = a.m[4], a21 = a.m[5];
    float a02 = a.m[6], a12 = a.m[7], a22 = a.m[8];

    float det = a00 * (a11 * a22 - a21 * a12)
        - a01 * (a10 * a22 - a20 * a12)
        + a02 * (a10 * a21 - a20 * a11);
    if (std::fabs(det) < 1e-8f) {
        return a;
    }
    float inv = 1.0f / det;


    float i00 = (a11 * a22 - a21 * a12) * inv;
    float i01 = (a02 * a21 - a01 * a22) * inv;
    float i02 = (a01 * a12 - a02 * a11) * inv;

    float i10 = (a20 * a12 - a10 * a22) * inv;
    float i11 = (a00 * a22 - a02 * a20) * inv;
    float i12 = (a02 * a10 - a00 * a12) * inv;

    float i20 = (a10 * a21 - a20 * a11) * inv;
    float i21 = (a01 * a20 - a00 * a21) * inv;
    float i22 = (a00 * a11 - a01 * a10) * inv;

    
    Mat3 r{};
    r.m[0] = i00; r.m[1] = i01; r.m[2] = i02; 
    r.m[3] = i10; r.m[4] = i11; r.m[5] = i12;
    r.m[6] = i20; r.m[7] = i21; r.m[8] = i22;
    return r;
}


Mat4 mat4Perspective(float fovY, float aspect, float zNear, float zFar) {
    Mat4 r{};
    float f = 1.0f / std::tan(fovY * 0.5f);
    r.m[0] = f / aspect;
    r.m[5] = f;
    r.m[10] = (zFar + zNear) / (zNear - zFar);
    r.m[11] = -1.0f;
    r.m[14] = (2.0f * zFar * zNear) / (zNear - zFar);
    return r;
}


Mat4 mat4LookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
    Vec3 f = { target.x - eye.x, target.y - eye.y, target.z - eye.z };
    float fl = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
    if (fl > 1e-8f) { f.x /= fl; f.y /= fl; f.z /= fl; }


    Vec3 s = { f.y * up.z - f.z * up.y,
               f.z * up.x - f.x * up.z,
               f.x * up.y - f.y * up.x };
    float sl = std::sqrt(s.x * s.x + s.y * s.y + s.z * s.z);
    if (sl > 1e-8f) { s.x /= sl; s.y /= sl; s.z /= sl; }

    Vec3 u = { s.y * f.z - s.z * f.y,
               s.z * f.x - s.x * f.z,
               s.x * f.y - s.y * f.x };

    Mat4 r = mat4Identity();

    r.m[0] = s.x; r.m[1] = u.x; r.m[2] = -f.x; r.m[3] = 0;
    r.m[4] = s.y; r.m[5] = u.y; r.m[6] = -f.y; r.m[7] = 0;
    r.m[8] = s.z; r.m[9] = u.z; r.m[10] = -f.z; r.m[11] = 0;
    r.m[12] = -(s.x * eye.x + s.y * eye.y + s.z * eye.z);
    r.m[13] = -(u.x * eye.x + u.y * eye.y + u.z * eye.z);
    r.m[14] = (f.x * eye.x + f.y * eye.y + f.z * eye.z);
    r.m[15] = 1.0f;
    return r;
}

Vec3 rotatePointY(const float rot[9], const Vec3& v) {
    Vec3 r;
    r.x = rot[0] * v.x + rot[3] * v.y + rot[6] * v.z;
    r.y = rot[1] * v.x + rot[4] * v.y + rot[7] * v.z;
    r.z = rot[2] * v.x + rot[5] * v.y + rot[8] * v.z;
    return r;
}

void ShaderLog(GLuint shader) {
    int len = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &len);
    if (len > 1) {
        std::vector<char> log(len);
        int written = 0;
        glGetShaderInfoLog(shader, len, &written, log.data());
        std::cout << "InfoLog: " << log.data() << std::endl;
    }
}

const char* getGLErrorString(GLenum error) {
    switch (error) {
    case GL_NO_ERROR:                      return "GL_NO_ERROR";
    case GL_INVALID_ENUM:                  return "GL_INVALID_ENUM";
    case GL_INVALID_VALUE:                 return "GL_INVALID_VALUE";
    case GL_INVALID_OPERATION:             return "GL_INVALID_OPERATION";
    case GL_INVALID_FRAMEBUFFER_OPERATION: return "GL_INVALID_FRAMEBUFFER_OPERATION";
    case GL_OUT_OF_MEMORY:                 return "GL_OUT_OF_MEMORY";
    default:                               return "Unknown OpenGL error";
    }
}

void checkOpenGLerror() {
    GLenum err = glGetError();
    if (err != GL_NO_ERROR) {
        std::cerr << "[OpenGL Error] " << getGLErrorString(err)
            << " (0x" << std::hex << err << std::dec << ")" << std::endl;
    }
}

GLuint createCheckerTexture(int size = 64) {
    std::vector<unsigned char> data(size * size * 3);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            bool c = ((x / 8) ^ (y / 8)) & 1;
            unsigned char v = c ? 220 : 40;
            int idx = (y * size + x) * 3;
            data[idx + 0] = v;
            data[idx + 1] = v;
            data[idx + 2] = v;
        }

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, size, size, 0,
        GL_RGB, GL_UNSIGNED_BYTE, data.data());
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);
    return tex;
}


void InitShader() {
    GLuint vShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vShader, 1, &VertexShaderSource, NULL);
    glCompileShader(vShader);
    std::cout << "vertex shader\n";
    ShaderLog(vShader);

    GLuint fShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fShader, 1, &FragShaderSource, NULL);
    glCompileShader(fShader);
    std::cout << "fragment shader\n";
    ShaderLog(fShader);

    Program = glCreateProgram();
    glAttachShader(Program, vShader);
    glAttachShader(Program, fShader);
    glLinkProgram(Program);

    int link_ok;
    glGetProgramiv(Program, GL_LINK_STATUS, &link_ok);
    if (!link_ok) {
        std::cout << "error link program\n";
        return;
    }

    checkOpenGLerror();
}


void Init() {
    InitShader();

    const char* paths[5] = {
        "models/obj1/model.obj",
        "models/obj2/model.obj",
        "models/obj3/model.obj",
        "models/obj4/model.obj",
        "models/obj5/model.obj"
    };
    const char* dirs[5] = {
        "models/obj1", "models/obj2", "models/obj3",
        "models/obj4", "models/obj5"
    };

    for (int i = 0; i < 5; ++i) {
        meshes[i] = loadOBJ(paths[i], dirs[i]);
        for (auto& sm : meshes[i].submeshes)
            setupSubMesh(sm);
    }

    fallbackTexture = createCheckerTexture();

    glEnable(GL_DEPTH_TEST);
    checkOpenGLerror();
}


void drawMesh(const Mesh& mesh,
    const Mat4& model, const Mat4& viewProjection,
    const Vec3& viewPosition,
    const Vec3& lightPos, const Vec3& tint,
    float aspect)
{
    Mat3 normalMat = mat3InverseTranspose(mat3FromMat4(model));

    glUniformMatrix4fv(glGetUniformLocation(Program, "transform.model"),
        1, GL_FALSE, model.m);
    glUniformMatrix4fv(glGetUniformLocation(Program, "transform.viewProjection"),
        1, GL_FALSE, viewProjection.m);
    glUniformMatrix3fv(glGetUniformLocation(Program, "transform.normal"),
        1, GL_FALSE, normalMat.m);
    glUniform3f(glGetUniformLocation(Program, "transform.viewPosition"),
        viewPosition.x, viewPosition.y, viewPosition.z);

    glUniform4f(glGetUniformLocation(Program, "light.position"),
        lightPos.x, lightPos.y, lightPos.z, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "light.ambient"), 0.20f, 0.20f, 0.20f, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "light.diffuse"), 1.00f, 1.00f, 1.00f, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "light.specular"), 1.00f, 1.00f, 1.00f, 1.0f);
    glUniform3f(glGetUniformLocation(Program, "light.attenuation"),
        1.0f, 0.09f, 0.032f);

    glUniform4f(glGetUniformLocation(Program, "material.ambient"),
        tint.x * 0.3f, tint.y * 0.3f, tint.z * 0.3f, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "material.diffuse"),
        tint.x, tint.y, tint.z, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "material.specular"),
        1.0f, 1.0f, 1.0f, 1.0f);
    glUniform4f(glGetUniformLocation(Program, "material.emission"),
        0.0f, 0.0f, 0.0f, 1.0f);
    glUniform1f(glGetUniformLocation(Program, "material.shininess"), 64.0f);

    for (const SubMesh& sm : mesh.submeshes) {
        if (sm.count == 0) continue;

        glActiveTexture(GL_TEXTURE0);
        if (sm.texture != 0)
            glBindTexture(GL_TEXTURE_2D, sm.texture);
        else
            glBindTexture(GL_TEXTURE_2D, fallbackTexture);
        glUniform1i(glGetUniformLocation(Program, "material.texture"), 0);

        glBindVertexArray(sm.VAO);
        glDrawArrays(GL_TRIANGLES, 0, sm.count);
        glBindVertexArray(0);
    }
}

void Draw(int width, int height) {
    glUseProgram(Program);

    const float DEG = 3.14159265f / 180.0f;

    Vec3 eye = { 0.0f, 0.0f, 2.5f };
    Vec3 target = { 0.0f, 0.0f, 0.0f };
    Vec3 up = { 0.0f, 1.0f, 0.0f };
    Mat4 view = mat4LookAt(eye, target, up);

    float aspect = (height > 0) ? (float)width / (float)height : 1.0f;
    Mat4 proj = mat4Perspective(45.0f * DEG, aspect, 0.1f, 100.0f);
    Mat4 viewProj = mat4Mul(proj, view);


    Mat4 sceneRot = mat4Mul(mat4RotateX(45.0f * DEG),
        mat4RotateY(45.0f * DEG));

    Mat3 rot3 = mat3FromMat4(sceneRot);
    Vec3 lightPos;
    lightPos.x = rot3.m[0] * LIGHT_POS.x + rot3.m[3] * LIGHT_POS.y + rot3.m[6] * LIGHT_POS.z;
    lightPos.y = rot3.m[1] * LIGHT_POS.x + rot3.m[4] * LIGHT_POS.y + rot3.m[7] * LIGHT_POS.z;
    lightPos.z = rot3.m[2] * LIGHT_POS.x + rot3.m[5] * LIGHT_POS.y + rot3.m[8] * LIGHT_POS.z;

    const Vec3 tints[5] = {
        Vec3(1.0f, 0.6f, 0.6f),
        Vec3(0.6f, 1.0f, 0.6f),
        Vec3(0.6f, 0.6f, 1.0f),
        Vec3(1.0f, 1.0f, 0.6f),
        Vec3(1.0f, 0.6f, 1.0f)
    };

    for (int i = 0; i < 5; ++i) {
        Mat4 model = mat4Mul(sceneRot,
            mat4Mul(mat4Translate(OBJECT_POS[i].x,
                OBJECT_POS[i].y,
                OBJECT_POS[i].z),
                mat4Scale(BASE_SCALE[i])));

        drawMesh(meshes[i], model, viewProj, eye, lightPos, tints[i], aspect);
    }

    glUseProgram(0);
    checkOpenGLerror();
}


void Release() {
    glUseProgram(0);
    glDeleteProgram(Program);
    for (int i = 0; i < 5; ++i)
        releaseMesh(meshes[i]);
    if (fallbackTexture) glDeleteTextures(1, &fallbackTexture);
}


int main() {
    sf::ContextSettings settings;
    settings.depthBits = 24;

    sf::Window window(
        sf::VideoMode({ 800, 600 }),
        "OpenGL OBJ + MTL + Phong point light (lecture, mat4)",
        sf::Style::Default,
        sf::State::Windowed,
        settings
    );

    window.setVerticalSyncEnabled(true);
    window.setActive(true);
    glewInit();

    Init();

    while (window.isOpen()) {
        while (const std::optional event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>())
                window.close();
            else if (const auto* resized = event->getIf<sf::Event::Resized>())
                glViewport(0, 0, resized->size.x, resized->size.y);
        }

        auto sz = window.getSize();
        glClearColor(0.2f, 0.2f, 0.2f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        Draw((int)sz.x, (int)sz.y);
        window.display();
    }

    Release();
    return 0;
}