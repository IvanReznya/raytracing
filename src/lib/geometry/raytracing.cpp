#include "geometry/raytracing.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <thread>

namespace geometry {
namespace {
constexpr double pi = 3.14159265358979323846;
constexpr double epsilon = 1e-5;
bool finite(Vec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
double component(Vec3 v, int axis) {
    return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
}
Vec3 axisVector(int axis, double sign) {
    return axis == 0 ? Vec3{sign, 0, 0} : axis == 1 ? Vec3{0, sign, 0} : Vec3{0, 0, sign};
}
Vec3 background(Vec3 direction) {
    double t = std::clamp(0.5 * (normalized(direction).y + 1), 0., 1.);
    return Vec3{0.065, 0.09, 0.15} * (1 - t) + Vec3{0.32, 0.47, 0.7} * t;
}
void validate(const Scene &scene, const Camera &camera, const RenderSettings &s) {
    if (s.width < 1 || s.height < 1 || s.width > 4096 || s.height > 4096 || s.samples < 1 ||
        s.samples > 4 || s.maxDepth < 0 || s.maxDepth > 8 || s.threads < 0 || s.threads > 32 ||
        !std::isfinite(s.exposure) || s.exposure < 0 || s.exposure > 10)
        throw std::invalid_argument("Неверные параметры изображения");
    if (!finite(camera.target) || !std::isfinite(camera.yaw) || !std::isfinite(camera.pitch) ||
        !std::isfinite(camera.distance) || camera.distance <= 0 ||
        !std::isfinite(camera.verticalFov) || camera.verticalFov <= 1 || camera.verticalFov >= 175)
        throw std::invalid_argument("Неверные параметры камеры");
    if (!std::isfinite(scene.ambient) || scene.ambient < 0)
        throw std::invalid_argument("Неверная фоновая освещённость");
    for (const auto &o : scene.objects) {
        if (!finite(o.center) || !finite(o.material.albedo) ||
            !std::isfinite(o.material.reflectivity) || o.material.reflectivity < 0 ||
            o.material.reflectivity > 1 || o.material.albedo.x < 0 || o.material.albedo.y < 0 ||
            o.material.albedo.z < 0)
            throw std::invalid_argument("Неверный материал или положение объекта");
        if (o.shape == Shape::Sphere && (!std::isfinite(o.radius) || o.radius <= 0))
            throw std::invalid_argument("Радиус должен быть положительным");
        if (o.shape == Shape::Box &&
            (!finite(o.halfSize) || o.halfSize.x <= 0 || o.halfSize.y <= 0 || o.halfSize.z <= 0))
            throw std::invalid_argument("Размеры куба должны быть положительными");
        if (o.shape == Shape::Plane && (!finite(o.planeNormal) || length(o.planeNormal) < epsilon))
            throw std::invalid_argument("Нулевая нормаль плоскости");
    }
    for (auto light : scene.lights)
        if (!finite(light.position) || !finite(light.color) || light.color.x < 0 ||
            light.color.y < 0 || light.color.z < 0 || !std::isfinite(light.intensity) ||
            light.intensity < 0)
            throw std::invalid_argument("Неверные параметры источника света");
}
} // namespace
Vec3 operator+(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
Vec3 operator-(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
Vec3 operator-(Vec3 a) {
    return {-a.x, -a.y, -a.z};
}
Vec3 operator*(Vec3 a, double t) {
    return {a.x * t, a.y * t, a.z * t};
}
Vec3 operator*(double t, Vec3 a) {
    return a * t;
}
Vec3 operator/(Vec3 a, double t) {
    return a * (1 / t);
}
Vec3 multiply(Vec3 a, Vec3 b) {
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
double dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(Vec3 a) {
    return std::hypot(a.x, a.y, a.z);
}
Vec3 normalized(Vec3 a) {
    double size = length(a);
    if (!std::isfinite(size) || size == 0)
        throw std::invalid_argument("Нулевой или неконечный вектор");
    return a / size;
}
Vec3 reflected(Vec3 d, Vec3 n) {
    return d - n * (2 * dot(d, n));
}
Scene demoScene() {
    Scene scene;
    Object floor;
    floor.shape = Shape::Plane;
    floor.center = {0, 0, 0};
    floor.material = {{0.72, 0.76, 0.82}, 0.26, true};
    Object sphere;
    sphere.shape = Shape::Sphere;
    sphere.center = {-1.25, 0.95, 0.2};
    sphere.radius = 0.95;
    sphere.material = {{0.82, 0.14, 0.08}, 0.4, false};
    Object cube;
    cube.shape = Shape::Box;
    cube.center = {1.25, 0.8, -0.25};
    cube.halfSize = {0.8, 0.8, 0.8};
    cube.material = {{0.08, 0.38, 0.82}, 0.22, false};
    scene.objects = {floor, sphere, cube};
    scene.lights = {Light{}};
    return scene;
}
Hit nearestHit(const Scene &scene, const Ray &ray, double minimum, double maximum) {
    Hit best;
    best.distance = maximum;
    for (size_t index = 0; index < scene.objects.size(); ++index) {
        const auto &o = scene.objects[index];
        double t = std::numeric_limits<double>::infinity();
        Vec3 normal;
        if (o.shape == Shape::Sphere) {
            auto offset = ray.origin - o.center;
            double a = dot(ray.direction, ray.direction);
            if (a == 0)
                continue;
            double halfB = dot(offset, ray.direction),
                   c = dot(offset, offset) - o.radius * o.radius;
            double discriminant = halfB * halfB - a * c;
            if (discriminant < 0)
                continue;
            double root = std::sqrt(discriminant);
            t = (-halfB - root) / a;
            if (t < minimum)
                t = (-halfB + root) / a;
            if (t < minimum || t >= best.distance)
                continue;
            normal = normalized(ray.origin + ray.direction * t - o.center);
        } else if (o.shape == Shape::Plane) {
            auto n = normalized(o.planeNormal);
            double denominator = dot(n, ray.direction);
            if (std::abs(denominator) < 1e-12)
                continue;
            t = dot(o.center - ray.origin, n) / denominator;
            normal = n;
        } else {
            // Метод плит: пересекаем интервалы входа/выхода по X, Y и Z.
            double entry = -std::numeric_limits<double>::infinity(),
                   exit = std::numeric_limits<double>::infinity();
            Vec3 entryNormal, exitNormal;
            bool missed = false;
            for (int axis = 0; axis < 3; ++axis) {
                double origin = component(ray.origin, axis),
                       direction = component(ray.direction, axis);
                double lo = component(o.center - o.halfSize, axis),
                       hi = component(o.center + o.halfSize, axis);
                if (std::abs(direction) < 1e-12) {
                    if (origin < lo || origin > hi) {
                        missed = true;
                        break;
                    }
                    continue;
                }
                double near = (lo - origin) / direction, far = (hi - origin) / direction;
                auto nearNormal = axisVector(axis, -1), farNormal = axisVector(axis, 1);
                if (near > far) {
                    std::swap(near, far);
                    std::swap(nearNormal, farNormal);
                }
                if (near > entry) {
                    entry = near;
                    entryNormal = nearNormal;
                }
                if (far < exit) {
                    exit = far;
                    exitNormal = farNormal;
                }
                if (entry > exit) {
                    missed = true;
                    break;
                }
            }
            if (missed)
                continue;
            t = entry >= minimum ? entry : exit;
            normal = entry >= minimum ? entryNormal : exitNormal;
        }
        if (!std::isfinite(t) || t < minimum || t >= best.distance)
            continue;
        best = {true,
                t,
                ray.origin + ray.direction * t,
                dot(normal, ray.direction) < 0 ? normal : -normal,
                o.material,
                index};
        if (o.material.checker) {
            double parity =
                std::fmod(std::floor(best.point.x), 2) + std::fmod(std::floor(best.point.z), 2);
            if (std::abs(std::fmod(parity, 2)) > 0.5)
                best.material.albedo = best.material.albedo * 0.3;
        }
    }
    return best;
}
bool inShadow(const Scene &scene, Vec3 point, Vec3 normal, const Light &light) {
    auto origin = point + normal * epsilon;
    auto toLight = light.position - origin;
    double distance = length(toLight);
    if (distance <= epsilon)
        return false;
    return nearestHit(scene, {origin, toLight / distance}, epsilon, distance - epsilon).found;
}
Vec3 cameraPosition(const Camera &c) {
    return c.target + Vec3{std::sin(c.yaw) * std::cos(c.pitch), std::sin(c.pitch),
                           std::cos(c.yaw) * std::cos(c.pitch)} *
                          c.distance;
}
Ray cameraRay(const Camera &camera, double x, double y, int width, int height) {
    if (width < 1 || height < 1)
        throw std::invalid_argument("Пустое изображение");
    auto origin = cameraPosition(camera), forward = normalized(camera.target - origin);
    auto reference = std::abs(forward.y) > 0.999 ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
    auto right = normalized(cross(forward, reference)), up = cross(right, forward);
    double halfHeight = std::tan(camera.verticalFov * pi / 360), aspect = double(width) / height;
    double sx = (2 * x / width - 1) * aspect * halfHeight, sy = (1 - 2 * y / height) * halfHeight;
    return {origin, normalized(forward + right * sx + up * sy)};
}
Vec3 traceRay(const Scene &scene, const Ray &ray, const RenderSettings &settings, int depth) {
    auto hit = nearestHit(scene, ray);
    if (!hit.found)
        return background(ray.direction);
    Vec3 color = hit.material.albedo * scene.ambient;
    auto view = -normalized(ray.direction);
    for (auto light : scene.lights) {
        auto difference = light.position - hit.point;
        double distance = length(difference);
        if (distance <= epsilon)
            continue;
        auto direction = difference / distance;
        double lambert = std::max(0., dot(hit.normal, direction));
        if (lambert == 0 || (settings.shadows && inShadow(scene, hit.point, hit.normal, light)))
            continue;
        double falloff = light.intensity / std::max(0.1, distance * distance);
        color = color + multiply(hit.material.albedo, light.color) * (lambert * falloff);
        auto halfway = direction + view;
        if (length(halfway) > epsilon) {
            double shine = 0.16 * std::pow(std::max(0., dot(hit.normal, normalized(halfway))), 64);
            color = color + light.color * (shine * falloff);
        }
    }
    if (settings.reflections && depth < settings.maxDepth && hit.material.reflectivity > 0) {
        auto direction = normalized(reflected(normalized(ray.direction), hit.normal));
        Vec3 bounce =
            traceRay(scene, {hit.point + hit.normal * epsilon, direction}, settings, depth + 1);
        double reflection = hit.material.reflectivity;
        color = color * (1 - reflection) + bounce * reflection;
    }
    return color;
}
Raster render(const Scene &scene, const Camera &camera, const RenderSettings &settings,
              const std::atomic<bool> *cancel) {
    validate(scene, camera, settings);
    if (cancel && cancel->load())
        return {};
    Raster image{settings.width, settings.height,
                 std::vector<std::uint8_t>(size_t(settings.width) * settings.height * 3)};
    std::atomic<int> nextRow{0};
    auto work = [&]() {
        for (;;) {
            if (cancel && cancel->load())
                return;
            int y = nextRow.fetch_add(1);
            if (y >= settings.height)
                return;
            for (int x = 0; x < settings.width; ++x) {
                if (cancel && cancel->load())
                    return;
                Vec3 sum;
                for (int sy = 0; sy < settings.samples; ++sy)
                    for (int sx = 0; sx < settings.samples; ++sx) {
                        double px = x + (sx + 0.5) / settings.samples,
                               py = y + (sy + 0.5) / settings.samples;
                        sum = sum +
                              traceRay(scene,
                                       cameraRay(camera, px, py, settings.width, settings.height),
                                       settings);
                    }
                sum = sum / double(settings.samples * settings.samples);
                size_t base = (size_t(y) * settings.width + x) * 3;
                for (int channel = 0; channel < 3; ++channel) {
                    double linear = std::max(0., component(sum, channel)) * settings.exposure;
                    double mapped = std::pow(1 - std::exp(-linear), 1 / 2.2);
                    image.rgb[base + size_t(channel)] =
                        std::uint8_t(std::clamp(std::lround(mapped * 255), 0L, 255L));
                }
            }
        }
    };
    unsigned available = std::max(1U, std::thread::hardware_concurrency());
    int count = settings.threads ? settings.threads : int(std::min(available, 8U));
    count = std::min(count, settings.height);
    // Если создание потока не удалось, уже начатые потоки всё равно нужно присоединить.
    std::vector<std::thread> workers;
    try {
        for (int i = 1; i < count; ++i)
            workers.emplace_back(work);
    } catch (...) {
        for (auto &thread : workers)
            thread.join();
        throw;
    }
    work();
    for (auto &thread : workers)
        thread.join();
    if (cancel && cancel->load())
        return {};
    return image;
}
} // namespace geometry
