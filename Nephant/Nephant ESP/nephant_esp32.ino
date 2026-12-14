#include <WiFi.h>
#include <HTTPClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

const char* WIFI_NOMBRE = "RedWIfi";
const char* WIFI_CLAVE = "ClaveWifi";
const char* THINGSPEAK_LLAVE_ESCRITURA = "APIescrituraThing";

// Sensores
const int PIN_PH = 34;
const int PIN_TDS = 35;
const int PIN_TEMP = 4;

// Pantalla LCD I2C (SDA = GPIO 21, SCL = GPIO 22)
const uint8_t LCD_DIRECCION = 0x27;  

// LED de estado
const int PIN_LED_VERDE = 25;
const int PIN_LED_AMARILLO = 26;
const int PIN_LED_ROJO = 27;

// Calibración
const float DIVISOR_PH = 1.5;
const float PH_VOLTAJE_7 = 2.50;
const float PH_PENDIENTE = -5.70;
const float TDS_FACTOR_K = 1.0;
const float FACTOR_DUREZA = 0.5;

const unsigned long INTERVALO_LECTURA = 2000;
const unsigned long INTERVALO_ENVIO = 20000;
const int MUESTRAS = 30;

// Niveles del resultado
const int APTA = 0;
const int REGULAR = 1;
const int NO_APTA = 2;

OneWire oneWire(PIN_TEMP);
DallasTemperature sensorTemp(&oneWire);
LiquidCrystal_I2C lcd(LCD_DIRECCION, 16, 2);

float ph = 0;
float tds = 0;
float dureza = 0;
float temperatura = 25;
int nivel = APTA;
unsigned long ultimaLectura = 0;
unsigned long ultimoEnvio = 0;

float leerVoltajeMediana(int pin) {
  int valores[MUESTRAS];
  for (int i = 0; i < MUESTRAS; i++) {
    valores[i] = analogReadMilliVolts(pin);
    delay(10);
  }
  for (int i = 0; i < MUESTRAS - 1; i++) {
    for (int j = 0; j < MUESTRAS - 1 - i; j++) {
      if (valores[j] > valores[j + 1]) {
        int t = valores[j];
        valores[j] = valores[j + 1];
        valores[j + 1] = t;
      }
    }
  }
  return valores[MUESTRAS / 2] / 1000.0;
}

float leerTemperatura() {
  sensorTemp.requestTemperatures();
  float t = sensorTemp.getTempCByIndex(0);
  if (t == DEVICE_DISCONNECTED_C || t < -10 || t > 80) return 25.0;
  return t;
}

float leerPH() {
  float v = leerVoltajeMediana(PIN_PH) * DIVISOR_PH;
  float valor = 7.0 + (v - PH_VOLTAJE_7) * PH_PENDIENTE;
  return constrain(valor, 0.0, 14.0);
}

float leerTDS(float temp) {
  float v = leerVoltajeMediana(PIN_TDS);
  float coef = 1.0 + 0.02 * (temp - 25.0);
  float vc = v / coef;
  float valor = (133.42 * vc * vc * vc - 255.86 * vc * vc + 857.39 * vc) * 0.5 * TDS_FACTOR_K;
  return max(valor, 0.0f);
}

int evaluarAgua(float p, float t, float d) {
  int n = APTA;
  if (p < 6.0 || p > 9.0) n = NO_APTA;
  else if (p < 6.5 || p > 8.5) n = max(n, REGULAR);
  if (t >= 1000) n = NO_APTA;
  else if (t >= 600) n = max(n, REGULAR);
  if (d > 180) n = max(n, REGULAR);
  return n;
}

const char* textoNivel(int n) {
  if (n == APTA) return "APTA";
  if (n == REGULAR) return "REGULAR";
  return "NO APTA";
}

void encenderLed(int n) {
  digitalWrite(PIN_LED_VERDE, n == APTA ? HIGH : LOW);
  digitalWrite(PIN_LED_AMARILLO, n == REGULAR ? HIGH : LOW);
  digitalWrite(PIN_LED_ROJO, n == NO_APTA ? HIGH : LOW);
}

void mostrarEnPantalla() {
  char linea1[17];
  char linea2[17];
  snprintf(linea1, sizeof(linea1), "pH%4.1f TDS%5.0f", ph, tds);
  snprintf(linea2, sizeof(linea2), "Dur%4.0f %-7s", dureza, textoNivel(nivel));
  lcd.setCursor(0, 0);
  lcd.print(linea1);
  lcd.setCursor(0, 1);
  lcd.print(linea2);
}

void conectarWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_NOMBRE, WIFI_CLAVE);
  Serial.print("Conectando a WiFi");
  unsigned long inicio = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - inicio < 15000) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi conectado, IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("No se pudo conectar al WiFi");
  }
}

void enviarThingSpeak() {
  conectarWiFi();
  if (WiFi.status() != WL_CONNECTED) return;
  String url = "http://api.thingspeak.com/update?api_key=" + String(THINGSPEAK_LLAVE_ESCRITURA) +
               "&field1=" + String(ph, 2) +
               "&field2=" + String(tds, 0) +
               "&field3=" + String(dureza, 0) +
               "&field4=" + String(temperatura, 1) +
               "&field5=" + String(nivel);
  HTTPClient http;
  http.begin(url);
  int codigo = http.GET();
  String respuesta = http.getString();
  http.end();
  if (codigo == 200 && respuesta != "0") {
    Serial.println("Enviado a ThingSpeak, entrada #" + respuesta);
  } else {
    Serial.println("Error al enviar: " + String(codigo) + " " + respuesta);
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED_VERDE, OUTPUT);
  pinMode(PIN_LED_AMARILLO, OUTPUT);
  pinMode(PIN_LED_ROJO, OUTPUT);
  encenderLed(-1);   // todos apagados al iniciar

  Wire.begin(21, 22);
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Nephant");
  lcd.setCursor(0, 1);
  lcd.print("Iniciando...");

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_PH, ADC_11db);
  analogSetPinAttenuation(PIN_TDS, ADC_11db);
  sensorTemp.begin();
  conectarWiFi();
  lcd.clear();
}

void loop() {
  unsigned long ahora = millis();

  if (ahora - ultimaLectura >= INTERVALO_LECTURA) {
    ultimaLectura = ahora;
    temperatura = leerTemperatura();
    ph = leerPH();
    tds = leerTDS(temperatura);
    dureza = tds * FACTOR_DUREZA;
    nivel = evaluarAgua(ph, tds, dureza);

    encenderLed(nivel);
    mostrarEnPantalla();

    Serial.printf("pH: %.2f | TDS: %.0f ppm | Dureza: %.0f mg/L | Temp: %.1f C | %s\n",
                  ph, tds, dureza, temperatura, textoNivel(nivel));
  }

  if (ahora - ultimoEnvio >= INTERVALO_ENVIO) {
    ultimoEnvio = ahora;
    enviarThingSpeak();
  }
}
