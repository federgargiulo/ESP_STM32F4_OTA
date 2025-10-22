#include "protocol_via_uart.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <MD5Builder.h> // (presente in progetto, non usato qui direttamente)

// ----------------------------------------------------------------------------
// Stato interno per cronometro legacy (una sola istanza nel firmware)
namespace {
  uint32_t s_startTimeMs = 0;
}
// ----------------------------------------------------------------------------

ProtocolViaUart::ProtocolViaUart()
{
  this->eventManager  = nullptr;
  this->uartHandler   = nullptr;
  this->timeRem       = 0;
  this->timeConsumed  = 0;
  this->isEnabled     = false;
  this->treatment     = "";
}

// ----------------------------------------------------------------------------

void ProtocolViaUart::begin(EventManager* eventManager, Preferences* prefs, UartHandler* uartHandler)
{
  this->eventManager = eventManager;
  this->uartHandler  = uartHandler; // assegna l’UART handler (mancava)

  // Credenziali dal NVS
  this->username       = prefs->getString("newPPUUser", "");
  this->devicePassword = prefs->getString("newPPUPass", "");

  // Endpoint server (da defines.h)
  this->serverURL_getRemaining   = API_PROTOCOL_GET_REMAINING_TIME;
  this->serverURL_setConsumedTime = API_PROTOCOL_SET_CONSUMED_TIME;
  

  Serial.printf("📋 Username: %s\r\n", this->username.c_str());
  Serial.println("✅ Protocol via UART initialized"); 
}

void ProtocolViaUart::PrintUser()  {
  Serial.printf("📋 Username: %s\r\n", this->username.c_str());
  Serial.printf("🔑 Password: %s\r\n", this->devicePassword.c_str());
}

void ProtocolViaUart::updateCredentials(const String& user, const String& pass) {
  this->username       = user;
  this->devicePassword = pass;
  Serial.println("🔁 Protocol UART credentials updated (in-memory)");
}

// ----------------------------------------------------------------------------
// EVT_PROTOCOL_REQ_GET_TIME → chiamata REST + risposta UART "TME:<sec>"

int ProtocolViaUart::getRemainingTime()
{
  int rc = -1;
  int rem = 0;
  bool enabled = false;

  HTTPClient http;
  http.begin(this->serverURL_getRemaining);
  http.addHeader("Content-Type", "application/json");

  StaticJsonDocument<256> req;
  req["username"] = this->username;
  req["password"] = this->devicePassword;

  String body; 
  serializeJson(req, body);
  
  int code = http.POST(body);
  

  if (code > 0) {
    String resp = http.getString();
    StaticJsonDocument<384> js;
    DeserializationError err = deserializeJson(js, resp);
    if (!err && String((const char*)js["status"]) == "success") {
      rem     = js["time_remaining"] | 0;
      enabled = js["enabled"]        | false;
      rc = 0;
    } else {
      // fall-through: rem = 0
    }
  }
  http.end();
 
  this->timeRem   = rem;
  this->isEnabled = enabled;
  Serial.printf("⏳ Remaining time: %d sec (enabled=%d)\r\n", this->timeRem, this->isEnabled);
  // Risposta UART identica al progetto storico: "TME:<sec>/"
  if (this->uartHandler) {
    char msg[32];
    //snprintf(buf, sizeof(buf), "TME:%d", this->timeRem);

    msg[0] = 0x02;
    msg[1] = 1+ sprintf((char *)&(msg[2]),"TME:%d", this->timeRem);
    //Serial.printf("Sending via UART tempo: %d, stringa:  %s\r\n", this->timeRem, (char *)&(msg[2]));
    //Serial.printf("Full message (with STX and length): %s\r\n", (char *)&(msg[0]));
    this->uartHandler->sendMessage(msg); // framing/chk + '/' by UartHandler
  }

  // Eventi
  if (this->eventManager) {
    this->eventManager->queueEvent(EventManager::kEventUser0,
      (rc == 0) ? EVT_PROTOCOL_GET_TIME_SUCCESS : EVT_PROTOCOL_GET_TIME_FAILURE);
  }
  return rc;
}

