#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <DHT.h>
#include <esp_wifi.h>
#include <Ultrasonic.h>

// ---------------------- CONFIGURAÇÕES DE HARDWARE ----------------------
// Pinos (ajuste conforme sua montagem)
const int TRIG_PIN = 4;        // pino TRIG do sensor ultrassônico
const int ECHO_PIN = 5;        // pino ECHO do sensor ultrassônico

const int DHTPIN = 6;           // pino do DHT
#define DHTTYPE DHT11           // DHT11 ou DHT22 - ajustar se necessário

const int LDR_PIN = 13;         // pino analógico para fotorresistor (ADC1)
const int PIR_PIN = 7;         // pino digital para PIR

const int LED_VERDE_PIN = 15;    // LED verde (status)
const int LED_VERMELHO_PIN = 16;// LED vermelho (alertas)

// Parâmetros do tanque (em cm) -> ajuste conforme seu tanque/simulação
const float TANK_HEIGHT_CM = 20.0; // altura medida do topo até o fundo do sensor

// Intervalos
const unsigned long SEND_INTERVAL_MS = 2000; // enviar a cada 2s
const int MAX_RETRIES = 3;                   // tentativas de reenvio

// ---------------------- INICIALIZAÇÕES ----------------------
DHT dht(DHTPIN, DHTTYPE);

unsigned long lastSendMillis = 0;
unsigned long lastBlinkMillis = 0;
bool blinkState = false;

// MAC do ESP32 de monitoramento (destino)
// MAC do ESP32 monitor (Led-Fabrica). PLACEHOLDER 0xFF: substitua pelos bytes reais.
// Para obter o MAC do monitor, abra um sketch básico e use Serial.println(WiFi.macAddress());
uint8_t monitorMAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

//Inicializa o sensor ultrasonico
Ultrasonic ultrasonic(TRIG_PIN, ECHO_PIN);


// ---------------------- STRUTURA DE DADOS ENVIADA ----------------------
typedef struct __attribute__((packed)) SensorPacket {
  uint8_t nivel_percent;       // 0-100 %
  float temperatura_c;         // °C
  float umidade_percent;       // %
  uint16_t luminosidade;       // 0-4095 (ADC)
  uint8_t presenca;            // 0 ou 1
  unsigned long timestamp_ms;  // millis() do ESP32 (ms desde boot)
} SensorPacket;

SensorPacket packetToSend;

// ---------------------- FUNÇÕES AUXILIARES ----------------------
float readUltrasonicCM() {
  // Lê a distância diretamente em centímetros usando o método público da biblioteca.
  // A conversão de microsegundos para CM é tratada internamente.
  
  // Opção A: Tente o método mais comum (distanceCm)
  // float cm = ultrasonic.distanceCm(); 
  
  // Opção B: Tente o método 'read' se 'distanceCm' falhar
  float cm = ultrasonic.read();

  // Se você tiver certeza de que a função retorna a distância em polegadas,
  // você pode converter: cm = ultrasonic.read() * 2.54;

  return cm;
}

uint8_t distanceToPercent(float distance_cm) {
  if (distance_cm < 0) return 0; // erro leitura assume vazio?
  // Assumimos sensor no topo, distância 0 = tanque cheio, distance = TANK_HEIGHT = vazio
  float level_cm = TANK_HEIGHT_CM - distance_cm;
  if (level_cm < 0) level_cm = 0;
  if (level_cm > TANK_HEIGHT_CM) level_cm = TANK_HEIGHT_CM;
  float pct = (level_cm / TANK_HEIGHT_CM) * 100.0;
  if (pct < 0) pct = 0;
  if (pct > 100) pct = 100;
  return (uint8_t)round(pct);
}

