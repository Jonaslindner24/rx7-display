# RX-7 FC Dual-OLED Fahrtenbuch & Telemetrie

Natives C++17-Programm (kein Python) für Raspberry Pi 3B. Zwei SSD1306-OLEDs, GPS, optional DS18B20, zwei Taster.
Loggt Fahrten in SQLite + CSV (AT: historisches Fahrzeug, 100 Tage/Jahr), rechnet Pre-Mix 1:200 und lädt das Fahrtenbuch
im Heim-WLAN auf den Heim-Server hoch.

## Bedienung

| Zustand | Taster 1 | Taster 2 |
|---|---|---|
| STANDBY (Zündung an) | kurz oder lang: Fahrt starten | kurz: Display 2 wechselt Specs ⇄ Pre-Mix |
| FAHRT AKTIV | **lang: Fahrt beenden** (kurz wird ignoriert, damit man nicht versehentlich stoppt) | kurz: Thermik → Pre-Mix → Night → … |
| In der Pre-Mix-Ansicht | kurz: +1 L, lang: Ansicht verlassen | kurz: −1 L, **lang: Tankung speichern** |
| NACHLAUF (Zündung aus) | – | – |

Pre-Mix: 1:200 = 5 ml Öl pro Liter (40 L → 200 ml). Gespeicherte Tankungen landen in `tankungen.csv` + DB und werden mit hochgeladen.

**Zündung aus:** laufende Fahrt wird automatisch gespeichert, Display zeigt den Countdown (Standard 5 min, `shutdown_delay_s`).
In dieser Zeit wird im Heim-WLAN hochgeladen. Danach `systemctl poweroff`; am Ende des Herunterfahrens zieht der Kernel GPIO 26 auf LOW
und das Relais trennt den Pi komplett von der Batterie. Was nicht hochgeladen werden konnte, bleibt als „offen“ markiert und geht beim nächsten Mal mit.
Wird die Zündung während des Countdowns wieder eingeschaltet, wird abgebrochen.

**Strom weg ohne sauberes Ende** (Batterie abgeklemmt, Absturz): Die Fahrt wird alle 30 s in die DB fortgeschrieben und beim nächsten Start
automatisch abgeschlossen (Ziel „(unterbrochen)“).

**Uhrzeit:** Der Pi hat keine RTC. Datum/Uhrzeit werden vom GPS übernommen (läuft der Dienst als root, wird die Systemzeit gesetzt).
Bis dahin zeigt Display 2 beim Startversuch „WARTE AUF GPS-ZEIT“. Das ist Absicht, damit kein falsches Datum ins Fahrtenbuch kommt.

**Fahrtage:** Ein Kalendertag (österreichische Ortszeit) mit mindestens einer Fahrt zählt als ein Tag; Limit 100/Jahr (`config.hpp`).
Bei Erreichen des Limits blinkt „LIMIT ERREICHT!“, die Fahrt lässt sich trotzdem starten – die Entscheidung bleibt bei dir.
Bitte prüfe die genaue Zählweise bei Behörde/Verband.

## Bauen
Desktop (Mock, ohne Hardware):

    sudo apt install build-essential cmake pkg-config libsqlite3-dev
    cmake -S . -B build -DMOCK_HARDWARE=ON && cmake --build build -j
    cd build && ctest --output-on-failure
    ./rx7-dashboard --config ../config/rx7.conf.example --ascii      # Displays im Terminal + BMPs in ./mock_out/
    # Eingaben auf stdin: 1 / 1l / 2 / 2l = Taster kurz/lang, i = Zündung umschalten

Raspberry Pi: `sudo ./install.sh` (baut mit `-DMOCK_HARDWARE=OFF`, braucht libgpiod ≥ 2.0 = Bookworm, installiert und aktiviert den systemd-Dienst).

## /boot/firmware/config.txt

    dtparam=i2c_arm=on
    dtparam=i2c_arm_baudrate=400000
    dtoverlay=i2c-gpio,bus=3,i2c_gpio_sda=23,i2c_gpio_scl=24,i2c_gpio_delay_us=1
    dtoverlay=w1-gpio,gpiopin=4
    dtoverlay=gpio-poweroff,gpiopin=26,active_low

Schneller Boot: Bluetooth, Avahi, `triggerhappy`, `apt-daily*` Timer deaktivieren, SD-Karte mit guter Schreibhaltbarkeit (Industrial/High Endurance) verwenden.