// ----------------------------------------------------------------------------
// EVT_PROTOCOL_REQ_REGISTER_TREATMENT → POST set-consumed-time
// • Su successo invia "ACKCNN/"
// • Se utente non abilitato → nessuna richiesta al server (come da richiesta)

int ProtocolViaUart::sendConsumedTime()
{
  // Se l’utente risulta non abilitato dall’ultima GET_TIME → non inviare nulla
  Serial.printf("Invio tempo consumato: %d sec (enabled=%d)\r\n", this->timeConsumed, this->isEnabled);
  /*if (!this->isEnabled) {
    if (this->eventManager) {
      this->eventManager->queueEvent(EventManager::kEventUser0, EVT_PROTOCOL_SEND_TIME_FAILURE);
    }
    return -1;
  }
*/
  int rc = -1;

  HTTPClient http;
  http.begin(this->serverURL_setConsumedTime);
  http.setTimeout(6000);
  http.addHeader("Content-Type", "application/json");

  StaticJsonDocument<256> req;
  req["username"]      = this->username;
  req["password"]      = this->devicePassword;
  req["time_consumed"] = this->timeConsumed;
  req["treatment"]     = this->treatment;

  String json; serializeJson(req, json);
  int code = http.POST(json);
  if (code == 200) {
    rc = 0;
  }
  http.end();
  Serial.printf("📤 SET_CONSUMED_TIME http code: %d\r\n", code);

  // Risposta UART solo su successo (compatibilità vecchio: ACKCNN)
  if (rc == 0 && this->uartHandler) {
    char msg[32];
        msg[0] = 0x02;
        msg[1] = 1+ sprintf((char *)&(msg[2]), "ACKCNN");  
        Serial.printf("Sending via UART: %s\r\n", (char *)&(msg[0]));
        this->uartHandler->sendMessage(msg);
  }

  if (this->eventManager) {
    this->eventManager->queueEvent(EventManager::kEventUser0,
      (rc == 0) ? EVT_PROTOCOL_SEND_TIME_SUCCESS : EVT_PROTOCOL_SEND_TIME_FAILURE);
  }
  return rc;
}

// ----------------------------------------------------------------------------
// Dispatcher dei comandi UART (payload split su "/:" da UartHandler)
// Comandi storici supportati: TIME, START:<treat>, STOP, STONGO, CONN
// (alias moderni opzionali: GET_TIME, REGISTER_TREATMENT:<treat>:<sec>)

void ProtocolViaUart::handleGetTimeCommand(char** /*tokens*/, int /*tokenCount*/)
{
  if (this->eventManager) {
    this->eventManager->queueEvent(EventManager::kEventUser0, EVT_PROTOCOL_REQ_GET_TIME);
  }
}

