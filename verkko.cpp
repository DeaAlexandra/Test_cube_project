#include "verkko.h"
#include "tietokanta.h"
#include "display.h"
#include "lang.h"
#include <SPI.h>
#include <Ethernet.h>
#include <PubSubClient.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "secrets.h puuttuu: kopioi secrets.esimerkki.h nimelle secrets.h ja kirjoita MQTT-salasana"
#endif

#define ETH_CS 53

static byte mac[] = { 0xDE, 0xAD, 0xBE, 0xEF, 0xFE, 0xED };   // koulun verkko hyväksyi 24.11.
static const IPAddress palvelin(VERKKO_PALVELIN);

static EthernetClient eth;
static PubSubClient   mqtt(eth);
static bool           ipOk = false;

static const char AIHE_TULOS[]    = "testcube/tulos";
static const char AIHE_KUITTAUS[] = "testcube/kuittaus";

// ===== KUITTAUKSEN VASTAANOTTO =====
// Vastaanottimen kuittaus (TESTCUBE_palvelin/vastaanotin/vastaanotin.py):
//   {"aihe":"tulos","nro":7,"ok":true,"id":42}
// Vastaanottimen JSON on aina tiiviissä muodossa, joten JSON-kirjastoa ei
// tarvita: avaimet haetaan suoraan tekstistä.
static uint32_t odotettuNro;
static int8_t   kuittaus;          // -1 = ei vielä, 0 = hylätty, 1 = ok

static void viestiSaapui(char* aihe, byte* data, unsigned int pituus) {
  if (strcmp(aihe, AIHE_KUITTAUS) != 0) return;
  char teksti[96];
  if (pituus >= sizeof(teksti)) return;          // liian pitkä ollakseen kuittaus
  memcpy(teksti, data, pituus);
  teksti[pituus] = '\0';

  if (!strstr_P(teksti, PSTR("\"aihe\":\"tulos\""))) return;
  const char* n = strstr_P(teksti, PSTR("\"nro\":"));
  if (!n || strtoul(n + 6, nullptr, 10) != odotettuNro) return;   // vanha kuittaus

  kuittaus = strstr_P(teksti, PSTR("\"ok\":true")) ? 1 : 0;
}

// ===== LÄHETYKSEN APULUOKAT =====
// beginPublish() tarvitsee viestin pituuden etukäteen. JSON kirjoitetaan
// ensin laskuriin ja vasta sitten MQTT:lle, joten koko viestiä (noin 400 B)
// ei tarvitse pitää RAMissa.
class Pituuslaskuri : public Print {
public:
  size_t pituus = 0;
  size_t write(uint8_t) override { pituus++; return 1; }
};

// F()-tekstit tulostuvat merkki kerrallaan, ja Ethernet lähettäisi jokaisen
// merkin omana TCP-pakettinaan. Puskuri kokoaa merkit 64 tavun paloiksi.
class Puskuri : public Print {
public:
  explicit Puskuri(Print& kohde) : kohde(kohde) {}
  size_t write(uint8_t c) override {
    data[n++] = c;
    if (n == sizeof(data)) tyhjenna();
    return 1;
  }
  void tyhjenna() {
    if (n) kohde.write(data, n);
    n = 0;
  }
private:
  Print&  kohde;
  uint8_t data[64];
  uint8_t n = 0;
};

