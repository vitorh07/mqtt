/*
 * ============================================================
 *  SIMULADOR DE LINHA DE PRODUÇÃO — ESP32
 *  Porta a lógica do simulador.py para hardware real
 *  Protocolo: MQTT via WiFi
 *  Board: ESP32 Dev Board
 * ============================================================
 *
 *  Dependências (instalar pelo Library Manager):
 *    - PubSubClient  (Nick O'Leary)
 *    - ArduinoJson   (Benoit Blanchon)
 */

#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

// ============================================================
//  CONFIGURAÇÕES — ajuste conforme seu ambiente
// ============================================================

const char* WIFI_SSID     = "SEU_WIFI";
const char* WIFI_PASSWORD = "SUA_SENHA";

const char* MQTT_BROKER   = "192.168.1.100";  // IP do host rodando o broker
const int   MQTT_PORT     = 1883;
const char* MQTT_TOPIC    = "senai/pii_toy";
const char* MQTT_CLIENT_ID = "esp32-linha-producao";

// ============================================================
//  PARÂMETROS DA LINHA
// ============================================================

const int QTD_CARROS = 10;

const int NUM_ETAPAS = 6;

const char* ETAPAS[NUM_ETAPAS] = {
  "MONTAGEM_ESTRUTURAL",
  "PINTURA",
  "INSTALACAO_MOTOR",
  "ACABAMENTO_INTERNO",
  "INSPECAO_FINAL",
  "LIBERACAO_TRANSPORTE"
};

// Tempo de cada etapa em "ticks" (1 tick = 1 segundo)
const int TEMPOS_ETAPA[NUM_ETAPAS] = { 3, 5, 4, 6, 3, 2 };

// ============================================================
//  LED de status (GPIO 2 = LED onboard na maioria dos ESP32)
// ============================================================

const int LED_PIN = 2;

// ============================================================
//  ESTADO DA LINHA
// ============================================================

// -1 = vaga livre; >= 1 = número do carro ocupando a etapa
int  linha[NUM_ETAPAS];
int  tempo_restante[NUM_ETAPAS];

int  carro_atual       = 1;
int  carros_finalizados = 0;
bool simulacao_ativa   = true;

// Controle de tick (1 tick por segundo)
unsigned long ultimo_tick = 0;
const unsigned long TICK_MS = 1000;

// ============================================================
//  OBJETOS WiFi / MQTT
// ============================================================

WiFiClient   wifiClient;
PubSubClient mqttClient(wifiClient);

// ============================================================
//  FUNÇÕES AUXILIARES
// ============================================================

void conectar_wifi() {
  Serial.print("[WiFi] Conectando a ");
  Serial.println(WIFI_SSID);

  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.print("[WiFi] Conectado! IP: ");
  Serial.println(WiFi.localIP());
}

void conectar_mqtt() {
  while (!mqttClient.connected()) {
    Serial.print("[MQTT] Conectando ao broker...");

    if (mqttClient.connect(MQTT_CLIENT_ID)) {
      Serial.println(" OK");
    } else {
      Serial.print(" Falhou (rc=");
      Serial.print(mqttClient.state());
      Serial.println("). Tentando em 3s...");
      delay(3000);
    }
  }
}

/*
 * Gera o chassi no formato CHASSI_00001
 */
void gerar_chassi(int n, char* buf, size_t buf_size) {
  snprintf(buf, buf_size, "CHASSI_%05d", n);
}

/*
 * Publica uma mensagem JSON no tópico MQTT
 * Formato idêntico ao simulador.py
 */
void publicar(const char* chassi, const char* etapa, const char* status) {
  // Garante conexão antes de publicar
  if (!mqttClient.connected()) {
    conectar_mqtt();
  }

  // Monta JSON
  StaticJsonDocument<256> doc;
  doc["chassi"]    = chassi;
  doc["etapa"]     = etapa;
  doc["status"]    = status;
  doc["timestamp"] = millis();   // ms desde boot; substitua por NTP se precisar de data real

  char payload[256];
  serializeJson(doc, payload);

  mqttClient.publish(MQTT_TOPIC, payload);

  // Espelha no Serial Monitor
  Serial.println(payload);
}

/*
 * Executa um tick da simulação (equivale ao loop while do simulador.py)
 */
void tick_simulacao() {

  // Percorre etapas de trás para frente
  for (int i = NUM_ETAPAS - 1; i >= 0; i--) {

    if (linha[i] != -1) {

      tempo_restante[i]--;

      if (tempo_restante[i] <= 0) {

        char chassi[16];
        gerar_chassi(linha[i], chassi, sizeof(chassi));

        publicar(chassi, ETAPAS[i], "Finalizado");

        // Última etapa — carro sai da linha
        if (i == NUM_ETAPAS - 1) {
          carros_finalizados++;
          linha[i] = -1;

        } else {
          // Move para próxima etapa se estiver livre
          if (linha[i + 1] == -1) {
            linha[i + 1]         = linha[i];
            tempo_restante[i + 1] = TEMPOS_ETAPA[i + 1];

            gerar_chassi(linha[i + 1], chassi, sizeof(chassi));
            publicar(chassi, ETAPAS[i + 1], "Iniciado");

            linha[i] = -1;
          }
        }
      }
    }
  }

  // Insere novo carro na etapa 0 se houver vaga
  if (carro_atual <= QTD_CARROS && linha[0] == -1) {
    linha[0]         = carro_atual;
    tempo_restante[0] = TEMPOS_ETAPA[0];

    char chassi[16];
    gerar_chassi(carro_atual, chassi, sizeof(chassi));
    publicar(chassi, ETAPAS[0], "Iniciado");

    carro_atual++;
  }

  // Verifica fim da simulação
  if (carros_finalizados >= QTD_CARROS) {
    simulacao_ativa = false;
    Serial.println("[LINHA] Simulacao finalizada.");
    digitalWrite(LED_PIN, LOW);
  }
}

// ============================================================
//  SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);   // LED aceso = simulação rodando

  // Inicializa estado da linha (todas as vagas livres)
  for (int i = 0; i < NUM_ETAPAS; i++) {
    linha[i]          = -1;
    tempo_restante[i] = 0;
  }

  conectar_wifi();

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  conectar_mqtt();

  Serial.println("=== SIMULADOR DE LINHA (ESP32) ===");
  ultimo_tick = millis();
}

// ============================================================
//  LOOP
// ============================================================

void loop() {
  // Mantém conexão MQTT viva
  if (!mqttClient.connected()) {
    conectar_mqtt();
  }
  mqttClient.loop();

  // Executa um tick a cada segundo enquanto a simulação estiver ativa
  if (simulacao_ativa) {
    unsigned long agora = millis();
    if (agora - ultimo_tick >= TICK_MS) {
      ultimo_tick = agora;
      tick_simulacao();
    }
  }
}
