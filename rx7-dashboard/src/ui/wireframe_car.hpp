// Rotierendes Drahtgittermodell des Mazda RX-7 FC (Low-Poly, in Echtzeit berechnet).
// Optional: eigene Bitmap-Frames aus assets/frames.hpp (erzeugt mit tools/frames2hpp) haben Vorrang.
#pragma once
#include "framebuffer.hpp"

namespace rx7 {

// t = Sekunden seit Start. Zeichnet das Auto in die Mitte von fb (löscht fb nicht).
void drawWireframeCar(Framebuffer& fb, double t);

} // namespace rx7
