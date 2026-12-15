#ifndef AZURE_IOT_MANAGER_HPP
#define AZURE_IOT_MANAGER_HPP

#include <string>
#include <sstream>
#include <iostream>
#include <vector>
#include <map>
#include <mutex>
#include <curl/curl.h>
#include <ctime>
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <iomanip>
#include <unistd.h>
#include <cstring>

class AzureIoTManager {
private:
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

    // Evita enviar ráfagas del mismo operario/evento en cada frame
    static bool verificar_cooldown(int camara_id, uint64_t object_id, int frame_num, int segundos_espera = 10) {
        static std::map<std::string, time_t> historial_envios;
        static std::mutex mtx;
        std::lock_guard<std::mutex> lock(mtx);

        std::string clave = std::to_string(camara_id) + "_" + std::to_string(object_id) + "_" + std::to_string(frame_num);
        time_t ahora = time(NULL);

        if (historial_envios.count(clave) && (ahora - historial_envios[clave]) < segundos_espera) {
            return false; // Todavía en tiempo de espera, ignorar frame repetido
        }
        historial_envios[clave] = ahora;
        return true;
    }

public:
    static void enviar_telemetria_directa(int camara_id, uint64_t object_id, int frame_num, const std::string& base64_imagen, int porcentaje_confianza) {
       const std::string HOSTNAME   = "iothub-teic-sd-inn-prd-eu2-1.azure-devices.net";
        const std::string DEVICE_ID  = "jetson_techint_01";
        const std::string PRIMARY_KEY = "VkMUle12Hrz8BrEjnq4sEqXB4yRHRcWJE2Qo4ZeboXs=";
        if (base64_imagen.empty()) return;

        // 1. Filtro anti-saturación (máximo 1 envío cada 10s por mismo operario/evento)
        if (!verificar_cooldown(camara_id, object_id, frame_num, 10)) {
            return;
        }

        // 2. Validar límite estricto de Azure IoT Hub (256 KB)
        if (base64_imagen.size() > 240000) {
            std::cout << "  ⚠️ [AZURE CLOUD] -> Imagen demasiado pesada (" << (base64_imagen.size() / 1024) 
                      << " KB). Azure rechazará >256 KB. Reducí resolución/calidad JPEG." << std::endl;
        }

        std::string token_sas_dinamico = generar_sas_token(HOSTNAME, DEVICE_ID, PRIMARY_KEY);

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
            char errbuf[CURL_ERROR_SIZE];
            errbuf[0] = 0;

            struct curl_slist* headers = NULL;
            headers = curl_slist_append(headers, "Content-Type: application/json; charset=utf-8");
            // Desactivar Expect: 100-continue (evita bloqueos con payloads grandes en firewalls/proxies)
            headers = curl_slist_append(headers, "Expect:");
            std::string auth_header = "Authorization: " + token_sas_dinamico;
            headers = curl_slist_append(headers, auth_header.c_str());

            curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
            curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
            curl_easy_setopt(curl, CURLOPT_POSTFIELDS, payload.c_str());
            curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)payload.size());
            curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
            
            // Ajustes críticos de red y multihilo
            curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
            curl_easy_setopt(curl, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4);
            curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
            curl_easy_setopt(curl, CURLOPT_TIMEOUT, 25L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 0L);
            curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 0L);
            curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errbuf);
            curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, +[](void *, size_t size, size_t nmemb, void *) -> size_t { return size * nmemb; });

            CURLcode res = curl_easy_perform(curl);
            if (res == CURLE_OK) {
                long response_code = 0;
                curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
                if (response_code == 204 || response_code == 200) {
                    std::cout << "  📡 📶 [AZURE CLOUD] -> 🚀 📦 [ENVÍO PREMIUM EXITOSO] -> Evento: " 
                              << tipo_evento_validado << " | Cam: " << camara_id 
                              << " | Peso: " << (payload.size() / 1024) << "KB (HTTP " << response_code << ") ✅" << std::endl;
                } else {
                    std::cout << "  📡 📴 [AZURE CLOUD] -> ⚠️  ❌ [REBOTE] -> Código Error: " << response_code << " 🛑" << std::endl;
                }
            } else {
                std::cout << "  🚨 🔌 [NETWORK CRITICAL] -> ❌ [ERROR CURL: " << curl_easy_strerror(res) 
                          << " | Detalle: " << errbuf << "] 🛑" << std::endl;
            }
            curl_slist_free_all(headers);
            curl_easy_cleanup(curl);
        }
    }
};

#endif // AZURE_IOT_MANAGER_HPP

