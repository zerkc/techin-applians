#ifndef BASE64_HPP
#define BASE64_HPP

#include <string>
#include <vector>
#include <cstdint>

// Codificador Base64 Binario Estándar RFC 4648 (Crudo sin prefijos)
static std::string calcular_base64_puro(const std::vector<uint8_t>& buf_comprimido) {
    static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida;
    int val = 0, valb = -6;
    for (uint8_t c : buf_comprimido) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) {
            salida.push_back(matriz[(val >> valb) & 0x3F]);
            valb -= 6;
        }
    }
    if (valb > -6) salida.push_back(matriz[((val << 8) >> (valb + 8)) & 0x3F]);
    while (salida.size() % 4) salida.push_back('=');
    return salida;
}

#endif // BASE64_HPP
