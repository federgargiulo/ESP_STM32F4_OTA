#include "protocol_via_uart.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <MD5Builder.h> // Include MD5Builder library


// ----------------------------------------------------------------------------


ProtocolViaUart::ProtocolViaUart()
    {
    this->eventManager = nullptr;
    this->timeRem = 0;
    this->timeConsumed = 0;
    this->isEnabled = false;
    this->treatment = "";
    }


// ----------------------------------------------------------------------------


void ProtocolViaUart::begin(EventManager* eventManager, Preferences* prefs, UartHandler* uartHandler)
    {
    this->eventManager = eventManager;
    
    // Get device credentials from preferences
    this->username = prefs->getString("device_id", "");
    this->devicePassword = prefs->getString("secret", "");
    
    // Set server URLs
    this->serverURL_getRemaining = API_PROTOCOL_GET_REMAINING_TIME;
    this->serverURL_setConsumedTime = API_PROTOCOL_SET_CONSUMED_TIME;
    
    Serial.printf("📋 Username: %s\n", this->username.c_str());
    Serial.println("=� Protocol via UART initialized");
    }


// ----------------------------------------------------------------------------


int ProtocolViaUart::getRemainingTime()
    {
    // Controlla se siamo connessi al Wi-Fi

  HTTPClient http;
  http.begin(serverURL_getRemaining);                   // Inizializza la connessione all'endpoint
  http.addHeader("Content-Type", "application/json"); // Aggiunge l'header per JSON

  // Costruiamo il body JSON con le credenziali
  StaticJsonDocument<200> jsonDoc;
  jsonDoc["username"] = username;
  jsonDoc["password"] = devicePassword;

  String requestBody;
  serializeJson(jsonDoc, requestBody);

  int httpResponseCode = http.POST(requestBody);

  if (httpResponseCode > 0) {
    String response = http.getString();

    StaticJsonDocument<200> responseDoc;
    DeserializationError error = deserializeJson(responseDoc, response);
    if (!error) {
      const char* status = responseDoc["status"];
      if (status && String(status) == "success") {
        timeRem = responseDoc["time_remaining"];
        Serial.print("TEMPO RIMANENTE: ");
        Serial.println(timeRem);
        http.end();
        isEnabled = responseDoc["enabled"] | false; 
        Serial.println("UTENTE ABILITATO");
        return 0;
        
      } else {
        Serial.println("UTENTE NON ABILITATO");
      }
    } else {
       Serial.println("Errore di parsing JSON nella risposta.");
    }
  } else {
      Serial.println("system error");
  }

  http.end();
  return -1;
    }


// ----------------------------------------------------------------------------


int ProtocolViaUart::sendConsumedTime()
    {

      /*
    if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    
    // Inizializza la connessione all'endpoint Node-RED
    http.begin(serverURL_setConsumedTime);
    http.setTimeout(5000);
    http.addHeader("Content-Type", "application/json");
    
    // Costruisci il payload JSON
    StaticJsonDocument<200> jsonDoc;
    jsonDoc["username"] = username;
    jsonDoc["password"] = devicePassword;
    jsonDoc["time_consumed"] = timeConsumed;
    jsonDoc["treatment"] = treatment;
    
    String jsonData;
    serializeJson(jsonDoc, jsonData);
    
    // Invia la richiesta POST
    int httpResponseCode = http.POST(jsonData);
    if (httpResponseCode > 0) {
      String response = http.getString();
      if(httpResponseCode==200){
        //send ackconn
        Serial.println("Sending ACK");
        http.end();
        return 0;

      }
//      Serial.println("Response: " + response);
    } else {
      http.end();
      return -1;

    }
*/    
return 0;
    }


// ----------------------------------------------------------------------------


void ProtocolViaUart::handleGetTimeCommand(char** args, int argc) {
    // TODO: implementazione
}

void ProtocolViaUart::handleRegisterTreatmentCommand(char** args, int argc) {
    // TODO: implementazione
}


