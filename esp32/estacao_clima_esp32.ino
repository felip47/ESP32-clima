#include <WiFi.h>
#include <WebServer.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <DHT.h>

const char* WIFI_SSID  = "NOME_DO_WIFI";
const char* WIFI_SENHA = "SENHA_DO_WIFI";

const char* TELEGRAM_TOKEN   = "COLE_SEU_TOKEN";
const char* TELEGRAM_CHAT_ID = "COLE_SEU_CHAT_ID";

#define DHT_PIN  4
#define DHT_TIPO DHT11

const float LIMITE_ATENCAO    = 30.0;
const float LIMITE_ALERTA     = 20.0;
const float LIMITE_EMERGENCIA = 12.0;
const float HISTERESE         = 2.0;

const int TAM_HIST = 90;
const unsigned long INTERVALO_LEITURA = 2000;

const unsigned long DURACAO_SIMULACAO = 60000;
const float UMIDADE_SIMULADA = 15.0;

DHT dht(DHT_PIN, DHT_TIPO);
WebServer server(80);

float temperatura = NAN, umidade = NAN, sensacao = NAN;
float tMin = NAN, tMax = NAN, uMin = NAN, uMax = NAN;

float histT[TAM_HIST];
float histU[TAM_HIST];
int histQtd = 0;
int histInicio = 0;

int nivel = 0;
bool simulando = false;
unsigned long inicioSimulacao = 0;
unsigned long ultimaLeitura = 0;

