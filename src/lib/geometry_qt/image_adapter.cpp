#include "geometry_qt/image_adapter.h"
#include <cstring>
#include <stdexcept>
namespace geometry_qt {
QImage toImage(const geometry::Raster &raster) {
    if (raster.width == 0 && raster.height == 0 && raster.rgb.empty())
        return {};
    if (raster.width <= 0 || raster.height <= 0 ||
        raster.rgb.size() != size_t(raster.width) * raster.height * 3)
        throw std::invalid_argument("Неверный размер растра");
    QImage result(raster.width, raster.height, QImage::Format_RGB888);
    if (result.isNull())
        throw std::bad_alloc();
    // scanLine учитывает выравнивание строк QImage, которого нет в RGB-массиве.
    for (int y = 0; y < raster.height; ++y)
        std::memcpy(result.scanLine(y), raster.rgb.data() + size_t(y) * raster.width * 3,
                    size_t(raster.width) * 3);
    return result;
}
} // namespace geometry_qt
