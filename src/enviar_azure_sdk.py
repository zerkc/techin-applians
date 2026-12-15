import sys
import json
import time
from azure.iot.device import IoTHubDeviceClient

if len(sys.argv) < 6:
    sys.exit(1)

camara_id = int(sys.argv[1])
tracker_id = int(sys.argv[2])
frame_nro = int(sys.argv[3])
tipo_evento = sys.argv[4]
base64_data = sys.argv[5]

# Usamos la cadena de conexión premium de tu script que sí funciona
CONNECTION_STRING = "HostName=iothub-techint-premiun.azure-devices.net;DeviceId=jetson01;SharedAccessKey=VqFl5rahUnZO3YOuEzRC84Ixxj/RjswXcAIoTG8TCZA="

try:
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING)
    
    # Armamos la estructura del JSON anidado idéntica a tu script exitoso
    payload = {
        "deviceId": "jetson_techint_01",
        "camaraId": camara_id,
        "trackerId": tracker_id,
        "frameNro": frame_nro,
        "timestamp": int(time.time()),
        "fotoBase64": {
            "timestamp": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
            "camara_id": camara_id,
            "persona_id": tracker_id,
            "frame_num": frame_nro,
            "tipo_evento": tipo_evento,
            "columna_obstruida": True if frame_nro == 5 else False,
            "foto_base64": base64_data
        }
    }

    client.send_message(json.dumps(payload))
    client.shutdown()
except Exception as e:
    sys.exit(1)