const char PAGINA[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Estação Climática ESP32</title>
<style>
  *{box-sizing:border-box}
  body{font-family:Arial,sans-serif;background:#0f172a;color:#f1f5f9;margin:0;padding:20px;
       display:flex;flex-direction:column;align-items:center}
  .wrap{width:100%;max-width:520px}
  h1{font-size:1.5rem;margin:0 0 2px;text-align:center}
  p.sub{color:#94a3b8;margin:0 0 16px;text-align:center}
  #status{border-radius:14px;padding:14px 16px;margin-bottom:14px;font-weight:bold;text-align:center;
          transition:background .3s}
  #status small{display:block;font-weight:normal;margin-top:4px;opacity:.9}
  .cards{display:grid;grid-template-columns:1fr 1fr;gap:12px}
  .card{background:#1e293b;border-radius:14px;padding:16px;text-align:center}
  .rotulo{color:#94a3b8;font-size:.85rem}
  .valor{font-size:2.6rem;font-weight:bold;line-height:1.1}
  .temp{color:#f97316}.umid{color:#38bdf8}
  .extra{color:#94a3b8;font-size:.8rem;margin-top:6px}
  .graf{background:#1e293b;border-radius:14px;padding:12px 14px;margin-top:12px}
  .graf .rotulo{margin-bottom:6px}
  canvas{width:100%;height:110px;display:block}
  button{margin-top:14px;width:100%;padding:12px;border:0;border-radius:12px;font-size:1rem;
         background:#334155;color:#f1f5f9;cursor:pointer}
  button.ativo{background:#b45309}
  #rodape{margin-top:12px;color:#94a3b8;font-size:.8rem;text-align:center}
  #sim{display:none;background:#b45309;color:#fff;border-radius:8px;padding:2px 8px;font-size:.75rem;
       margin-left:6px;vertical-align:middle}
</style>
</head>
<body>
<div class="wrap">
  <h1>🌡️ Estação Climática <span id="sim">SIMULAÇÃO</span></h1>
  <p class="sub">ESP32 + sensor DHT</p>

  <div id="status">Conectando...</div>

  <div class="cards">
    <div class="card">
      <div class="rotulo">Temperatura</div>
      <div class="valor temp"><span id="t">--</span><small style="font-size:1rem">°C</small></div>
      <div class="extra">Sensação: <b id="s">--</b> °C</div>
      <div class="extra">Mín <span id="tmin">--</span> · Máx <span id="tmax">--</span></div>
    </div>
    <div class="card">
      <div class="rotulo">Umidade</div>
      <div class="valor umid"><span id="u">--</span><small style="font-size:1rem">%</small></div>
      <div class="extra">&nbsp;</div>
      <div class="extra">Mín <span id="umin">--</span> · Máx <span id="umax">--</span></div>
    </div>
  </div>

  <div class="graf">
    <div class="rotulo">Temperatura (últimos 3 min)</div>
    <canvas id="gt"></canvas>
  </div>
  <div class="graf">
    <div class="rotulo">Umidade (linha tracejada = 30%)</div>
    <canvas id="gu"></canvas>
  </div>

  <button id="btnSim" onclick="simular()">Simular ar seco (demo)</button>
  <div id="rodape">--</div>
</div>

<script>
const NIVEIS = [
  {cor:'#15803d', txt:'Umidade adequada', dica:'Tudo certo por aqui.'},
  {cor:'#a16207', txt:'Atenção: ar seco', dica:'Beba água e evite exercícios entre 11h e 17h.'},
  {cor:'#c2410c', txt:'Alerta: ar muito seco', dica:'Hidrate-se, use umidificador e evite esforço ao ar livre.'},
  {cor:'#b91c1c', txt:'Emergência: umidade crítica', dica:'Evite atividades ao ar livre e mantenha ambientes umidificados.'}
];

function fmt(v, casas){ return (v === null || v === undefined) ? '--' : v.toFixed(casas); }

function grafico(id, dados, cor, limite){
  const c = document.getElementById(id);
  const dpr = window.devicePixelRatio || 1;
  const w = c.clientWidth, h = c.clientHeight;
  c.width = w * dpr; c.height = h * dpr;
  const g = c.getContext('2d');
  g.scale(dpr, dpr);
  g.clearRect(0, 0, w, h);
  if (dados.length < 2) return;

  const realMin = Math.min(...dados), realMax = Math.max(...dados);
  let mn = realMin, mx = realMax;
  if (limite !== undefined) { mn = Math.min(mn, limite); mx = Math.max(mx, limite); }
  if (mx - mn < 2) { const m = (mx + mn) / 2; mn = m - 1; mx = m + 1; }
  const pad = (mx - mn) * 0.15; mn -= pad; mx += pad;

  const y = v => h - ((v - mn) / (mx - mn)) * h;
  const x = i => i * (w / (dados.length - 1));

  if (limite !== undefined) {
    g.strokeStyle = '#64748b'; g.setLineDash([5, 5]); g.lineWidth = 1;
    g.beginPath(); g.moveTo(0, y(limite)); g.lineTo(w, y(limite)); g.stroke();
    g.setLineDash([]);
  }

  g.strokeStyle = cor; g.lineWidth = 2; g.lineJoin = 'round';
  g.beginPath();
  dados.forEach((v, i) => i ? g.lineTo(x(i), y(v)) : g.moveTo(x(i), y(v)));
  g.stroke();

  g.fillStyle = '#94a3b8'; g.font = '11px Arial';
  g.fillText(realMax.toFixed(1), 2, 12);
  g.fillText(realMin.toFixed(1), 2, h - 3);
}

async function atualizar(){
  try {
    const d = await (await fetch('/dados')).json();
    if (!d.ok) { document.getElementById('status').textContent = 'Erro ao ler o sensor'; return; }

    document.getElementById('t').textContent = fmt(d.temperatura, 1);
    document.getElementById('u').textContent = fmt(d.umidade, 0);
    document.getElementById('s').textContent = fmt(d.sensacao, 1);
    document.getElementById('tmin').textContent = fmt(d.tMin, 1);
    document.getElementById('tmax').textContent = fmt(d.tMax, 1);
    document.getElementById('umin').textContent = fmt(d.uMin, 0);
    document.getElementById('umax').textContent = fmt(d.uMax, 0);

    const n = NIVEIS[d.nivel];
    const st = document.getElementById('status');
    st.style.background = n.cor;
    st.innerHTML = n.txt + '<small>' + n.dica + '</small>';

    document.getElementById('sim').style.display = d.simulando ? 'inline' : 'none';
    const b = document.getElementById('btnSim');
    b.textContent = d.simulando ? 'Parar simulação (' + d.simRestante + ' s)' : 'Simular ar seco (demo)';
    b.className = d.simulando ? 'ativo' : '';

    grafico('gt', d.histT, '#f97316');
    grafico('gu', d.histU, '#38bdf8', 30);

    document.getElementById('rodape').textContent =
      'Atualizado às ' + new Date().toLocaleTimeString('pt-BR');
  } catch (e) {
    document.getElementById('status').textContent = 'Sem conexão com o ESP32';
    document.getElementById('status').style.background = '#334155';
  }
}

async function simular(){
  try { await fetch('/simular'); } catch (e) {}
  atualizar();
}

atualizar();
setInterval(atualizar, 2000);
</script>
</body>
</html>
)rawliteral";

bool telegramConfigurado() {
  return !String(TELEGRAM_TOKEN).startsWith("COLE") && !String(TELEGRAM_CHAT_ID).startsWith("COLE");
}

bool enviarTelegram(const String& texto) {
  if (!telegramConfigurado() || WiFi.status() != WL_CONNECTED) return false;

  WiFiClientSecure cliente;
  cliente.setInsecure();

  HTTPClient http;
  String url = String("https://api.telegram.org/bot") + TELEGRAM_TOKEN + "/sendMessage";
  if (!http.begin(cliente, url)) return false;

  http.addHeader("Content-Type", "application/json");
  String corpo = String("{\"chat_id\":\"") + TELEGRAM_CHAT_ID + "\",\"text\":\"" + texto + "\"}";
  int codigo = http.POST(corpo);
  http.end();

  Serial.printf("Telegram: HTTP %d\n", codigo);
  return codigo == 200;
}

void avisarMudancaDeNivel() {
  String prefixo = simulando ? "[SIMULAÇÃO] " : "";
  String u = String(umidade, 0) + "%";
  String msg;

  switch (nivel) {
    case 0: msg = "✅ Umidade normalizada: " + u + "."; break;
    case 1: msg = "⚠️ Atenção: umidade em " + u + " (abaixo de 30%). Beba água e evite exercícios ao ar livre."; break;
    case 2: msg = "🟠 Alerta: umidade em " + u + " (abaixo de 20%). Hidrate-se e use umidificador."; break;
    case 3: msg = "🔴 Emergência: umidade em " + u + " (abaixo de 12%). Evite atividades ao ar livre!"; break;
  }
  enviarTelegram(prefixo + msg + " Temp: " + String(temperatura, 1) + " °C.");
}

int calcularNivel(float u, int atual) {
  int bruto = 0;
  if (u < LIMITE_EMERGENCIA)   bruto = 3;
  else if (u < LIMITE_ALERTA)  bruto = 2;
  else if (u < LIMITE_ATENCAO) bruto = 1;

  if (bruto >= atual) return bruto;

  const float limites[] = {0, LIMITE_ATENCAO, LIMITE_ALERTA, LIMITE_EMERGENCIA};
  int n = atual;
  while (n > bruto && u >= limites[n] + HISTERESE) n--;
  return n;
}

void guardarHistorico(float t, float u) {
  int pos = (histInicio + histQtd) % TAM_HIST;
  if (histQtd < TAM_HIST) {
    histQtd++;
  } else {
    pos = histInicio;
    histInicio = (histInicio + 1) % TAM_HIST;
  }
  histT[pos] = t;
  histU[pos] = u;
}

void lerSensor() {
  float t = dht.readTemperature();
  float u = dht.readHumidity();
  if (isnan(t) || isnan(u)) {
    Serial.println("Falha ao ler o DHT - confira a ligação.");
    return;
  }

  if (isnan(tMin) || t < tMin) tMin = t;
  if (isnan(tMax) || t > tMax) tMax = t;
  if (isnan(uMin) || u < uMin) uMin = u;
  if (isnan(uMax) || u > uMax) uMax = u;

  if (simulando) u = UMIDADE_SIMULADA;

  temperatura = t;
  umidade = u;
  sensacao = dht.computeHeatIndex(t, u, false);
  guardarHistorico(t, u);

  Serial.printf("Temp: %.1f °C | Umid: %.0f %% | Sensação: %.1f °C%s\n",
                t, u, sensacao, simulando ? " [SIMULAÇÃO]" : "");

  int novo = calcularNivel(u, nivel);
  if (novo != nivel) {
    nivel = novo;
    avisarMudancaDeNivel();
  }
}

String num(float v, int casas) {
  return isnan(v) ? String("null") : String(v, casas);
}

void rotaPagina() {
  server.send_P(200, "text/html", PAGINA);
}

void rotaDados() {
  if (isnan(temperatura) || isnan(umidade)) {
    server.send(200, "application/json", "{\"ok\":false}");
    return;
  }

  String j;
  j.reserve(1800);
  j += "{\"ok\":true";
  j += ",\"temperatura\":" + num(temperatura, 1);
  j += ",\"umidade\":" + num(umidade, 1);
  j += ",\"sensacao\":" + num(sensacao, 1);
  j += ",\"tMin\":" + num(tMin, 1) + ",\"tMax\":" + num(tMax, 1);
  j += ",\"uMin\":" + num(uMin, 1) + ",\"uMax\":" + num(uMax, 1);
  j += ",\"nivel\":" + String(nivel);
  j += ",\"simulando\":" + String(simulando ? "true" : "false");

  long restante = 0;
  if (simulando) restante = (long)(DURACAO_SIMULACAO - (millis() - inicioSimulacao)) / 1000;
  j += ",\"simRestante\":" + String(restante < 0 ? 0 : restante);

  j += ",\"histT\":[";
  for (int i = 0; i < histQtd; i++) {
    if (i) j += ",";
    j += String(histT[(histInicio + i) % TAM_HIST], 1);
  }
  j += "],\"histU\":[";
  for (int i = 0; i < histQtd; i++) {
    if (i) j += ",";
    j += String(histU[(histInicio + i) % TAM_HIST], 1);
  }
  j += "]}";

  server.send(200, "application/json", j);
}

void rotaSimular() {
  simulando = !simulando;
  if (simulando) inicioSimulacao = millis();
  Serial.println(simulando ? "Simulação de ar seco LIGADA" : "Simulação DESLIGADA");
  server.send(200, "application/json", "{\"ok\":true}");
}

void setup() {
  Serial.begin(115200);
  dht.begin();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  Serial.print("Conectando ao Wi-Fi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("Pronto! Abra no navegador: http://");
  Serial.println(WiFi.localIP());

  server.on("/", rotaPagina);
  server.on("/dados", rotaDados);
  server.on("/simular", rotaSimular);
  server.begin();

  if (telegramConfigurado()) {
    enviarTelegram("🌡️ Estação climática ligada! Página: http://" + WiFi.localIP().toString());
  } else {
    Serial.println("Telegram não configurado (alertas só na página).");
  }

  delay(2000);
  lerSensor();
  ultimaLeitura = millis();
}

void loop() {
  server.handleClient();

  if (simulando && millis() - inicioSimulacao >= DURACAO_SIMULACAO) {
    simulando = false;
    Serial.println("Simulação terminou.");
  }

  if (millis() - ultimaLeitura >= INTERVALO_LEITURA) {
    ultimaLeitura = millis();
    lerSensor();
  }
}
