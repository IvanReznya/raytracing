#include "check.h"
#include "geometry/raytracing.h"
#include <algorithm>
#include <cmath>
#include <numeric>

using namespace geometry;
namespace {
bool close(double a, double b) {
    return std::abs(a - b) < 1e-9;
}
Scene oneObject(Shape shape) {
    Object object;
    object.shape = shape;
    return {{object}, {}, 0};
}
} // namespace
int main() {
    auto sphere = oneObject(Shape::Sphere);
    auto hit = nearestHit(sphere, {{0, 0, 3}, {0, 0, -1}});
    check(hit.found && close(hit.distance, 2) && close(hit.normal.z, 1),
          "sphere front hit and normal");
    hit = nearestHit(sphere, {{0, 0, 0}, {1, 0, 0}});
    check(hit.found && close(hit.distance, 1) && close(hit.normal.x, -1),
          "sphere exit from inside");
    check(!nearestHit(sphere, {{0, 2, 3}, {0, 0, -1}}).found, "sphere miss");
    hit = nearestHit(sphere, {{1, 0, 3}, {0, 0, -1}});
    check(hit.found && close(hit.distance, 3), "sphere tangency");
    hit = nearestHit(sphere, {{0, 0, 3}, {0, 0, -2}});
    check(hit.found && close(hit.distance, 1), "nonunit ray direction");

    auto plane = oneObject(Shape::Plane);
    hit = nearestHit(plane, {{0, 2, 0}, {0, -1, 0}});
    check(hit.found && close(hit.distance, 2) && close(hit.normal.y, 1), "plane hit");
    check(!nearestHit(plane, {{0, 2, 0}, {1, 0, 0}}).found, "parallel plane ray");
    check(!nearestHit(plane, {{0, 2, 0}, {0, 1, 0}}).found, "plane behind camera");

    auto box = oneObject(Shape::Box);
    hit = nearestHit(box, {{3, 0, 0}, {-1, 0, 0}});
    check(hit.found && close(hit.distance, 2) && close(hit.normal.x, 1), "box slab hit");
    hit = nearestHit(box, {{0, 0, 0}, {0, 1, 0}});
    check(hit.found && close(hit.distance, 1), "box exit from inside");
    check(!nearestHit(box, {{3, 2, 0}, {-1, 0, 0}}).found, "box parallel slab miss");
    hit = nearestHit(box, {{1, 1, 3}, {0, 0, -1}});
    check(hit.found && close(hit.distance, 2), "box edge hit");

    Scene occlusion;
    Object blocker;
    blocker.center = {0, 2, 0};
    blocker.radius = .4;
    occlusion.objects = {blocker};
    Light light;
    light.position = {0, 4, 0};
    check(inShadow(occlusion, {0, 0, 0}, {0, 1, 0}, light),
          "object between point and light casts shadow");
    occlusion.objects[0].center = {0, 6, 0};
    check(!inShadow(occlusion, {0, 0, 0}, {0, 1, 0}, light),
          "object behind light does not cast shadow");
    check(!inShadow(plane, {0, 0, 0}, {0, 1, 0}, light), "surface offset avoids self shadow");

    RenderSettings settings;
    settings.reflections = false;
    settings.shadows = false;
    plane.objects[0].material.albedo = {.5, .5, .5};
    light.position = {0, 4, 0};
    light.intensity = 16;
    plane.lights = {light};
    Ray down{{0, 1, 0}, {0, -1, 0}};
    auto bright = traceRay(plane, down, settings);
    plane.lights[0].position = {0, -4, 0};
    auto dark = traceRay(plane, down, settings);
    check(bright.x > dark.x + .4, "Lambert lighting depends on normal and light direction");
    plane.lights.clear();
    plane.objects[0].material.reflectivity = 1;
    settings.reflections = true;
    auto mirror = traceRay(plane, down, settings);
    settings.reflections = false;
    auto matte = traceRay(plane, down, settings);
    check(length(mirror - matte) > .1, "reflected ray samples sky");
    settings.reflections = true;
    settings.maxDepth = 0;
    check(length(traceRay(plane, down, settings) - matte) < 1e-12,
          "reflection recursion depth bound");

    auto scene = demoScene();
    check(scene.objects.size() == 3 && scene.objects[0].shape == Shape::Plane &&
              scene.objects[1].shape == Shape::Sphere && scene.objects[2].shape == Shape::Box,
          "three distinct object types");
    Camera camera;
    auto ray = cameraRay(camera, 32, 24, 64, 48);
    check(length(ray.direction - normalized(camera.target - cameraPosition(camera))) < 1e-12,
          "center camera ray aims at target");
    settings = {};
    settings.width = 64;
    settings.height = 48;
    settings.threads = 1;
    auto image = render(scene, camera, settings);
    check(image.rgb.size() == 64 * 48 * 3, "RGB dimensions");
    settings.threads = 4;
    check(render(scene, camera, settings).rgb == image.rgb, "parallel and serial renders agree");
    settings.shadows = false;
    auto withoutShadow = render(scene, camera, settings);
    check(withoutShadow.rgb != image.rgb, "shadows change demo pixels");
    settings.shadows = true;
    settings.reflections = false;
    check(render(scene, camera, settings).rgb != image.rgb, "reflections change demo pixels");
    settings.reflections = true;
    settings.exposure = 0;
    auto black = render(scene, camera, settings);
    check(std::all_of(black.rgb.begin(), black.rgb.end(), [](auto c) { return c == 0; }),
          "zero brightness is black");
    settings.exposure = .4;
    auto dim = render(scene, camera, settings);
    check(std::accumulate(dim.rgb.begin(), dim.rgb.end(), 0ULL) <
              std::accumulate(image.rgb.begin(), image.rgb.end(), 0ULL),
          "brightness reduces total intensity");
    std::atomic<bool> cancel{true};
    check(render(scene, camera, settings, &cancel).rgb.empty(), "canceled render returns no image");
    bool rejected = false;
    settings.width = 0;
    try {
        render(scene, camera, settings);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected, "invalid render size rejected");
    settings.width = 64;
    scene.objects[1].radius = 0;
    rejected = false;
    try {
        render(scene, camera, settings);
    } catch (const std::invalid_argument &) {
        rejected = true;
    }
    check(rejected, "invalid sphere rejected");
    std::cout << "Ray tracing: all checks passed\n";
}
