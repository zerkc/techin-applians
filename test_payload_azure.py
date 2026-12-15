import json
import time
from datetime import datetime
from azure.iot.device import IoTHubDeviceClient, Message

print("\n======================= TEST DE PAYLOAD INDUSTRIAL =======================")
print("[*] Iniciando canal MQTT seguro para validación de estructura...")

CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

try:
    # Inicialización limpia (Usa la IP dinámica real de internet)
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING)
    
    print("[*] Estableciendo conexión con el IoT Hub de Techint...")
    client.connect()
    print("[ÉXITO] Sockets alineados con Azure.")

    # El payload exacto con la estructura anidada del evento de ayer
    payload = {
        "deviceId": "jetson_techint_01",
        "camaraId": 0,
        "trackerId": 12,
        "frameNro": 0,
        "timestamp": int(time.time()),
        "fotoBase64": {
            "timestamp": datetime.utcnow().isoformat() + "Z",
            "camara_id": 0,
            "persona_id": 12,
            "frame_num": 0,
            "tipo_evento": "sin casco y mangas cortas",
            "columna_obstruida": False,
            "foto_base_64": "/9j/4AAQSkZJRg=="  # Base64 corto y seguro para la prueba
        }
    }

    print("[*] Empaquetando JSON en formato estructurado (UTF-8)...")
    msg = Message(json.dumps(payload))
    msg.content_type = "application/json"
    msg.content_encoding = "utf-8"

    print("📦 Enviando ráfaga de telemetría de prueba...")
    client.send_message(msg)
    print("\n================ ALERTA INDEXADA EN LA NUBE ================")
    print(f"✅ [AZURE SUCCESS] >>> ¡Mensaje enviado con éxito!")
    print(f"⏰ Timestamp de envío: {payload['fotoBase64']['timestamp']}")
    print("============================================================\n")
    
    client.shutdown()

except Exception as e:
    print(f"\n❌ [FALLO CRÍTICO] El payload fue rechazado. Razón: {e}")
    print("============================================================\n")

