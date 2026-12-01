#pragma once
#include <Arduino.h>

// ===== VERKKO (Ethernet W5500 + MQTT) =====
// W5500 SPI-väylällä: MISO 50, MOSI 51, SCK 52, CS 53.
// Ulkoisen syötön GND pitää olla yhdistetty Megan GND:hen.
//
// Yhteys avataan vain tarvittaessa (0=Lähetä, Asetukset > Verkko), koska
// Ethernet.begin() ja MQTT-yhteyden avaus odottavat vastausta. Taustalla
// tehtynä näppäimistö jähmettyisi satunnaisina hetkinä.
//
// MQTT-salasana on tiedostossa secrets.h (ei gitissä, ks. secrets.esimerkki.h).

// VM:n osoite. Kun staattinen IP tulee, vain tämä rivi muuttuu.
#define VERKKO_PALVELIN   172, 16, 6, 122
#define VERKKO_PORTTI     1883
#define MQTT_TUNNUS       "testcube"
#define MQTT_ASIAKAS_ID   "testcube-laite"

// Aikarajat
#define DHCP_AIKARAJA       15000UL  // ms yhteensä, käynnistyksessä ja uudelleenyrityksessä
#define DHCP_VASTAUSAIKA    4000UL   // ms per yritys (kirjaston oletus; 2 s oli koulun DHCP:lle liian lyhyt)
#define MQTT_AIKARAJA_S     3        // s, MQTT-yhteyden avaus
#define KUITTAUS_AIKARAJA   3000UL   // ms, vastaanottimen kuittaus

// Lähetyksen lopputulos
enum LahetysTulos : uint8_t {
  LAHETYS_OK,           // vastaanotin tallensi (tai tulos oli jo tallessa)
  LAHETYS_HYLATTY,      // vastaanotin hylkäsi: uusi yritys ei auta -> E204
  LAHETYS_EPAONNISTUI   // ei verkkoa / ei yhteyttä / ei kuittausta: voi yrittää uudelleen
};

void verkkoSetup();       // setup(): W5500 + DHCP (enintään DHCP_AIKARAJA)
void verkkoKasittele();   // loop(): DHCP-osoitteen ylläpito ja MQTT, ei odota

// Asetukset > Verkko: avaa yhteyden tarvittaessa ("Yhdistetään...")
// ja kertoo, onko IP-osoite ja MQTT-yhteys kunnossa.
bool verkkoYhdistetty();

// Lähettää odottavan tietokantatuloksen (tietokanta.h) ja odottaa kuittauksen.
LahetysTulos verkkoLahetaTulos();