// CORREÇÃO: Tentando o campo peer_addr, que resolve o conflito em algumas versões intermediárias.
void OnDataSent(const wifi_tx_info_t *info, esp_now_send_status_t status) {
  
  // Acessamos o campo peer_addr para obter o endereço de destino (monitorMAC)
  Serial.print("Callback envio para MAC ");
  for (int i = 0; i < 6; i++) {
    // CORREÇÃO AQUI: Usar peer_addr
    Serial.printf("%02X", info->des_addr[i]); 
    if (i < 5) Serial.print(":");
  }
  Serial.print(" -> ");
  
  if (status == ESP_NOW_SEND_SUCCESS) {
    Serial.println("Status: SUCESSO");
    // piscar LED verde curto
    digitalWrite(LED_VERDE_PIN, HIGH);
    delay(80);
    digitalWrite(LED_VERDE_PIN, LOW);
  } else {
    Serial.println("Status: FALHA");
    // piscar LED vermelho curto
    digitalWrite(LED_VERMELHO_PIN, HIGH);
    delay(150);
    digitalWrite(LED_VERMELHO_PIN, LOW);
  }
}

// prepara e adiciona peer (monitor)
bool addPeer() {
  esp_now_peer_info_t peerInfo;
  memset(&peerInfo, 0, sizeof(peerInfo));
  memcpy(peerInfo.peer_addr, monitorMAC, 6);
  peerInfo.channel = 0;
  peerInfo.encrypt = false;
  if (esp_now_is_peer_exist(monitorMAC)) {
    // já existe
    return true;
  }
  if (esp_now_add_peer(&peerInfo) == ESP_OK) {
    return true;
  } else {
    Serial.println("Erro ao adicionar peer ESPNOW");
    return false;
  }
}

// envia com retries
bool sendWithRetries(const uint8_t *peer_addr, const uint8_t *data, size_t len) {
  int attempts = 0;
  esp_err_t result;
  while (attempts < MAX_RETRIES) {
    result = esp_now_send(peer_addr, data, len);
    if (result == ESP_OK) {
      return true; // envio iniciado (callback confirmará sucesso/falha)
    } else {
      attempts++;
      Serial.print("esp_now_send falhou (tentativa ");
      Serial.print(attempts);
      Serial.println("). Retentando...");
      delay(100);
    }
  }
  Serial.println("Falha no envio após retries.");
  return false;
}

// ---------------------- SETUP ----------------------
void setup() {
  Serial.begin(115200);
  delay(100);

  // pinos
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(LDR_PIN, INPUT);
  pinMode(PIR_PIN, INPUT);
  pinMode(LED_VERDE_PIN, OUTPUT);
  pinMode(LED_VERMELHO_PIN, OUTPUT);

  digitalWrite(LED_VERDE_PIN, LOW);
  digitalWrite(LED_VERMELHO_PIN, LOW);

  // DHT
  dht.begin();

  // WiFi + ESPNOW
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(); // garante modo STA limpo
  delay(100);

  if (esp_now_init() != ESP_OK) {
    Serial.println("Erro ao inicializar ESPNOW");
    // não retorna; tenta seguir, mas nada funcionará sem ESPNOW
  } else {
    Serial.println("ESP-NOW iniciado");
  }

  // Callback de envio
  esp_now_register_send_cb(OnDataSent);

  // Adiciona peer (ESP32 monitor) - lembre de ajustar monitorMAC
  if (addPeer()) {
    Serial.println("Peer adicionado (monitor).");
  } else {
    Serial.println("Não foi possível adicionar peer. Verifique o MAC.");
  }

  // Aviso se MAC ainda estiver placeholder
  bool macPlaceholder = true;
  for (int i = 0; i < 6; i++) { if (monitorMAC[i] != 0xFF) { macPlaceholder = false; break; } }
  if (macPlaceholder) {
    Serial.println("[AVISO] monitorMAC[] está em placeholder. Substitua pelos bytes reais do ESP32 Led-Fabrica.");
  }

  Serial.println("Setup finalizado.");
}