// ===== YHTEYDET =====
static bool dhcp() {
  // linkStatus() tunnistaa samalla piirin. Jos W5500 ei vastaa SPI-väylällä,
  // tila on Unknown ja hardwareStatus() kertoo syyn.
  EthernetLinkStatus linkki = Ethernet.linkStatus();
  if (Ethernet.hardwareStatus() == EthernetNoHardware) {
    Serial.println(TXT("Verkko: W5500 ei vastaa (johdot 50-53, virta, yhteinen GND)",
                       "Network: W5500 not responding (wires 50-53, power, common GND)"));
    ipOk = false;
    return false;
  }
  if (linkki == LinkOFF) {                         // kaapeli irti: ei odoteta turhaan
    Serial.println(TXT("Verkko: kaapeli irti", "Network: cable unplugged"));
    ipOk = false;
    return false;
  }
  unsigned long alku = millis();
  ipOk = Ethernet.begin(mac, DHCP_AIKARAJA, DHCP_VASTAUSAIKA);

  // begin() nollaa W5500:n, joten nämä asetetaan vasta sen jälkeen.
  // Lyhyempi uudelleenlähetys: MQTT-yhteyden avaus ei jumita pitkään.
  Ethernet.setRetransmissionTimeout(200);   // ms
  Ethernet.setRetransmissionCount(3);

  Serial.print(F("Verkko ("));
  Serial.print((millis() - alku) / 1000);
  Serial.print(F(" s): "));
  if (ipOk) Serial.println(Ethernet.localIP());
  else      Serial.println(TXT("ei IP-osoitetta (DHCP)", "no IP address (DHCP)"));
  return ipOk;
}

static bool mqttYhdista() {
  if (mqtt.connected()) return true;
  if (!ipOk && !dhcp()) return false;
  if (!mqtt.connect(MQTT_ASIAKAS_ID, MQTT_TUNNUS, MQTT_SALASANA)) {
    // tila: -4..-1 = verkko/aikaraja, 4 = väärä tunnus tai salasana, 5 = ei oikeutta
    Serial.print(TXT("MQTT-yhteys epaonnistui, tila ", "MQTT connection failed, state "));
    Serial.println(mqtt.state());
    return false;
  }
  mqtt.subscribe(AIHE_KUITTAUS, 1);
  Serial.println(TXT("MQTT yhdistetty", "MQTT connected"));
  return true;
}

// ===== JULKISET FUNKTIOT =====
void verkkoSetup() {
  pinMode(ETH_CS, OUTPUT);              // pinni 53 = SS: lähdöksi, ettei SPI mene orjatilaan
  Ethernet.init(ETH_CS);

  mqtt.setServer(palvelin, VERKKO_PORTTI);
  mqtt.setCallback(viestiSaapui);
  mqtt.setSocketTimeout(MQTT_AIKARAJA_S);
  mqtt.setBufferSize(128);              // vain yhteyden avaus ja saapuva kuittaus

  dhcp();
}

void verkkoKasittele() {
  if (ipOk) {
    uint8_t tila = Ethernet.maintain();     // DHCP-osoitteen uusinta
    if (tila == 1 || tila == 3) ipOk = false;   // uusinta epäonnistui
  }
  if (mqtt.connected()) mqtt.loop();        // pitää yhteyden auki, ei odota
}

bool verkkoYhdistetty() {
  if (!mqtt.connected()) {
    naytaYhdistetaan();
    mqttYhdista();
  }
  return ipOk && mqtt.connected();
}

LahetysTulos verkkoLahetaTulos() {
  if (!mqtt.connected()) {
    naytaYhdistetaan();
    if (!mqttYhdista()) return LAHETYS_EPAONNISTUI;
    naytaLahetetaan();
  }

  Pituuslaskuri laskuri;
  tietokantaKirjoitaJson(laskuri);

  odotettuNro = tietokantaLahetysNro();
  kuittaus = -1;

  if (!mqtt.beginPublish(AIHE_TULOS, laskuri.pituus, false)) return LAHETYS_EPAONNISTUI;
  Puskuri puskuri(mqtt);
  tietokantaKirjoitaJson(puskuri);
  puskuri.tyhjenna();
  if (!mqtt.endPublish()) return LAHETYS_EPAONNISTUI;

  // Odotetaan kuittausta. Näytöllä lukee "Lähetetään...".
  unsigned long alku = millis();
  while (kuittaus < 0 && millis() - alku < KUITTAUS_AIKARAJA) {
    if (!mqtt.loop()) break;                // yhteys katkesi
  }

  if (kuittaus == 1) return LAHETYS_OK;
  if (kuittaus == 0) return LAHETYS_HYLATTY;
  Serial.println(TXT("Ei kuittausta palvelimelta", "No acknowledgement from server"));
  return LAHETYS_EPAONNISTUI;
}
