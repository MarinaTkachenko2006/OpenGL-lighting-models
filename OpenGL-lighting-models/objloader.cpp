#include "objloader.h"
#include <SFML/Graphics/Image.hpp>
#include <iostream>
#include <fstream>
#include <sstream>
#include <cstddef>
#include <algorithm>
#include <cmath>

// Извлечь путь к текстуре из строки map_Kd / map_Ka
static std::string extractMapPath(const std::string& line) {
    std::istringstream ss(line);
    std::string keyword;
    ss >> keyword;
    std::string rest;
    std::getline(ss, rest);
    size_t start = rest.find_first_not_of(" \t");
    if (start == std::string::npos) return "";
    rest = rest.substr(start);

    std::istringstream rs(rest);
    std::string tok, last;
    while (rs >> tok) last = tok;
    return last;
}

// Парсер MTL
std::unordered_map<std::string, MaterialInfo>
loadMTL(const std::string& filename) {
    std::unordered_map<std::string, MaterialInfo> materials;
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Не удалось открыть MTL: " << filename << std::endl;
        return materials;
    }

    std::string line;
    std::string current;
    while (std::getline(file, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        if (line.empty()) continue;

        std::istringstream ss(line);
        std::string prefix;
        ss >> prefix;

        if (prefix == "newmtl") {
            ss >> current;
            materials[current] = MaterialInfo{};
        }
        else if (prefix == "map_Kd" && !current.empty()) {
            materials[current].diffuseMap = extractMapPath(line);
        }
        else if (prefix == "map_Ka" && !current.empty()
            && materials[current].diffuseMap.empty()) {
            materials[current].diffuseMap = extractMapPath(line);
        }
    }

    std::cout << "MTL " << filename << ": материалов = "
        << materials.size() << std::endl;
    return materials;
}


// Загрузка текстуры через SFML
GLuint loadTextureFromFile(const std::string& path) {
    sf::Image img;
    if (!img.loadFromFile(path)) {
        std::cerr << "[TEX] НЕ загружена: '" << path << "'" << std::endl;
        return 0;
    }

    img.flipVertically();

    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
        (GLsizei)img.getSize().x, (GLsizei)img.getSize().y, 0,
        GL_RGBA, GL_UNSIGNED_BYTE, img.getPixelsPtr());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glBindTexture(GL_TEXTURE_2D, 0);

    std::cout << "[TEX] Загружена: '" << path << "'" << std::endl;
    return tex;
}

