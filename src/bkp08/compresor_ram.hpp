#ifndef COMPRESOR_RAM_HPP
#define COMPRESOR_RAM_HPP

#include <vector>
#include <cstdint>
#include <algorithm>
#include <jpeglib.h>

struct jpeg_memory_destination_mgr {
    struct jpeg_destination_mgr pub;
    std::vector<uint8_t>* buffer;
    std::vector<uint8_t> temp_buffer;
};
static void init_destination(j_compress_ptr cinfo) {}
static boolean empty_output_buffer(j_compress_ptr cinfo) {
    auto* dest = (jpeg_memory_destination_mgr*)cinfo->dest;
    size_t old_size = dest->buffer->size();
    dest->buffer->resize(old_size + dest->temp_buffer.size());
    std::copy(dest->temp_buffer.begin(), dest->temp_buffer.end(), dest->buffer->begin() + old_size);
    dest->pub.next_output_byte = dest->temp_buffer.data();
    dest->pub.free_in_buffer = dest->temp_buffer.size();
    return TRUE;
}
static void term_destination(j_compress_ptr cinfo) {
    auto* dest = (jpeg_memory_destination_mgr*)cinfo->dest;
    size_t datacount = dest->temp_buffer.size() - dest->pub.free_in_buffer;
    if (datacount > 0) {
        size_t old_size = dest->buffer->size();
        dest->buffer->resize(old_size + datacount);
        std::copy(dest->temp_buffer.begin(), dest->temp_buffer.begin() + datacount, dest->buffer->begin() + old_size);
    }
}

static void comprimir_a_ram_nitido(uint8_t* frame_data, int pitch, int color_format, int crop_x, int crop_y, int crop_w, int crop_h, std::vector<uint8_t>& buf_comprimido) {
    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);

    jpeg_memory_destination_mgr dest_mgr;
    dest_mgr.buffer = &buf_comprimido;
    dest_mgr.temp_buffer.resize(4096);
    dest_mgr.pub.init_destination = init_destination;
    dest_mgr.pub.empty_output_buffer = empty_output_buffer;
    dest_mgr.pub.term_destination = term_destination;
    dest_mgr.pub.next_output_byte = dest_mgr.temp_buffer.data();
    dest_mgr.pub.free_in_buffer = dest_mgr.temp_buffer.size();
    cinfo.dest = (struct jpeg_destination_mgr*)&dest_mgr;

    cinfo.image_width = crop_w; cinfo.image_height = crop_h;
    cinfo.input_components = 3; cinfo.in_color_space = JCS_RGB;

    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, 100, TRUE); // Calidad Máxima Cristalina
    cinfo.comp_info[0].h_samp_factor = 1; cinfo.comp_info[0].v_samp_factor = 1; // Color 4:4:4 nativo
    jpeg_start_compress(&cinfo, TRUE);

    std::vector<uint8_t> row_buffer(crop_w * 3);
    bool es_rgba = (color_format == 4); // NVBUF_COLOR_FORMAT_RGBA
    int canales = es_rgba ? 4 : 3;

    while (cinfo.next_scanline < cinfo.image_height) {
        int current_y = crop_y + cinfo.next_scanline;
        uint8_t* row_ptr = frame_data + (current_y * pitch) + (crop_x * canales);
        for (int i = 0; i < crop_w; ++i) {
            if (es_rgba) {
                row_buffer[i * 3 + 0] = row_ptr[i * 4 + 0]; // R
                row_buffer[i * 3 + 1] = row_ptr[i * 4 + 1]; // G
                row_buffer[i * 3 + 2] = row_ptr[i * 4 + 2]; // B
            } else {
                row_buffer[i * 3 + 0] = row_ptr[i * 3 + 2]; // R
                row_buffer[i * 3 + 1] = row_ptr[i * 3 + 1]; // G
                row_buffer[i * 3 + 2] = row_ptr[i * 3 + 0]; // B
            }
        }
        JSAMPROW row_pointer = row_buffer.data();
        jpeg_write_scanlines(&cinfo, &row_pointer, 1);
    }
    jpeg_finish_compress(&cinfo); jpeg_destroy_compress(&cinfo);
}
#endif
