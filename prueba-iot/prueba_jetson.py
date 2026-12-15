import time
import random
from azure.iot.device import IoTHubDeviceClient, Message

CONNECTION_STRING = "HostName=iothub-techint-ppe.azure-devices.net;DeviceId=jetson_techint_01;SharedAccessKey=/3DtteKSzLsvwG+C/zkkWigm7eCiW+5HUh+wSrUeBMU="

def enviar_datos():
    client = None
    try:
        print("Conectando Jetson (jetson_techint_01) a iothub-techint-ppe...")
        
        # Intentamos la conexión con WebSockets
        client = IoTHubDeviceClient.create_from_connection_string(
            CONNECTION_STRING, 
            websockets=True
        )
        
        print("¡Conexión establecida! Enviando datos industriales cada 5 segundos...")
        while True:
            temperatura_chip = round(random.uniform(45.5, 62.3), 2)
            carga_ia = round(random.uniform(30.0, 95.0), 2)
            
            payload = f'{{"device_id": "jetson_techint_01", "chip_temp_c": {temperatura_chip}, "ai_load_percent": {carga_ia}}}'
            mensaje = Message(payload)
            
            print(f"Enviando datos: {payload}")
            client.send_message(mensaje)
            print("-> Enviado con éxito al IoT Hub.")
            
            time.sleep(5)
            
    except KeyboardInterrupt:
        print("\nPrueba finalizada por el operador.")
    except Exception as e:
        print(f"\n[ERROR] Falló la comunicación: {e}")
    finally:
        if client is not None:
            print("Cerrando conexión de forma segura...")
            client.shutdown()

if __name__ == "__main__":
    enviar_datos()