// Загрузчик OBJ с MTL и центрированием
Mesh loadOBJ(const std::string& filename,
    const std::string& baseDir) {
    Mesh mesh;
    std::ifstream file(filename);
    if (!file.is_open()) {
        std::cerr << "Не удалось открыть OBJ: " << filename << std::endl;
        return mesh;
    }

    std::vector<Vec3> positions;
    std::vector<Vec2> texcoords;
    std::vector<Vec3> normals;

    std::unordered_map<std::string, MaterialInfo> materials;
    std::unordered_map<std::string, SubMesh> submeshesByMat;
    std::string currentMaterial = "default";

    auto getSubMesh = [&](const std::string& mat) -> SubMesh& {
        auto it = submeshesByMat.find(mat);
        if (it == submeshesByMat.end()) {
            SubMesh sm;
            sm.materialName = mat;
            it = submeshesByMat.emplace(mat, std::move(sm)).first;
        }
        return it->second;
        };

    std::string line;
    while (std::getline(file, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        if (line.empty()) continue;

        std::istringstream ss(line);
        std::string prefix;
        ss >> prefix;

        if (prefix == "v") {
            Vec3 p;
            ss >> p.x >> p.y >> p.z;
            positions.push_back(p);
        }
        else if (prefix == "vt") {
            Vec2 t;
            ss >> t.x >> t.y;
            texcoords.push_back(t);
        }
        else if (prefix == "vn") {
            Vec3 n;
            ss >> n.x >> n.y >> n.z;
            normals.push_back(n);
        }
        else if (prefix == "mtllib") {
            std::string mtlFile;
            ss >> mtlFile;
            std::string fullPath = baseDir.empty() ? mtlFile
                : baseDir + "/" + mtlFile;
            auto mtlMats = loadMTL(fullPath);
            materials.insert(mtlMats.begin(), mtlMats.end());
        }
        else if (prefix == "usemtl") {
            ss >> currentMaterial;
        }
        else if (prefix == "f") {
            std::vector<std::string> tokens;
            std::string tok;
            while (ss >> tok) tokens.push_back(tok);

            SubMesh& sm = getSubMesh(currentMaterial);

            for (size_t i = 1; i + 1 < tokens.size(); ++i) {
                std::string tri[3] = { tokens[0], tokens[i], tokens[i + 1] };
                for (int k = 0; k < 3; ++k) {
                    int vIdx = -1, vtIdx = -1, vnIdx = -1;
                    std::string s = tri[k];
                    size_t p1 = s.find('/');
                    if (p1 == std::string::npos) {
                        vIdx = std::stoi(s);
                    }
                    else {
                        vIdx = std::stoi(s.substr(0, p1));
                        size_t p2 = s.find('/', p1 + 1);
                        if (p2 == std::string::npos) {
                            vtIdx = std::stoi(s.substr(p1 + 1));
                        }
                        else {
                            std::string vtStr = s.substr(p1 + 1, p2 - p1 - 1);
                            if (!vtStr.empty()) vtIdx = std::stoi(vtStr);
                            std::string vnStr = s.substr(p2 + 1);
                            if (!vnStr.empty()) vnIdx = std::stoi(vnStr);
                        }
                    }

                    auto resolve = [](int idx, int size) {
                        return idx < 0 ? size + idx : idx - 1;
                        };

                    Vertex v{};
                    Vec3 pos = positions[resolve(vIdx, (int)positions.size())];
                    v.x = pos.x; v.y = pos.y; v.z = pos.z;

                    if (vtIdx != -1 && !texcoords.empty()) {
                        Vec2 uv = texcoords[resolve(vtIdx, (int)texcoords.size())];
                        v.u = uv.x; v.v = uv.y;
                    }
                    else {
                        v.u = 0.0f; v.v = 0.0f;
                    }

                    if (vnIdx != -1 && !normals.empty()) {
                        Vec3 n = normals[resolve(vnIdx, (int)normals.size())];
                        v.nx = n.x; v.ny = n.y; v.nz = n.z;
                    }
                    else {
                        // Нормали полигона посчитаем после сборки треугольников
                        v.nx = 0.0f; v.ny = 0.0f; v.nz = 0.0f;
                    }

                    sm.vertices.push_back(v);
                }
            }
        }
    }

    // Привязка текстур
    for (auto& kv : submeshesByMat) {
        SubMesh& sm = kv.second;
        auto mit = materials.find(sm.materialName);
        if (mit != materials.end() && !mit->second.diffuseMap.empty()) {
            std::string texPath = baseDir.empty()
                ? mit->second.diffuseMap
                : baseDir + "/" + mit->second.diffuseMap;
            sm.texture = loadTextureFromFile(texPath);
        }
        mesh.submeshes.push_back(std::move(sm));
    }

    // Если в OBJ нет vn, освещение всё равно должно учитывать нормали полигонов
    if (normals.empty()) {
        for (auto& sm : mesh.submeshes) {
            for (size_t i = 0; i + 2 < sm.vertices.size(); i += 3) {
                const Vertex& a = sm.vertices[i];
                const Vertex& b = sm.vertices[i + 1];
                const Vertex& c = sm.vertices[i + 2];
                float e1x = b.x - a.x, e1y = b.y - a.y, e1z = b.z - a.z;
                float e2x = c.x - a.x, e2y = c.y - a.y, e2z = c.z - a.z;
                float nx = e1y * e2z - e1z * e2y;
                float ny = e1z * e2x - e1x * e2z;
                float nz = e1x * e2y - e1y * e2x;
                float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                if (len > 1e-8f) {
                    nx /= len; ny /= len; nz /= len;
                }
                else {
                    nx = 0.0f; ny = 1.0f; nz = 0.0f;
                }
                for (int k = 0; k < 3; ++k) {
                    sm.vertices[i + k].nx = nx;
                    sm.vertices[i + k].ny = ny;
                    sm.vertices[i + k].nz = nz;
                }
            }
        }
        std::cout << filename << ": нормали полигонов вычислены по геометрии" << std::endl;
    }

    // Центрирование модели: вычитаем центр, считаем габарит
    Vec3 minV = { 1e9f,  1e9f,  1e9f };
    Vec3 maxV = { -1e9f, -1e9f, -1e9f };
    for (auto& sm : mesh.submeshes)
        for (auto& v : sm.vertices) {
            minV.x = std::min(minV.x, v.x); maxV.x = std::max(maxV.x, v.x);
            minV.y = std::min(minV.y, v.y); maxV.y = std::max(maxV.y, v.y);
            minV.z = std::min(minV.z, v.z); maxV.z = std::max(maxV.z, v.z);
        }

    mesh.center = { (minV.x + maxV.x) * 0.5f,
                    (minV.y + maxV.y) * 0.5f,
                    (minV.z + maxV.z) * 0.5f };
    mesh.extent = std::max({ maxV.x - minV.x,
                             maxV.y - minV.y,
                             maxV.z - minV.z });

    for (auto& sm : mesh.submeshes)
        for (auto& v : sm.vertices) {
            v.x -= mesh.center.x;
            v.y -= mesh.center.y;
            v.z -= mesh.center.z;
        }

    std::cout << filename << ": подмешей = " << mesh.submeshes.size()
        << ", center = (" << mesh.center.x << ", " << mesh.center.y
        << ", " << mesh.center.z << "), extent = " << mesh.extent
        << std::endl;
    return mesh;
}

// Настройка VAO/VBO подмеша
void setupSubMesh(SubMesh& sm) {
    if (sm.vertices.empty()) return;

    glGenVertexArrays(1, &sm.VAO);
    glGenBuffers(1, &sm.VBO);
    glBindVertexArray(sm.VAO);

    glBindBuffer(GL_ARRAY_BUFFER, sm.VBO);
    glBufferData(GL_ARRAY_BUFFER,
        sm.vertices.size() * sizeof(Vertex),
        sm.vertices.data(),
        GL_STATIC_DRAW);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, x));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, u));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE,
        sizeof(Vertex), (void*)offsetof(Vertex, nx));

    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    sm.count = (GLsizei)sm.vertices.size();
}


// Освобождение ресурсов
void releaseMesh(Mesh& mesh) {
    for (auto& sm : mesh.submeshes) {
        if (sm.VBO) glDeleteBuffers(1, &sm.VBO);
        if (sm.VAO) glDeleteVertexArrays(1, &sm.VAO);
        if (sm.texture) glDeleteTextures(1, &sm.texture);
    }
    mesh.submeshes.clear();
}