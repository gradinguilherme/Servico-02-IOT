#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <SPI.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <HTTPClient.h> // Biblioteca para envio HTTP

// ------------------------------------------------------------------
// CONFIGURAÇÃO WI-FI E SERVIDOR (EDITE AQUI)
// ------------------------------------------------------------------
// ------------------------------------------------------------------
// CREDENCIAIS WI-FI (PLACEHOLDERS)
// Substitua "SEU_SSID_AQUI" e "SUA_SENHA_AQUI" pelas credenciais reais.
// Mantenha-as fora de controle de versão em projetos reais (usar por exemplo secrets ou .env).
const char* STASSID = "SEU_SSID_AQUI"; // <-- Edite: SSID da rede 2.4GHz
const char* STAPSK = "SUA_SENHA_AQUI"; // <-- Edite: Senha da rede

// Endereço do Backend Python (IP do seu computador, porta 5000)
// Exemplo: "http://192.168.1.15:5000/api/dados"
// Endpoint da API Flask. Substitua SEU_IP_LOCAL pelo IP da máquina onde roda a API.
// Ex: "http://192.168.0.15:5000/leituras"
String serverName = "http://SEU_IP_LOCAL:5000/leituras"; 

// ------------------------------------------------------------------
// PINAGEM DA MATRIZ - VERIFIQUE ESTES PINOS!
// ------------------------------------------------------------------
#define DATA_PIN 11     // DIN (Data In)
#define CLK_PIN 12      // CLK (Clock)
#define CS_PIN 10       // CS (Chip Select/LOAD)

// ------------------------------------------------------------------
// Hardware do MAX7219
#define HARDWARE_TYPE MD_MAX72XX::GENERIC_HW
#define MAX_DEVICES 1
MD_Parola matriz = MD_Parola(HARDWARE_TYPE, DATA_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);

// ------------------------------------------------------------------
// Estrutura de Dados (Igual ao Emissor)
// ------------------------------------------------------------------
typedef struct __attribute__((packed)) SensorPacket {
    uint8_t nivel_percent;
    float temperatura_c;
    float umidade_percent;
    uint16_t luminosidade;
    uint8_t presenca;
    unsigned long timestamp_ms;
} SensorPacket;

SensorPacket dados;

// Controle de tempo
unsigned long lastRxMillis = 0;
unsigned long lastScreenMillis = 0;
unsigned long lastHttpMillis = 0; // Controle de envio HTTP

const unsigned long TIMEOUT_MS = 5000;
const unsigned long SCREEN_INTERVAL_MS = 2000;
const unsigned long HTTP_INTERVAL_MS = 5000; // Enviar ao banco a cada 5s

int telaAtual = 0;
bool novosDadosParaEnvio = false; // Flag para saber se temos dados novos

// MAC do ESP32 Chão de Fábrica (origem)
// MAC do ESP32 emissor (Chao-de-Fabrica). Use formato hexadecimal dos 6 bytes.
// Para descobrir, carregue um sketch simples e use: Serial.println(WiFi.macAddress());
// PLACEHOLDER (todos 0xFF) - substitua pelos bytes reais do emissor.
uint8_t factoryMAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }; 

// Buffer para a mensagem atual (necessário para o loop não-bloqueante)
char currentMessage[30] = ""; // Inicializado vazio

// ------------------------------------------------------------------
// CALLBACK ESPNOW
// ------------------------------------------------------------------
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
    // Verifica origem
    if (memcmp(info->src_addr, factoryMAC, 6) != 0) return;

    if (len != sizeof(SensorPacket)) return;

    memcpy(&dados, incomingData, sizeof(SensorPacket));
    lastRxMillis = millis();
    novosDadosParaEnvio = true; // Marca que chegaram dados novos
    Serial.println("Dados recebidos");
}

// ------------------------------------------------------------------
// ENVIO HTTP PARA O BACKEND PYTHON
// ------------------------------------------------------------------
void enviarParaBackend() {
    if(WiFi.status() == WL_CONNECTED) {
        HTTPClient http;
        
        http.begin(serverName);
        http.addHeader("Content-Type", "application/json");

        // Montagem manual do JSON (simples e eficiente)
        // Formato esperado pelo Python: nivel_tinta, temperatura, umidade, luminosidade, presenca
        String jsonPayload = "{";
        jsonPayload += "\"nivel_tinta\":" + String(dados.nivel_percent) + ",";
        jsonPayload += "\"temperatura\":" + String(dados.temperatura_c) + ",";
        jsonPayload += "\"umidade\":" + String(dados.umidade_percent) + ",";
        jsonPayload += "\"luminosidade\":" + String(dados.luminosidade) + ",";
        jsonPayload += "\"presenca\":" + String(dados.presenca);
        jsonPayload += "}";

        int httpResponseCode = http.POST(jsonPayload);

        if (httpResponseCode > 0) {
            Serial.print("HTTP Enviado. Codigo: ");
            Serial.println(httpResponseCode);
        } else {
            // Este é o ponto onde o erro -1 (falha de conexão) é reportado
            Serial.print("Erro no envio HTTP: ");
            Serial.println(httpResponseCode);
        }
        http.end();
    } else {
        Serial.println("WiFi desconectado! Nao foi possivel enviar ao DB.");
    }
}

