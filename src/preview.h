#pragma once
#include <QImage>
class Engine;
// Bounded, display-independent raster of the saved map; no editor UI or selection.
// Tiny menu previews may request a minimum line width in output pixels.
QImage renderMapPreview(const Engine &engine, QSize maximum = QSize(1600, 1000), qreal minimumStroke = 0);