void ProtocolViaUart::handleRegisterTreatmentCommand(char** tokens, int tokenCount)
{
  if (!tokens || tokenCount <= 0 || tokens[0] == nullptr) {
    Serial.println("handleRegisterTreatmentCommand: no tokens");
    return;
  }

  const char* cmd = tokens[0];

  // ---- Legacy: START:<treat>
  if (strcmp(cmd, "START") == 0) {
    s_startTimeMs = millis();
    this->treatment = (tokenCount > 1 && tokens[1]) ? String(tokens[1]) : String("");
    Serial.printf("START (treatment=%s)\r\n", this->treatment.c_str());
    // nessuna risposta UART qui (comportamento storico)
    return;
  }

  // ---- Legacy: STOP  /  STONGO
  if ((strcmp(cmd, "STOP") == 0) || (strcmp(cmd, "STONGO") == 0)) {
    if (s_startTimeMs != 0) {
      uint32_t nowMs = millis();
      this->timeConsumed = (int)((nowMs - s_startTimeMs) / 1000UL);
    } else {
      this->timeConsumed = 0; // nessun START precedente
    }
    Serial.printf("%s: consumed=%d sec (treatment=%s)\r\n",
                  cmd, this->timeConsumed, this->treatment.c_str());

    // Trigger dell’evento che porta a sendConsumedTime()
    if (this->eventManager) {
      this->eventManager->queueEvent(EventManager::kEventUser0, EVT_PROTOCOL_REQ_REGISTER_TREATMENT);
    }

    // STONGO → riparte il cronometro
    if (strcmp(cmd, "STONGO") == 0) {
      s_startTimeMs = millis();
    } else {
      s_startTimeMs = 0;
    }
    return;
  }

  // ---- Legacy: CONN → "CNN:<0|1|2>/"
  if (strcmp(cmd, "CONN") == 0) {
    Serial.println("comando ricevuto CONN: checking WiFi status...");
    int level = 0; // 0 = no WiFi
    if (WiFi.status() == WL_CONNECTED) {
      level = 1;   // 1 = WiFi OK
      // 2 = WiFi + backend OK (test minimo via get-remaining-time)
      Serial.printf("CONN: Provo con le seguenti credenziali:\r\n");
      this->PrintUser();
      HTTPClient http;
      http.begin(this->serverURL_getRemaining);
      Serial.printf("CONN: sending get-remaining-time request to %s", this->serverURL_getRemaining.c_str());
      http.addHeader("Content-Type", "application/json");
      StaticJsonDocument<192> j;
      j["username"] = this->username;
      j["password"] = this->devicePassword;
      
      String b; 
      serializeJson(j, b);
      Serial.printf("CONN: get-remaining-time request body: %s\r\n", b.c_str());
      int code = http.POST(b);
      Serial.printf("CONN: get-remaining-time returned code %d\r\n", code);
      if (code == 200){
         level = 2;
      
        String resp = http.getString();
        StaticJsonDocument<384> js;
        DeserializationError err = deserializeJson(js, resp);
        Serial.printf("CONN: get-remaining-time response: %s\r\n", resp.c_str());
        if (!err && String((const char*)js["status"]) == "success") {
          this->timeRem     = js["time_remaining"] | 0;
          this->isEnabled = js["enabled"]        | false;
        } else {
        // fall-through: rem = 0
      }
  }

      http.end();
    }
    if (this->uartHandler) {
      Serial.printf("CONN: sending level %d\r\n", level);
      char msg[32];
      //int j=snprintf(msg, sizeof(msg), "CNN:%d", level);
      //msg[0]=j;
      msg[0] = 0x02;
      msg[1] = 1+sprintf((char *)&(msg[2]), "CNN:%d", level);
      Serial.printf("CONN: sending via UART: %s\r\n", (char *)&(msg[0]));
      this->uartHandler->sendMessage(msg);
    }
    return;
  }

  // ---- Alias moderno opzionale: REGISTER_TREATMENT:<treat>:<sec>
  if (strcmp(cmd, "CONS") == 0) {
    Serial.printf("CONS: received with %d tokens\r\n", tokenCount);
    if (tokenCount >= 3 && tokens[1] && tokens[2]) {
      this->treatment    = String(tokens[2]);
      this->timeConsumed = atoi(tokens[1]);
      Serial.printf("CONS: treatment=%s, consumed=%d sec\r\n", this->treatment.c_str(), this->timeConsumed);
    } else {
      // fallback: consuma 0s se non specificato
      this->timeConsumed = 0;
    }
    if (this->eventManager) {
      this->eventManager->queueEvent(EventManager::kEventUser0, EVT_PROTOCOL_REQ_REGISTER_TREATMENT);
    }
    return;
  }

  // Non previsto
  Serial.printf("handleRegisterTreatmentCommand: unsupported cmd '%s'\r\n", cmd);
}
