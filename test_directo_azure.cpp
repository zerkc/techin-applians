#include <string>
#include <sstream>
#include <iostream>
#include <vector>
#include <curl/curl.h>
#include <ctime>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iomanip>

std::string codificar_base64_texto(const std::string& entrada) {
    static const char matriz[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string salida; int val = 0, valb = -6;
    for (unsigned char c : entrada) {
        val = (val << 8) + c; valb += 8;
        while (valb >= 0) { salida.push_back(matriz[(val >> valb) & 0x3F]); valb -= 6; }
    }
    if (valb > -6) salida.push_back(matriz[((val << 8) >> (valb + 8)) & 0x3F]);
    while (salida.size() % 4) salida.push_back('=');
    return salida;
}

std::string decodificar_base64_texto(const std::string& entrada) {
    std::vector<int> T(256, -1);
    for (int i = 0; i < 64; i++) T["ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"[i]] = i;
    std::string salida; int val = 0, valb = -8;
    for (unsigned char c : entrada) {
        if (T[c] == -1) continue;
        val = (val << 6) + T[c]; valb += 6;
        if (valb >= 0) { salida.push_back(char((val >> valb) & 0xFF)); valb -= 8; }
    }
    return salida;
}

std::string url_encode(const std::string& src) {
    std::stringstream ss;
    for (unsigned char c : src) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') ss << c;
        else ss << '%' << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << (int)c;
    }
    return ss.str();
}

std::string generar_sas_token(const std::string& hub, const std::string& dev_id, const std::string& key_base64) {
    std::string resource_uri = hub + "/devices/" + dev_id;
    std::string uri_encoded = url_encode(resource_uri);
    unsigned long expiry = time(NULL) + 3600; 
    std::stringstream ss; ss << uri_encoded << "\n" << expiry;
    std::string to_sign = ss.str();
    std::string decoded_key = decodificar_base64_texto(key_base64);
    unsigned char hmac_result[EVP_MAX_MD_SIZE]; unsigned int hmac_len = 0;
    HMAC(EVP_sha256(), decoded_key.c_str(), decoded_key.length(), (unsigned char*)to_sign.c_str(), to_sign.length(), hmac_result, &hmac_len);
    std::string signature = codificar_base64_texto(std::string((char*)hmac_result, hmac_len));
    std::stringstream token; token << "SharedAccessSignature sr=" << uri_encoded << "&sig=" << url_encode(signature) << "&se=" << expiry;
    return token.str();
}

int main() {
    const std::string HOSTNAME   = "iothub-techint-ppe.azure-devices.net";
    const std::string DEVICE_ID  = "jetson_techint_01";
    const std::string PRIMARY_KEY = "/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU=";

    std::string token_sas_dinamico = generar_sas_token(HOSTNAME, DEVICE_ID, PRIMARY_KEY);

    std::stringstream json;
    json << "{"
         << "\"deviceId\":\"" << DEVICE_ID << "\","
         << "\"camaraId\":0,"
         << "\"trackerId\":99,"
         << "\"frameNro\":0,"
         << "\"timestamp\":" << time(NULL) << ","
         << "\"fotoBase64\":\"/9j/4AAQSkZJRg==\""
         << "}";
    std::string payload = json.str();
    std::string url = "https://" + HOSTNAME + "/devices/" + DEVICE_ID + "/messages/events?api-version=2020-03-13";

    std::cout << "📡 [TEST EN FRÍO] Disparando ráfaga recta hacia Azure IoT Hub..." << std::endl;

    CURL* curl = curl_easy_init();
    if (curl) {
        struct curl_slist* headers = NULL;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        std::string auth_header = "Authorization: " + token_sas_dinamico;
        headers = curl_slist_append(headers, auth_header.c_str());

        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        
        // Timeout controlado corto de 8 segundos para no patear la consola
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 8L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
        curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void *, size_t size, size_t nmemb, void *) -> size_t { return size * nmemb; });

        CURLcode res = curl_easy_perform(curl);
        if (res != CURLE_OK) {
            std::cout << " ❌ [VERIDICTO DE RED ERROR] Falló curl por: " << curl_easy_strerror(res) << std::endl;
        } else {
            long response_code; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
            if (response_code == 204 || response_code == 200) {
                std::cout << " 🟢 [VERIDICTO DE RED SUCCESS] >>> ¡Canal abierto! (HTTP " << response_code << "). Las credenciales del lunes andan impecables." << std::endl;
            } else {
                std::cout << " ❌ [VERIDICTO DE RED REJECT] Azure vio el token pero lo rebotó con código: " << response_code << std::endl;
            }
        }
        curl_slist_free_all(headers); curl_easy_cleanup(curl);
    }
    return 0;
}
