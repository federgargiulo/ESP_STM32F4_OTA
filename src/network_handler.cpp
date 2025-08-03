#include "network_handler.h"


void NetworkHandler::begin(Preferences* preferencesInstance, EventManager* eventManager)
    {
    this->preferences = preferencesInstance;
    this->eventManager = eventManager;
    //
    // WiFi.onEvent(NetworkHandler::handleWiFiEvents);
    WiFi.onEvent(onWiFiStationConnected, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_CONNECTED);
    WiFi.onEvent(onWiFiGotIP, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_GOT_IP);
    WiFi.onEvent(onWiFiStationDisconnected, WiFiEvent_t::ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    //
    WiFi.mode(WIFI_MODE_STA);
    }


void NetworkHandler::onWiFiStationConnected(WiFiEvent_t event, WiFiEventInfo_t info)
    {
    Serial.println("Connected to AP successfully!");
    }

void NetworkHandler::onWiFiGotIP(WiFiEvent_t event, WiFiEventInfo_t info) {
    Serial.println("WiFi connected");
    Serial.println("IP address: ");
    Serial.println(WiFi.localIP());
    }

void NetworkHandler::onWiFiStationDisconnected(WiFiEvent_t event, WiFiEventInfo_t info) {
    Serial.println("Disconnected from WiFi access point");
    Serial.print("WiFi lost connection. Reason: ");
    Serial.println(info.wifi_sta_disconnected.reason);
    // Serial.println("Trying to Reconnect");
    // WiFi.begin(ssid, password);
    }

/*void NetworkHandler::handleWiFiEvents(WiFiEvent_t event, system_event_info_t info)
    {
    switch (event) {
        case WIFI_EVENT_STA_START:
            Serial.println("Station Mode Started");
            break;
        case WIFI_EVENT_STA_GOT_IP:
            Serial.println("Connected to :" + String(WiFi.SSID()));
            Serial.print("Got IP: ");
            Serial.println(WiFi.localIP());
            break;
        case WIFI_EVENT_STA_DISCONNECTED:
            Serial.println("Disconnected from station, attempting reconnection");
            WiFi.reconnect();
            break;
        case WIFI_EVENT_STA_WPS_ER_SUCCESS:
            Serial.println("WPS Successfull, stopping WPS and connecting to: " + String(WiFi.SSID()));
            esp_wifi_wps_disable();
            delay(10);
            WiFi.begin();
            break;
        case WIFI_EVENT_STA_WPS_ER_FAILED:
            Serial.println("WPS Failed, retrying");
            esp_wifi_wps_disable();
            esp_wifi_wps_enable(&config);
            esp_wifi_wps_start(0);
            break;
        case WIFI_EVENT_STA_WPS_ER_TIMEOUT:
            Serial.println("WPS Timedout, retrying");
            esp_wifi_wps_disable();
            esp_wifi_wps_enable(&config);
            esp_wifi_wps_start(0);
            break;
        case WIFI_EVENT_STA_WPS_ER_PIN:
            Serial.println("WPS_PIN = " + wpspin2string(info.sta_er_pin.pin_code));
            break;
        default:
            break;
        }
    }*/


void NetworkHandler::tryConnectWifi()
    {
    preferences->begin("wifi_creds", false);
    String ssid = preferences->getString("ssid", "");
    String password = preferences->getString("password", "");
    preferences->end();

    // Attempt to connect using stored credentials
    if (ssid != "" && password != "")
        WiFi.begin(ssid.c_str(), password.c_str());
    else
        this->eventManager->queueEvent(EventManager::kEventUser0, EVT_INIT_WIFI_FAILURE);
    }