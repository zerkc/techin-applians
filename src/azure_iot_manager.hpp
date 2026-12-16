#ifndef AZURE_IOT_MANAGER_HPP
#define AZURE_IOT_MANAGER_HPP

#include <string>
#include <sstream>
#include <iostream>
#include <vector>
#include <curl/curl.h>
#include <ctime>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iomanip>
#include <unistd.h>
#include <cstring>
#include "azure_settings.hpp"
#include "send_cooldown.hpp"

class AzureIoTManager {
private:
    // Settings are injected once at startup by main (see AzureIoTManager::configure).
    // Until complete settings are configured, enviar_telemetria_directa does nothing.
    static AzureSettings& settings() {
        static AzureSettings current;
        return current;
    }

    // Anti-saturation filter shared by every telemetry send (max 1 send per key per 10 s).
    static SendCooldown& cooldown() {
        static SendCooldown instance;
        return instance;
    }

    static std::string codificar_base64_texto(const std::string& entrada) {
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

    static std::string decodificar_base64_texto(const std::string& entrada) {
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

    static std::string url_encode(const std::string& src) {
        std::stringstream ss;
        for (unsigned char c : src) {
            if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') ss << c;
            else ss << '%' << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << (int)c;
        }
        return ss.str();
    }

    static std::string generar_sas_token(const std::string& hub, const std::string& dev_id, const std::string& key_base64) {
        std::string resource_uri = hub + "/devices/" + dev_id;
        std::string uri_encoded = url_encode(resource_uri);
        unsigned long expiry = time(NULL) + 86400; 
        std::stringstream ss; ss << uri_encoded << "\n" << expiry;
        std::string to_sign = ss.str();
        std::string decoded_key = decodificar_base64_texto(key_base64);
        unsigned char hmac_result[EVP_MAX_MD_SIZE]; unsigned int hmac_len = 0;
        HMAC(EVP_sha256(), decoded_key.c_str(), decoded_key.length(), (unsigned char*)to_sign.c_str(), to_sign.length(), hmac_result, &hmac_len);
        std::string signature = codificar_base64_texto(std::string((char*)hmac_result, hmac_len));
        std::stringstream token; token << "SharedAccessSignature sr=" << uri_encoded << "&sig=" << url_encode(signature) << "&se=" << expiry;
        return token.str();
    }

    static std::string obtener_timestamp_utc() {
        time_t ahora = time(0);
        struct tm tm_utc;
        gmtime_r(&ahora, &tm_utc);
        char buf[64]; std::memset(buf, 0, sizeof(buf));
        strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
        return std::string(buf);
    }

public:
    // Replaces the Azure settings. Passing incomplete settings disables telemetry.
    static void configure(const AzureSettings& value) { settings() = value; }

    static bool enabled() { return settings().enabled(); }

    static void enviar_telemetria_directa(int camara_id, uint64_t object_id, int frame_num, const std::string& base64_imagen, int porcentaje_confianza) {
        if (!enabled()) return;
        const AzureSettings& cfg = settings();
        const std::string& HOSTNAME = cfg.hostname;
        const std::string& DEVICE_ID = cfg.device_id;
        const std::string& DEVICE_KEY = cfg.device_key;

        if (base64_imagen.empty()) return;

        // Anti-saturation: at most 1 send every 10 s for the same camera/tracker/event key.
        if (!cooldown().allow_now(camara_id, object_id, frame_num)) return;

        // Azure IoT Hub rejects messages above 256 KB; warn before sending.
        if (payload_too_large(base64_imagen.size())) {
            std::cout << "  ⚠️ [AZURE CLOUD] -> Image too large (" << (base64_imagen.size() / 1024)
                      << " KB). Azure rejects >256 KB. Reduce resolution or JPEG quality." << std::endl;
        }

        std::string token_sas_dinamico = generar_sas_token(HOSTNAME, DEVICE_ID, DEVICE_KEY);

        // >>> DICTIONARY OFICIAL SIDERCA INMUTABLE EN LA RAIZ DEL PAYLOAD <<<
        std::string tipo_evento_validado = "Auditoria de EPP Activa";
        if (frame_num == 20)      tipo_evento_validado = "PERSONA CON CASCO";
        else if (frame_num == 10) tipo_evento_validado = "PERSONA SIN CASCO";
        else if (frame_num == 11) tipo_evento_validado = "PERSONA CON MANGAS CORTAS";
        else if (frame_num == 21) tipo_evento_validado = "PERSONA CON MANGAS LARGAS";
        else if (frame_num == 5)  tipo_evento_validado = "COLUMNA OBSTRUIDA";
        else if (frame_num == 6)  tipo_evento_validado = "COLUMNA CON OBSTRUCCION";

        std::string fecha_hora_utc = obtener_timestamp_utc();

        std::stringstream json;
        json << "{"
             << "\"deviceId\":\"" << DEVICE_ID << "\","
             << "\"camaraId\":" << camara_id << ","
             << "\"trackerId\":" << object_id << ","
             << "\"frameNro\":" << frame_num << ","
             << "\"timestamp\":" << time(NULL) << ","
             << "\"Tipo de Evento\":\"" << tipo_evento_validado << "\","
             << "\"probabilidad_evento\":\"" << porcentaje_confianza << "%\","
             << "\"Planta / Proyecto\":\"Tenaris / Siderca - Control EPP\","
             << "\"Ubicación / Cámara\":\"Grúa Puente - ID " << camara_id << "\","
             << "\"Fecha y Hora UTC\":\"" << fecha_hora_utc << "\","
             << "\"fotoBase64\":\"" << base64_imagen << "\""
             << "}";
        std::string payload = json.str();

        std::string url = "https://" + HOSTNAME + "/devices/" + DEVICE_ID + "/messages/events?api-version=2020-03-13";

        CURL* curl = curl_easy_init();
        if (curl) {
            struct curl_slist* headers = NULL;
            headers = curl_slist_append(headers, "Content-Type: application/json");
            std::string auth_header = "Authorization: " + token_sas_dinamico;
            headers = curl_slist_append(headers, auth_header.c_str());

            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void *, size_t size, size_t nmemb, void *) -> size_t { return size * nmemb; });

            CURLcode res = curl_easy_perform(curl);
            if (res == CURLE_OK) {
                long response_code; curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
                if (response_code == 204 || response_code == 200) {
                    std::cout << "  📡 📶 [AZURE CLOUD] -> 🚀 📦 [ENVÍO PREMIUM EXITOSO] -> Evento: " 
                              << tipo_evento_validado << " | Cam: " << camara_id << " (HTTP " << response_code << ") ✅" << std::endl;
                } else {
                    std::cout << "  📡 📴 [AZURE CLOUD] -> ⚠️  ❌ [REBOTE] -> Código Error: " << response_code << " 🛑" << std::endl;
                }
            } else {
                std::cout << "  🚨 🔌 [NETWORK CRITICAL] -> ❌ [ERROR CURL: " << curl_easy_strerror(res) << "] 🛑" << std::endl;
            }
            curl_slist_free_all(headers); curl_easy_cleanup(curl);
        }
    }
};

#endif // AZURE_IOT_MANAGER_HPP
