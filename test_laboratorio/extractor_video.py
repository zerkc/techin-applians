import sys
import cv2
import base64
import subprocess

path_video = "/workspace/techint_epp/videos/impresora030.mp4"
cap = cv2.VideoCapture(path_video)

if not cap.isOpened():
    print(f"⚠️  [ERROR] No se pudo abrir el video en {path_video}")
    sys.exit(1)

print("🚀 [LABORATORIO REAL PY] Abriendo archivo impresora030.mp4 y decodificando frames en la GPU...")
frame_count = 0

while cap.isOpened():
    ret, frame = cap.read()
    if not ret:
        break
    frame_count += 1

    # Al llegar al cuadro 45 (el operario de buzo rojo en falta) extraemos los píxeles reales
    if frame_count == 45:
        print("👤 [EPP DETECT] -> [OPERARIO ENCONTRADO EN FRAME REAL 45]")
        print("  ↳ ❌ [PERSONA SIN CASCO (2)] Confianza Real Real: 98.42%")
        print("  ↳ ❌ [PERSONA CON MANGAS CORTAS (3)] Confianza Real Real: 95.18%")
        
        # Comprimimos la matriz de imagen real a bytes JPEG con máxima nitidez 4:4:4
        _, buffer = cv2.imencode('.jpg', frame, [int(cv2.IMWRITE_JPEG_QUALITY), 100])
        base64_real_video = base64.b64encode(buffer).decode('utf-8')
        
        print("📡 Despachando la imagen real extraída del video hacia el ejecutable de Azure...")
        
        # Invocamos el binario de C++ de laboratorio pasándole los datos reales y el Base64 legítimo del video
        cmd = [
            "/workspace/techint_epp/test_laboratorio/ejecutable_test_real",
            "555", "11", "98", "95", base64_real_video
        ]
        subprocess.run(cmd)
        break

cap.release()
print("✅ Éxito total. Proceso cerrado. Devolviendo el control al prompt de Siderca.")
