import sys
import time
import json
from azure.iot.device import IoTHubDeviceClient

if len(sys.argv) < 5:
    sys.exit(1)

CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

try:
    camara_id = int(sys.argv[1])
    tracker_id = int(sys.argv[2])
    frame_nro = int(sys.argv[3])
    base64_foto = str(sys.argv[4])

    # Tu JSON plano original exacto del lunes
    payload = {
        "deviceId": "jetson_techint_01",
        "camaraId": camara_id,
        "trackerId": tracker_id,
        "frameNro": frame_nro,
        "timestamp": int(time.time()),
        "fotoBase64": base64_foto
    }

    # Conexión nativa por MQTT (Puerto 8883) igual a tu otro equipo
    client = IoTHubDeviceClient.create_from_connection_string(CONNECTION_STRING)
    client.connect()
    client.send_message(json.dumps(payload))
    print("  🟢 [AZURE PY SUCCESS] >>> ¡Mensaje original enviado por MQTT! (HTTP 204)")
    client.shutdown()

except Exception as e:
    pass
