#pragma once
#include <atomic>
#include <cstdint>
#include <limits>
#include <vector>

namespace geometry {
struct Vec3 {
    double x = 0, y = 0, z = 0;
};
Vec3 operator+(Vec3 a, Vec3 b);
Vec3 operator-(Vec3 a, Vec3 b);
Vec3 operator-(Vec3 a);
Vec3 operator*(Vec3 a, double scale);
Vec3 operator*(double scale, Vec3 a);
Vec3 operator/(Vec3 a, double scale);
Vec3 multiply(Vec3 a, Vec3 b);
double dot(Vec3 a, Vec3 b);
Vec3 cross(Vec3 a, Vec3 b);
double length(Vec3 a);
Vec3 normalized(Vec3 a);
Vec3 reflected(Vec3 direction, Vec3 normal);

struct Ray {
    Vec3 origin, direction;
};
struct Material {
    Vec3 albedo{0.7, 0.7, 0.7};
    double reflectivity = 0;
    bool checker = false;
};
enum class Shape { Sphere, Plane, Box };
struct Object {
    Shape shape = Shape::Sphere;
    Vec3 center{};
    double radius = 1;
    Vec3 halfSize{1, 1, 1};
    Vec3 planeNormal{0, 1, 0};
    Material material;
};
struct Light {
    Vec3 position{-3, 6, 4};
    Vec3 color{1, 1, 1};
    double intensity = 65;
};
struct Scene {
    std::vector<Object> objects;
    std::vector<Light> lights;
    double ambient = 0.055;
};
struct Camera {
    Vec3 target{0, 0.8, 0};
    double yaw = 0.38, pitch = 0.24, distance = 7.2, verticalFov = 45;
};
struct RenderSettings {
    int width = 640, height = 416, samples = 1, maxDepth = 4, threads = 0;
    bool shadows = true, reflections = true;
    double exposure = 1;
};
struct Hit {
    bool found = false;
    double distance = std::numeric_limits<double>::infinity();
    Vec3 point{}, normal{}; // Нормаль направлена против падающего луча.
    Material material;
    std::size_t objectIndex = 0;
};
struct Raster {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgb;
};
Scene demoScene();
Hit nearestHit(const Scene &, const Ray &, double minimum = 1e-5,
               double maximum = std::numeric_limits<double>::infinity());
bool inShadow(const Scene &, Vec3 point, Vec3 normal, const Light &);
Vec3 cameraPosition(const Camera &);
Ray cameraRay(const Camera &, double pixelX, double pixelY, int width, int height);
Vec3 traceRay(const Scene &, const Ray &, const RenderSettings &, int depth = 0);
// Пустой результат означает отмену. Математика и рендер не используют Qt.
Raster render(const Scene &, const Camera &, const RenderSettings &,
              const std::atomic<bool> *cancel = nullptr);
} // namespace geometry
