import json
import time
import sys
from azure.iot.device import IoTHubDeviceClient, Message

print("\n======================= DIAGNÓSTICO DE TRANSMISIÓN =======================")
print("[*] Intentando handshake MQTT directo con internet limpio...")

# Cadena de conexión corporativa oficial
CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

try:
    # Inicialización estándar (Al estar el /etc/hosts limpio, resolverá la IP viva de hoy)
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING)
    
    print("[*] Enviando paquete de saludo (Handshake)...")
    client.connect()
    print("✨ [ÉXITO] ¡Conexión física y criptográfica establecida con Azure!")

    # Payload ultra liviano (Sin Base64 pesado)
    payload = {
        "deviceId": "jetson_techint_01",
        "timestamp_local": int(time.time()),
        "estado_prueba": "PING_OK_DESDE_CASA"
    }

    msg = Message(json.dumps(payload))
    msg.content_type = "application/json"
    msg.content_encoding = "utf-8"

    print("[*] Empujando paquete de datos...")
    client.send_message(msg)
    print("✅ [AZURE SUCCESS] >>> ¡Mensaje recibido e indexado en la nube!")
    
    client.shutdown()
    print("==========================================================================\n")

except Exception as e:
    print(f"\n❌ [FALLO DE CONEXIÓN] Azure rechazó el socket. Razón: {e}")
    print("==========================================================================\n")

