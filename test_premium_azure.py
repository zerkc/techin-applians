import json
import time
from datetime import datetime
from azure.iot.device import IoTHubDeviceClient, Message

print("\n======================= EMISOR PREMIUM AZURE IoT =======================")
print("[*] Conectando al nuevo Hub Premium de Techint...")

# LA NUEVA CADENA QUE ME PASASTE (Host Premium y DeviceId: jetson01)
CONNECTION_STRING = "HostName=iothub-techint-premiun.azure-devices.net;DeviceId=jetson01;SharedAccessKey=VqFl5rahUnZO3YOuEzRC84Ixxj/RjswXcAIoTG8TCZA="

try:
    # Inicialización limpia (Usa Websockets para asegurar el salto en redes residenciales)
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING, websockets=True)
    client.connect()
    print("[ÉXITO] Sockets amarrados al canal Premium de Azure.")

    # PAYLOAD SIDERCA UNIFICADO CON EL NUEVO DEVICE ID EXACTO: jetson01
    payload = {
        "deviceId": "jetson01",  # 👈 CORREGIDO: Tiene que decir jetson01, no jetson_techint_01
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
            "foto_base_64": "/9j/4AAQSkZJRg==" 
        }
    }

    msg = Message(json.dumps(payload))
    msg.content_type = "application/json"
    msg.content_encoding = "utf-8"

    print("📦 Enviando ráfaga de prueba al entorno Premium...")
    client.send_message(msg)
    
    print("\n================ RÁFAGA EN VUELO PREMIUM ================")
    print(f"✅ [AZURE SUCCESS] >>> ¡Mensaje indexado con éxito en el Hub Nuevo!")
    print("=========================================================\n")
    
    client.shutdown()

except Exception as e:
    print(f"\n❌ [FALLO PREMIUM] El servidor rechazó la conexión. Razón: {e}")
    print("=========================================================\n")

