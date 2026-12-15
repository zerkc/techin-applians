#ifndef GUARDAR_JPEG_HPP
#define GUARDAR_JPEG_HPP

#include <string>
#include <vector>
#include <fstream>
#include <iostream>
#include <jpeglib.h>

// Forzamos static inline para que el linker lo acople directo al binario sin rebotes
static inline std::string calcular_base64_puro(const std::vector<uint8_t>& buffer) {
    static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida; int val = 0, valb = -6;
    for (uint8_t c : buffer) {
        val = (val << 8) + c; valb += 8;
        while (valb >= 0) { salida.push_back(matriz[(val >> valb) & 0x3F]); valb -= 6; }
    }
    if (valb > -6) salida.push_back(matriz[((val << 8) >> (valb + 8)) & 0x3F]);
    while (salida.size() % 4) salida.push_back('=');
    return salida;
}

static inline void guardar_jpeg_plano(const std::string& path, uint8_t* bgr_data, int width, int height, int pitch, int crop_x, int crop_y, int crop_w, int crop_h) {
    if (!bgr_data || crop_w <= 0 || crop_h <= 0) return;

    FILE* outfile = fopen(path.c_str(), "wb");
    if (!outfile) return;

    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    jpeg_stdio_dest(&cinfo, outfile);

    cinfo.image_width = crop_w;
    cinfo.image_height = crop_h;
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;

    jpeg_set_defaults(&cinfo);
    
    // Calidad cristalina al 75% fijos para máxima nitidez en Outlook sin generar error 413
    jpeg_set_quality(&cinfo, 75, TRUE);
    jpeg_start_compress(&cinfo, TRUE);

    std::vector<uint8_t> row_buffer(crop_w * 3);
    while (cinfo.next_scanline < cinfo.image_height) {
        int y = crop_y + cinfo.next_scanline;
        uint8_t* row_ptr = bgr_data + (y * pitch) + (crop_x * 3);
        for (int x = 0; x < crop_w; ++x) {
            row_buffer[x * 3 + 0] = row_ptr[x * 3 + 2]; // R
            row_buffer[x * 3 + 1] = row_ptr[x * 3 + 1]; // G
            row_buffer[x * 3 + 2] = row_ptr[x * 3 + 0]; // B
        }
        JSAMPROW row_pointer = row_buffer.data();
        jpeg_write_scanlines(&cinfo, &row_pointer, 1);
    }

    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);
    fclose(outfile);
}

#endif // GUARDAR_JPEG_HPP
