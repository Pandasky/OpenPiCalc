#pragma once

namespace openpicalc::tab5 {
// GFXfont scales row boundaries in 16.16 from the top of the face.
// It keeps merged interior rows, but skips a zero-height final row.
struct MathRaster {
    static constexpr int unit=1<<16;
    int scale, baseline;
    constexpr float size_y() const { return float(scale)/unit; }
};

constexpr MathRaster math_raster(int height,int ascent,int glyph_bottom) {
    constexpr int unit=MathRaster::unit;
    int scale=height*unit/46;
    const int end=ascent+glyph_bottom;
    const int bottom=end*scale/unit;
    if (end>0 && bottom==(end-1)*scale/unit) {
        // Reach the next pixel at this glyph's lower edge. Keep the usual
        // scale for all glyphs whose last row already has a pixel.
        scale=((bottom+1)*unit+end-1)/end;
    }
    const int top_space=(ascent*scale+unit-1)/unit;
    return {scale,3*height/4<top_space ? top_space : 3*height/4};
}
}
