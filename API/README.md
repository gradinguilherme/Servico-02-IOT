# API Robo Explorador

API Flask para receber leituras do ESP32 e salvar no MongoDB.

## Requisitos
- Python 3.11+
- pip
- MongoDB Atlas (ou instância MongoDB acessível)

## Instalação e execução
```powershell
cd C:\Users\Acer\Desktop\Robo-explorador-\API
python -m venv venv
.\venv\Scripts\Activate.ps1
pip install -r requirements.txt
# Configure o .env
copy .env.example .env
# Edite o arquivo .env com sua MONGO_URI
# Rode a API
python api_robo.py
```

## Variáveis de ambiente
Crie um arquivo `.env` baseado em `.env.example`:
```
MONGO_URI=mongodb+srv://usuario:senha@cluster-host/db-name?retryWrites=true&w=majority
```

## Endpoints
- `GET /` → últimas 100 leituras
- `GET /leituras` → últimas 100 leituras
- `POST /leituras` → insere leitura

Exemplo de POST:
```powershell
curl -Method POST -Uri "http://localhost:5000/leituras" -Headers @{"Content-Type"="application/json"} -Body '{"nivel_tinta":50,"temperatura":25.2,"umidade":60,"luminosidade":300,"presenca":1}'
```

## Docker (opcional)
```powershell
cd C:\Users\Acer\Desktop\Robo-explorador-\API
docker compose up -d
```

## Observações
- Não instale o pacote `bson` separado; o `pymongo` já inclui o módulo `bson` correto.
- A API gera `timestamp` automaticamente se o payload não incluir.
