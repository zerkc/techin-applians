import sys
import time
import base64
import requests

CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

if len(sys.argv) < 6:
    sys.exit(1)

try:
    camara_id = int(sys.argv[1])
    tracker_id = int(sys.argv[2])
    frame_nro = int(sys.argv[3])
    tipo_evento = str(sys.argv[4])
    path_foto = str(sys.argv[5])

    with open(path_foto, "rb") as f:
        base64_crudo = base64.b64encode(f.read()).decode('utf-8')

    # >>> TU MOLDE ESTRUCTURADO EXACTO QUE ENTIENDE AZURE <<<
    payload = {
        "deviceId": "jetson_techint_01",
        "camaraId": camara_id,
        "trackerId": tracker_id,
        "frameNro": frame_nro,
        "timestamp": int(time.time()),
        "fotoBase64": {
            "timestamp": str(int(time.time())),
            "camara_id": camara_id,
            "persona_id": tracker_id,
            "frame_num": frame_nro,
            "tipo_evento": tipo_evento,
            "columna_obstruida": False,
            "foto_base_64": base64_crudo
        }
    }

    url = f"https://azure-devices.net"
    
    # Firma SAS fija que ya validamos que entra directo
    token_sas = "SharedAccessSignature sr=iothub-techint-ppe.azure-devices.net%2Fdevices%2Fjetson_techint_01&sig=Oon5fFfR6O9Z0D4Wn1C1pXiDh%2F11I4jNOgqLNV0rFeYo%3D&se=2100000000"
    headers = {"Content-Type": "application/json", "Authorization": token_sas}

    # Despacho directo por HTTP Plano sin usar el SDK pesado de MQTT
    res = requests.post(url, json=payload, headers=headers, timeout=15, verify=False)
    if res.status_code in [200, 204]:
        print(f" 🟢 [AZURE PY SUCCESS] >>> Mensaje [{tipo_evento}] enviado. (HTTP {res.status_code})")

except Exception as e:
    pass
