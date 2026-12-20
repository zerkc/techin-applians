const int pinSalida = 8;
const bool usarRele = false; // Silencio en reposo

void activar(bool estado) {
  if (usarRele) {
    digitalWrite(pinSalida, estado ? LOW : HIGH);
  } else {
    digitalWrite(pinSalida, estado ? HIGH : LOW);
  }
}

void pitido(int duracionMs) {
  activar(true);
  delay(duracionMs);
  activar(false);
}

void setup() {
  Serial.begin(9600);
  pinMode(pinSalida, OUTPUT);
  activar(false);
}

void loop() {
  if (Serial.available() > 0) {
    char orden = Serial.read();

    if (orden == '1') {
      for (int ciclo = 0; ciclo < 2; ciclo++) {
        for (int i = 0; i < 3; i++) {
          pitido(110);
          if (i < 2) delay(90);
        }
        if (ciclo == 0) delay(550);
      }
    }
    else if (orden == '2') {
      for (int ciclo = 0; ciclo < 2; ciclo++) {
        pitido(130);
        delay(100);
        pitido(130);
        if (ciclo == 0) delay(600);
      }
    }
    else if (orden == '3') {
      pitido(650);
      delay(400);
      pitido(120);
      delay(90);
      pitido(120);
    }
    else if (orden == '0') {
      activar(false);
    }

    while (Serial.available() > 0) {
      Serial.read();
    }
  }
}