// ---------------------- LOOP PRINCIPAL ----------------------
void loop() {
  unsigned long now = millis();

  // Lê sensores continuamente mas envia a cada SEND_INTERVAL_MS
  // (Leituras são feitas no momento do envio para consistência)
  if (now - lastSendMillis >= SEND_INTERVAL_MS) {
    lastSendMillis = now;

    // 1) Ultrassônico -> distância e % nível
    float distance_cm = readUltrasonicCM();
    uint8_t nivel_pct = 0;
    if (distance_cm < 0) {
      Serial.println("Ultrassônico: sem leitura válida");
      // manter nivel_pct = 0 (ou poderíamos usar leitura anterior)
    } else {
      nivel_pct = distanceToPercent(distance_cm);
    }

    // 2) DHT
    float temperatura = dht.readTemperature();
    float umidade = dht.readHumidity();
    if (isnan(temperatura) || isnan(umidade)) {
      Serial.println("Erro ao ler DHT");
      temperatura = 0.0;
      umidade = 0.0;
    }

    // 3) LDR (luminosidade)
    uint16_t luminosidade = analogRead(LDR_PIN); // 0-4095
    // 4) PIR
    uint8_t presenca = digitalRead(PIR_PIN) ? 1 : 0;

    // 5) Monta pacote
    packetToSend.nivel_percent = nivel_pct;
    packetToSend.temperatura_c = temperatura;
    packetToSend.umidade_percent = umidade;
    packetToSend.luminosidade = luminosidade;
    packetToSend.presenca = presenca;
    packetToSend.timestamp_ms = now;

    // 6) Exibe no Serial
    Serial.print("Nível do tanque: ");
    Serial.print(nivel_pct);
    Serial.println("%");
    if (nivel_pct < 20) {
      Serial.println("Alerta! Nível de tinta baixo.");
      // LEDs: vermelho ON, verde OFF
      digitalWrite(LED_VERMELHO_PIN, HIGH);
      digitalWrite(LED_VERDE_PIN, LOW);
    } else {
      Serial.println("Operação normal.");
      digitalWrite(LED_VERDE_PIN, HIGH);
      digitalWrite(LED_VERMELHO_PIN, LOW);
    }

    Serial.print("Temperatura: ");
    Serial.print(temperatura);
    Serial.print(" ºC | Umidade: ");
    Serial.print(umidade);
    Serial.println(" %");

    Serial.print("Luminosidade: ");
    Serial.println(luminosidade);

    Serial.print("Presença: ");
    Serial.println(presenca ? "Presença detectada" : "Sem presença");

    // Debug: mostra pacote completo (valores)
    Serial.print("Pacote a enviar: {nivel=");
    Serial.print(packetToSend.nivel_percent);
    Serial.print("%, temp=");
    Serial.print(packetToSend.temperatura_c);
    Serial.print("C, umid=");
    Serial.print(packetToSend.umidade_percent);
    Serial.print("%, luz=");
    Serial.print(packetToSend.luminosidade);
    Serial.print(", pres=");
    Serial.print(packetToSend.presenca);
    Serial.print(", ts=");
    Serial.print(packetToSend.timestamp_ms);
    Serial.println("}");

    // 7) Envia via ESPNOW
    bool sendOk = sendWithRetries(monitorMAC, (uint8_t *)&packetToSend, sizeof(SensorPacket));
    if (sendOk) {
      Serial.println("Pacote enviado (esp_now_send chamado).");
      // Led verde piscará no callback OnDataSent em caso de SUCESSO
    } else {
      Serial.println("Falha no envio ESPNOW (após retries).");
      // Pisca vermelho rapidamente para indicar falha
      for (int i = 0; i < 3; i++) {
        digitalWrite(LED_VERMELHO_PIN, HIGH);
        delay(120);
        digitalWrite(LED_VERMELHO_PIN, LOW);
        delay(80);
      }
    }
  }

  // opcional: comportamento contínuo/baixo consumo entre envios
  delay(10);
}