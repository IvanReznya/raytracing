#pragma once
#include "geometry/raytracing.h"
#include <QImage>
namespace geometry_qt {
QImage toImage(const geometry::Raster &raster);
}