// FUNÇÃO DE EXIBIÇÃO NÃO-BLOQUEANTE
void exibirMensagem(const char *msg) {
    // CORREÇÃO: Usamos displayText em vez de setScrollData.
    // Parâmetros: texto, alinhamento (PA_CENTER), velocidade (40), tempo de pausa (0), efeito de entrada/saída (PA_SCROLL_LEFT).
    matriz.displayText(msg, PA_CENTER, 40, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
}

// ------------------------------------------------------------------
// SETUP
// ------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    delay(200);

    matriz.begin();
    // Aumenta a intensidade (brilho) para garantir visibilidade.
    matriz.setIntensity(5); // Nível de brilho de 0 (min) a 15 (max)
    delay(500); // Pequeno atraso para estabilização do display
    
    // Mensagem de inicialização da matriz (agora não-bloqueante)
    // CORREÇÃO: Substitui setTextBuffer/setScrollData por displayText
    matriz.displayText("WIFI...", PA_CENTER, 50, 0, PA_NO_EFFECT, PA_NO_EFFECT); 
    
    // 1. Conexão Wi-Fi (Station Mode)
    WiFi.mode(WIFI_AP_STA); // Mantido o modo Misto
    WiFi.begin(STASSID, STAPSK);

    // Avisos se placeholders não foram trocados
    if (String(STASSID) == "SEU_SSID_AQUI" || String(STAPSK) == "SUA_SENHA_AQUI") {
        Serial.println("[AVISO] Configure STASSID/STAPSK antes de usar o projeto.");
    }
    if (serverName.indexOf("SEU_IP_LOCAL") >= 0) {
        Serial.println("[AVISO] Substitua SEU_IP_LOCAL pelo IP real da API Flask.");
    }
    bool macPlaceholder = true;
    for (int i = 0; i < 6; i++) { if (factoryMAC[i] != 0xFF) { macPlaceholder = false; break; } }
    if (macPlaceholder) {
        Serial.println("[AVISO] Substitua factoryMAC[] pelos bytes reais do emissor (Chao-de-Fabrica).");
    }

    Serial.print("Conectando ao WiFi");
    unsigned long startWifi = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startWifi < 10000) {
        Serial.print(".");
        delay(500);
        // NECESSÁRIO: Chama displayAnimate para manter a mensagem "WIFI..." visível
        matriz.displayAnimate(); 
    }
    
    if(WiFi.status() == WL_CONNECTED) {
        Serial.println("\nWiFi Conectado!");
        Serial.print("IP: "); Serial.println(WiFi.localIP());
        
        // Configura nova mensagem de sucesso
        // CORREÇÃO: Substitui setTextBuffer/setScrollData por displayText
        matriz.displayText("OK", PA_CENTER, 50, 0, PA_NO_EFFECT, PA_NO_EFFECT);

    } else {
        Serial.println("\nFalha no WiFi (continuando apenas com ESPNOW)");
        
        // Configura nova mensagem de erro
        // CORREÇÃO: Substitui setTextBuffer/setScrollData por displayText
        matriz.displayText("ERR", PA_CENTER, 50, 0, PA_NO_EFFECT, PA_NO_EFFECT);
    }
    // A matriz.displayAnimate() será chamada no loop para exibir o "OK" ou "ERR"

    // 2. Inicializa ESPNOW
    if (esp_now_init() != ESP_OK) {
        Serial.println("Erro ESPNOW");
        ESP.restart();
    }
    esp_now_register_recv_cb(OnDataRecv);
    
    Serial.println("Sistema Iniciado.");
    // Inicializa o tempo para evitar timeout imediato de "SEM SINAL"
    lastRxMillis = millis(); 
}

// ------------------------------------------------------------------
// LOOP
// ------------------------------------------------------------------
void loop() {
    unsigned long now = millis();

    // A. Controla a animação do display (DEVE SER CHAMADO CONTINUAMENTE)
    // Se a animação terminar, o bloco interno é executado para mudar de tela.
    if (matriz.displayAnimate()) {
        // 1. Timeout ESPNOW (Sem dados do chão de fábrica)
        if (now - lastRxMillis > TIMEOUT_MS) {
            // Se não há dados recentes, exibe mensagem de erro
            if (strcmp(currentMessage, "SEM SINAL") != 0) { // Evita reexibir se já estiver mostrando
                strcpy(currentMessage, "SEM SINAL");
                exibirMensagem(currentMessage);
            }
            novosDadosParaEnvio = false; 
        } else if (now - lastScreenMillis >= SCREEN_INTERVAL_MS) {
            // 2. Ciclo de Telas da Matriz (apenas se há dados válidos)
            lastScreenMillis = now;
            char buffer[30];

            switch (telaAtual) {
                case 0: snprintf(buffer, sizeof(buffer), "NVL %d%%", dados.nivel_percent); break;
                case 1: snprintf(buffer, sizeof(buffer), "TMP %.1fC", dados.temperatura_c); break;
                case 2: snprintf(buffer, sizeof(buffer), "UMD %.1f%%", dados.umidade_percent); break;
                case 3: snprintf(buffer, sizeof(buffer), "LUX %d", dados.luminosidade); break;
                case 4: snprintf(buffer, sizeof(buffer), "PRS %s", dados.presenca ? "SIM" : "NAO"); break;
            }
            
            strcpy(currentMessage, buffer);
            exibirMensagem(currentMessage);

            telaAtual++;
            if (telaAtual > 4) telaAtual = 0;
        }
    }

    // 3. Envio para o Backend (Controle de fluxo)
    if (novosDadosParaEnvio && (now - lastHttpMillis > HTTP_INTERVAL_MS)) {
        enviarParaBackend();
        lastHttpMillis = now;
        novosDadosParaEnvio = false; // Aguarda próxima atualização do sensor
    }
}