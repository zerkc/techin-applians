import json
import time
from azure.iot.device import IoTHubDeviceClient, Message

print("\n======================= TEST DE BYPASS DE TAMAÑO =======================")
print("[*] Enviando payload plano de 1 sola línea (Estilo Shenzhen)...")

CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

try:
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING)
    client.connect()
    print("[ÉXITO] Sockets alineados con Azure.")

    # PAYLOAD ULTRA FINO: Sin estructuras anidadas ni textos largos para no activar el filtro de bytes
    payload = {
        "dev": "jetson_01",
        "cam": 0,
        "track": 12,
        "frame": 0,
        "ts": int(time.time()),
        "status": "OK"
    }

    msg = Message(json.dumps(payload))
    msg.content_type = "application/json"
    msg.content_encoding = "utf-8"

    print("📦 Enviando ráfaga ultra liviana...")
    client.send_message(msg)
    
    print("\n================ ¡FILTRO DE AZURE SUPERADO! ================")
    print(f"✅ [AZURE SUCCESS] >>> ¡Mensaje plano indexado con éxito!")
    print("============================================================\n")
    
    client.shutdown()

except Exception as e:
    print(f"\n❌ [FALLO] Rechazado: {e}")
    print("============================================================\n")

