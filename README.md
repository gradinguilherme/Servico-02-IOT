# Servico-02-IOT

Sistema IoT composto por dois ESP32 comunicando-se via ESP-NOW e uma API Flask que persiste leituras em MongoDB. O objetivo é monitorar um "chão de fábrica" (sensores ambientais e nível de tanque) e exibir as leituras em um painel de LEDs, além de armazená-las.

## Arquitetura
```
[Sensores + ESP32 Emissor (Chao-de-Fabrica)] --ESP-NOW--> [ESP32 Monitor (Led-Fabrica)] --HTTP--> [API Flask] --MongoDB--> [Consulta/Visualização]
```
- `Chao-de-Fabrica.ino`: Lê sensores (Ultrassônico, DHT11, LDR, PIR) e envia pacote estruturado via ESP-NOW.
- `Led-Fabrica.ino`: Recebe pacote, exibe valores em matriz MAX7219 e encaminha via HTTP POST para a API.
- `API/api_robo.py`: Flask + PyMongo, expõe endpoints `GET /`, `GET /leituras`, `POST /leituras` para armazenar e consultar últimas leituras.

## Hardware
ESP32 (2 unidades):
- Emissor: sensores ligados aos pinos conforme comentários no código (`Chao-de-Fabrica.ino`).
  - Ultrassônico (Trig/Echo)
  - DHT11 (temperatura/umidade)
  - LDR (luminosidade - ADC)
  - PIR (presença)
  - LEDs indicativos (verde/vermelho)
- Monitor: matriz de LEDs MAX7219 (definição de pinos em `Led-Fabrica.ino`).

## Comunicação e Pacote
Estrutura (packed) comum aos dois firmwares:
```
typedef struct {
  uint8_t  nivel_percent;    // 0-100% (derivado da distância ultrassônica)
  float    temperatura_c;    // °C
  float    umidade_percent;  // %
  uint16_t luminosidade;     // 0-4095
  uint8_t  presenca;         // 0 ou 1
  unsigned long timestamp_ms;// millis() origem
} SensorPacket;
```
Intervalo de envio: ~2 segundos pelo emissor.
O monitor cicla telas a cada 2 segundos e envia HTTP a cada 5 segundos (se novos dados).

## Configuração de Credenciais (IMPORTANTE)
Para evitar exposição de dados sensíveis, os arquivos `.ino` foram ajustados com placeholders:
- Wi-Fi: `STASSID = "SEU_SSID_AQUI"`, `STAPSK = "SUA_SENHA_AQUI"` (em `Led-Fabrica.ino`).
- API: `serverName = "http://SEU_IP_LOCAL:5000/leituras"`.
- MACs ESP-NOW: ambos usam `{0xFF,...}` como placeholder:
  - Emissor precisa do MAC do monitor em `Chao-de-Fabrica.ino` (`monitorMAC`).
  - Monitor precisa do MAC do emissor em `Led-Fabrica.ino` (`factoryMAC`).

### Como obter o MAC real do seu ESP32
Carregue um sketch simples:
```cpp
#include <WiFi.h>
void setup(){ Serial.begin(115200); WiFi.mode(WIFI_STA); Serial.println(WiFi.macAddress()); }
void loop(){}
```
Anote o endereço (formato `AA:BB:CC:DD:EE:FF`) e converta para o array hexadecimal:
```
uint8_t monitorMAC[6] = { 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF };
```
Substitua os placeholders em ambos os códigos conforme o papel de cada placa.

## Preparação do Ambiente Arduino
1. Instale as bibliotecas (Gerenciador de Bibliotecas):
   - `DHT sensor library`
   - `Ultrasonic` (ou a utilizada no código)
   - `ESP32` core (via Board Manager)
   - `MD_MAX72XX` e `MD_Parola`
2. Selecione a placa correta: `ESP32 Dev Module` (ou equivalente).
3. Ajuste pinos conforme seu circuito.
4. Substitua placeholders de Wi-Fi, MAC e API.
5. Faça upload primeiro do emissor (`Chao-de-Fabrica.ino`), depois do monitor (`Led-Fabrica.ino`).

## Execução da API Flask
### Opção 1: Python Local
Pré-requisitos: Python 3.10+.
```bash
cd API
python -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
export MONGO_URI="mongodb+srv://usuario:senha@cluster-host/db-name?retryWrites=true&w=majority"
python api_robo.py
```
A API rodará em `http://0.0.0.0:5000`.

### Opção 2: Docker / Docker Compose
Edite `docker-compose.yml` substituindo `<username>`, `<password>`, `<database>` na `MONGO_URI` ou ajuste para seu Mongo local.
```bash
cd API
docker compose up -d --build
```
Verifique logs:
```bash
docker logs -f robo_explorador_api
```

## Endpoints da API
| Método | Rota        | Descrição                          |
|--------|-------------|------------------------------------|
| GET    | `/`         | Últimas 100 leituras               |
| GET    | `/leituras` | Últimas 100 leituras               |
| POST   | `/leituras` | Insere leitura JSON (gera timestamp)|

### Exemplo de POST manual
```bash
curl -X POST http://localhost:5000/leituras \
  -H 'Content-Type: application/json' \
  -d '{"nivel_tinta":50,"temperatura":25.2,"umidade":60,"luminosidade":300,"presenca":1}'
```
Resposta esperada:
```json
{
  "mensagem": "Leitura armazenada com sucesso!",
  "id_inserido": "...",
  "timestamp_utilizado": "2025-12-01T12:34:56.000000"
}
```

## Fluxo de Dados
1. Emissor calcula nível do tanque a partir do sensor ultrassônico (distância -> porcentagem).
2. Coleta temperatura e umidade (DHT), luminosidade (LDR), presença (PIR) e timestamp local.
3. Monta `SensorPacket` e envia via ESP-NOW ao monitor.
4. Monitor recebe, agenda exibição cíclica na matriz (nível, temperatura, umidade, luminosidade, presença).
5. A cada intervalo, se há dados novos, envia JSON para a API.
6. API insere no MongoDB com timestamp (se não enviado pelo pacote) e permite consulta.

## LED / Alertas
- Emissor: LED vermelho acende quando nível < 20% ou falha de envio; LED verde em operação normal.
- Monitor: exibe mensagens de status inicial (`WIFI...`, `OK`, `ERR`), depois alterna telas ou mostra `SEM SINAL` em caso de timeout ESP-NOW (>5s sem dados).

## Segurança e Boas Práticas
- Não commit credenciais reais: mantenha placeholders.
- Use rede 2.4GHz (ESP32 não suporta 5GHz).
- Em produção: considerar TLS, autenticação na API e filtrar origem dos POSTs.
- Rate limiting ou fila (MQTT, etc.) pode ser adotado se a escala crescer.

## Licença
Uso educacional/demonstrativo. Ajuste conforme necessidade do seu projeto.