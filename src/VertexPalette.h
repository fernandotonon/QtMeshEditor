/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef VERTEX_PALETTE_H
#define VERTEX_PALETTE_H

#include "ColorPaletteLibrary.h"
#include "EditableMesh.h"

#include <string>
#include <vector>

/**
 * Smart colour tools for vertex paint (epic #631, Slice E #636): palette
 * extraction (median-cut / k-means), nearest-palette lookup with RGB or
 * CIEDE2000 distance, mesh-wide palette quantisation and the PS1 15-bit
 * round-off. Pure data, shading-mode aware: a flat face is one colour, a smooth
 * face contributes its corner colours.
 */
namespace VertexPalette {

using Swatch = ColorPaletteLibrary::Swatch;

enum class Metric { Rgb = 0, Ciede2000 = 1 };
enum class Algorithm { MedianCut = 0, KMeans = 1 };

bool metricFromId(const std::string& id, Metric* out);   ///< "rgb" | "ciede2000"
bool algorithmFromId(const std::string& id, Algorithm* out); ///< "median-cut" | "kmeans"

struct WeightedColour {
    float r = 0, g = 0, b = 0; ///< 0..1
    double weight = 1.0;
};

/// Every colour the mesh carries: one per flat-like face, one per smooth corner.
std::vector<WeightedColour> collectMeshColours(const std::vector<EditableSubMesh>& subs);

/// Up to `count` representative swatches, most prominent first.
std::vector<Swatch> extract(const std::vector<WeightedColour>& colours, int count,
                            Algorithm algo = Algorithm::MedianCut);
std::vector<Swatch> extractFromImage(const uint8_t* rgba, int width, int height, int count,
                                     Algorithm algo = Algorithm::MedianCut);

/// Perceptual (CIEDE2000, sRGB/D65) or Euclidean distance between two colours.
double distance(const Swatch& a, const Swatch& b, Metric metric);
/// Index of the palette entry nearest `c` (-1 for an empty palette).
int nearestIndex(const std::vector<Swatch>& palette, const Swatch& c, Metric metric);
Swatch toSwatch(const Ogre::ColourValue& c);

struct QuantizeResult {
    int verticesChanged = 0;
    int facesChanged = 0;
    bool ok = true;
    std::string error;
};
/// Replace every colour by its nearest palette entry. Alpha and the shading
/// modes are preserved; a flat face stays one colour.
QuantizeResult quantizeToPalette(std::vector<EditableSubMesh>& subs, const std::vector<Swatch>& palette,
                                 Metric metric = Metric::Rgb);

/// PS1 colour depth: 8-bit channels drop to 5 bits and expand back
/// (v5<<3 | v5>>2). The ONE definition the editor preview and the RSD export
/// share, so they cannot disagree.
uint8_t ps1Quantize8(uint8_t v);
Ogre::ColourValue ps1Quantize(const Ogre::ColourValue& c);
int quantizeToPs1(std::vector<EditableSubMesh>& subs);

} // namespace VertexPalette

#endif // VERTEX_PALETTE_H
