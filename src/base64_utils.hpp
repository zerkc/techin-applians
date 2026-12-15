#ifndef BASE64_UTILS_HPP
#define BASE64_UTILS_HPP

#include <string>
#include <vector>
#include <cstdint>

static inline std::string codificar_base64_probes(const unsigned char* data, size_t input_length) {
    static const char encoding_table[] = {'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
                                          'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
                                          'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
                                          'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
                                          'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
                                          'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
                                          'w', 'x', 'y', 'z', '0', '1', '2', '3',
                                          '4', '5', '6', '7', '8', '9', '+', '/'};
    std::string output = ""; output.reserve(((input_length + 2) / 3) * 4);
    for (size_t i = 0; i < input_length; i += 3) {
        uint32_t octet_a = i < input_length ? data[i] : 0;
        uint32_t octet_b = i + 1 < input_length ? data[i + 1] : 0;
        uint32_t octet_c = i + 2 < input_length ? data[i + 2] : 0;
        uint32_t triple = (octet_a << 0x10) + (octet_b << 0x08) + octet_c;
        output.push_back(encoding_table[(triple >> 3 * 6) & 0x3F]);
        output.push_back(encoding_table[(triple >> 2 * 6) & 0x3F]);
        output.push_back(i + 1 < input_length ? encoding_table[(triple >> 1 * 6) & 0x3F] : '=');
        output.push_back(i + 2 < input_length ? encoding_table[(triple >> 0 * 6) & 0x3F] : '=');
    }
    return output;
}

#endif // BASE64_UTILS_HPP
