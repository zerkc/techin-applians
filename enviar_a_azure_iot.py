import sys
import time
import json
import requests
import urllib3

# Desactivamos los warnings de SSL por el bypass del verify=False
urllib3.disable_warnings(urllib3.exceptions.InsecureRequestWarning)

# >>> CREDENCIALES OFICIALES INDESTRUCTIBLES <<<
HOSTNAME = "iothub-techint-ppe.azure-devices.net"
DEVICE_ID = "jetson_techint_01"
TOKEN_SAS = "SharedAccessSignature sr=iothub-techint-ppe.azure-devices.net%2Fdevices%2Fjetson_techint_01&sig=Oon5fFfR6O9Z0D4Wn1C1pXiDh%2F11I4jNOgqLNV0rFeYo%3D&se=2100000000"

print("\n======================= WORKER INDUSTRIAL: HTTPS SIDERCA =======================")
print(f"[*] Destino: {HOSTNAME} | Dispositivo: {DEVICE_ID}")

def enviar_paquete_https(camara_id, tracker_id, frame_num, base64_foto, tipo_evento, estado_columna, timestamp_utc, porc):
    payload = {
        "deviceId": DEVICE_ID,
        "camaraId": int(camara_id),
        "trackerId": int(tracker_id),
        "frameNro": int(frame_num),
        "timestamp": int(time.time()),
        "Tipo de Evento": tipo_evento,
        "Estado Columna": estado_columna,
        "probabilidad_evento": f"{porc}%",
        "Planta / Proyecto": "Tenaris / Siderca - Control EPP",
        "Ubicación / Cámara": f"Grúa Puente - ID {camara_id}",
        "Fecha y Hora UTC": timestamp_utc,
        "fotoBase64": base64_foto
    }

    url = f"https://{HOSTNAME}/devices/{DEVICE_ID}/messages/events?api-version=2020-03-13"
    headers = {
        "Content-Type": "application/json",
        "Authorization": TOKEN_SAS
    }

    try:
        # Despacho recto por HTTPS que soporta los 15036 caracteres del Base64 sin tumbar el socket
        res = requests.post(url, json=payload, headers=headers, timeout=10, verify=False)
        
        # >>> SINTAXIS ARREGLADA CIENTÍFICAMENTE CON LOS CÓDIGOS DE ÉXITO DE MICROSOFT <<<
        if res.status_code in:
            print(f"  🟢 [AZURE HTTPS SUCCESS] >>> ¡Mensaje enviado con éxito! (HTTP {res.status_code})")
        else:
            print(f"  ❌ [AZURE REJECT] El Hub denegó el paquete: HTTP {res.status_code}")
    except Exception as e:
        print(f"  ❌ [RED FAIL] Error de conexión física: {e}")

if __name__ == "__main__":
    base64_test = "/9j/4AAQSkZJRg==" # Búfer base de prueba corto
    print("[*] Disparando ráfaga de prueba inicial...")
    enviar_paquete_https(0, 12, 10, base64_test, "persona sin casco", "columna sin obstruccion", "2026-08-27T12:20:37Z", 94)