## Verdrahtung
| Funktion | GPIO | Pin |
|---|---|---|
| Display 1 SDA/SCL (/dev/i2c-1, 0x3C) | 2 / 3 | 3 / 5 |
| Display 2 SDA/SCL (/dev/i2c-3, 0x3C) | 23 / 24 | 16 / 18 |
| ADS1115 (Batteriespannung, 0x48) am Bus 1 | 2 / 3 | 3 / 5 |
| Taster 1 / Taster 2 (gegen GND) | 17 / 27 | 11 / 13 |
| Zündung (Optokoppler, aktiv LOW) | 22 | 15 |
| Power-Hold (Relais, via gpio-poweroff) | 26 | 37 |
| DS18B20 (beide parallel, 4,7 kΩ nach 3V3) | 4 | 7 |
| GPS | USB (/dev/ttyACM0) oder UART (/dev/serial0) | – |

Stromversorgung, Zündungserkennung, Relais: siehe `docs/schaltplan.svg`.
Die Animation läuft auf Display 1 (Hardware-I2C, 400 kHz); Display 2 hängt am Software-Bus. Jedes Display hat einen eigenen Thread, I2C blockiert nie die Hauptschleife.

## Konfiguration: `/etc/rx7/rx7.conf`
Vorlage: `config/rx7.conf.example`. Nach Änderung `sudo systemctl restart rx7-dashboard`. **Server-IP ändern = nur die Zeile `upload_url`.**
Weitere Werte: `upload_token`, `home_wifi` (SSIDs), `shutdown_delay_s`, `coolant_id` / `oil_id` (DS18B20-IDs, `ls /sys/bus/w1/devices/`), `odo_base_km` (Tachostand beim Einbau), `gps_device`.
Pins, Adressen, Schwellen (WARM UP 70 °C, 1:200, 100 Tage …) stehen kompiliert in `include/config.hpp`.

## Ortsdatenbank (nächster Ort für Start/Ziel)

    wget https://download.geonames.org/export/dump/AT.zip && unzip AT.zip
    /opt/rx7/import_places AT.txt /var/lib/rx7/places.db

Ohne Datenbank werden Koordinaten statt Ortsnamen gespeichert. Umlaute werden für den Display-Font zu ae/oe/ue umgeschrieben, Wien heißt „Wien“.

## Upload / Heim-Server
Der Pi sendet alle noch nicht übertragenen Fahrten (und Tankungen) per `HTTP POST` an `upload_url`, nur wenn die aktuelle WLAN-SSID in `home_wifi` steht:

    POST /api/upload
    X-Token: <upload_token>
    X-Rx7-Kind: trips | refuels
    Content-Type: text/csv          (Kopfzeile + Zeilen, Spalte 1 = eindeutige id)

Antwort `200` = übernommen. Mitgeliefert ist `rx7-receiver` (C++, baut mit demselben CMake, läuft auf dem Heim-Server):

    ./rx7-receiver --port 8080 --token GEHEIM --dir /var/lib/rx7-empfang      # Beispiel-Dienst: systemd/rx7-receiver.service

Er hängt neue Zeilen an `fahrtenbuch.csv` / `tankungen.csv` an und ignoriert Duplikate. Wer lieber den vorhandenen Webserver nutzt, kann das Protokoll dort nachbauen (PHP o. ä.).
Nur `http://` im lokalen Netz (kein TLS eingebaut); der Token wird deshalb nur im Heim-WLAN gesendet.

## Eigene Animation statt Drahtgitter
Das rotierende Drahtgitter-FC wird live berechnet. Mit eigenen Bildern:

    convert auto01.png -resize 128x64 -background black -gravity center -extent 128x64 -colorspace Gray -threshold 50% frame01.pgm   # je Frame
    ./frames2hpp assets/frames.hpp frame*.pgm
    # neu bauen -> assets/frames.hpp wird automatisch erkannt (15 Frames/s)

## Dateien auf dem Pi
`/var/lib/rx7/fahrtenbuch.db` (SQLite), `fahrtenbuch.csv`, `tankungen.csv`. Sicherung = diese Dateien kopieren.

## Bekannte Grenzen / ungetestet
- Die Pfade für echte Hardware (I2C, libgpiod v2, serielles GPS, ADS1115, 1-Wire) sind kompiliert bzw. nur gegen den Mock getestet, **nicht auf einem echten Pi**. Erst am Schreibtisch testen, dann ins Auto.
- Schaltplan ist eine Skizze, keine geprüfte Schaltung.
- GPS-Strecke ist Luftlinie zwischen Messpunkten und kann vom Tacho abweichen; `odo_base_km` ist nur der Startwert.
- Kein TLS im Upload (nur Heimnetz).
