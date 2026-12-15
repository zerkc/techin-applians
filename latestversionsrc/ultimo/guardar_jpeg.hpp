#ifndef GUARDAR_JPEG_HPP
#define GUARDAR_JPEG_HPP

#include <string>
#include <vector>
#include <sys/stat.h>
#include <sys/types.h>
#include <jpeglib.h>

static void guardar_jpeg_plano(const std::string& path, uint8_t* frame_bgr, int width, int height, int pitch, int crop_x, int crop_y, int crop_w, int crop_h) {
    mkdir("/workspace/techint_epp/events", 0777);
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
    
    // >>> CONFIGURACIÓN DE MÁXIMA NITIDEZ DE PRODUCCIÓN <<<
    jpeg_set_quality(&cinfo, 100, TRUE); // Fuerza calidad nativa sin compresión destructiva
    cinfo.comp_info[0].h_samp_factor = 1; // Desactiva submuestreo horizontal (4:4:4)
    cinfo.comp_info[0].v_samp_factor = 1; // Desactiva submuestreo vertical (4:4:4)
    
    jpeg_start_compress(&cinfo, TRUE);

    std::vector<uint8_t> row_buffer(crop_w * 3);

    while (cinfo.next_scanline < cinfo.image_height) {
        int current_y = crop_y + cinfo.next_scanline;
        uint8_t* row_ptr = frame_bgr + (current_y * pitch) + (crop_x * 3);
        
        for (int i = 0; i < crop_w; ++i) {
            row_buffer[i * 3 + 0] = row_ptr[i * 3 + 2]; // R
            row_buffer[i * 3 + 1] = row_ptr[i * 3 + 1]; // G
            row_buffer[i * 3 + 2] = row_ptr[i * 3 + 0]; // B
        }

        JSAMPROW row_pointer = row_buffer.data();
        jpeg_write_scanlines(&cinfo, &row_pointer, 1);
    }

    jpeg_finish_compress(&cinfo);
    fclose(outfile);
    jpeg_destroy_compress(&cinfo);
}

#endif // GUARDAR_JPEG_HPP
