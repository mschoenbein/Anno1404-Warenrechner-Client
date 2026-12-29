# Warenrechner-Client für Anno 1404

Kleines Windows-Programm, das die Einwohnerzahlen aus dem laufenden Spiel liest. Der Warenrechner auf https://www.anno1404-rechner.de holt sie auf Knopfdruck ab.

![Fenster des Clients mit den Einwohnern aus dem Spiel](Anno1404ClientHistoryEdition.png)

## Benutzung

1. [Client herunterladen](https://github.com/mschoenbein/Anno1404-Warenrechner-Client/releases/latest) und starten. Eine Installation ist nicht nötig.
2. Anno 1404 starten und einen Spielstand laden.
3. Im [Warenrechner](https://www.anno1404-rechner.de) auf „Aus dem Spiel laden“ klicken. Beim ersten Mal fragt der Browser, ob die Seite auf andere Apps und Dienste auf diesem Gerät zugreifen darf. Bitte zulassen.

Es geht auch ohne diese Erlaubnis: im Client auf „Bewohner in die Zwischenablage kopieren“ klicken, im Warenrechner auf „Importieren“, einfügen und auf „Übernehmen“ klicken.

Der Client spricht die Sprache von Windows: Deutsch, Englisch, Französisch, Russisch, Polnisch, Spanisch, Tschechisch, Italienisch, Niederländisch oder Ukrainisch, sonst Englisch.

## Unterstützte Versionen

Der Client erkennt das Spiel selbst.

| Spiel | Version |
|---|---|
| Anno 1404 Venedig History Edition | 4.00.4253 |
| Anno 1404 History Edition | 3.00.4250 |
| Anno 1404 Venedig | 2.01.5010, 2.00.5008 |
| Anno 1404 | 1.03.3650, 1.02.2619 |

Bei 2.00.5008 und 1.02.2619 zeigt der Client immer den ersten Spieler, das ist im Einzelspiel der eigene. Mit diesen beiden Versionen ist er nicht getestet.

## Was das Programm tut

- Es liest nur im Speicher des Spiels und ändert dort nichts.
- Es ist nur auf demselben PC erreichbar (`127.0.0.1:14041`). Von den Seiten im Browser bekommt nur der Warenrechner eine Antwort. Ins Internet sendet es nichts.
- Als Administrator muss es nur laufen, wenn auch das Spiel als Administrator läuft.

## Selbst bauen

`Anno1404WarenrechnerClient.sln` in Visual Studio 2022 öffnen, `Release` und `x64` wählen, fertig ist eine einzelne EXE ohne weitere Dateien. GitHub Actions baut und testet jeden Stand.

`anno.h` findet die Zahlen und beantwortet die Anfragen, `main.cpp` enthält Fenster, Prozesssuche und Server. Die Texte stehen in `texts.h`. Die Tests zu `anno.h` laufen auch ohne Windows:

```bash
clang++ -std=c++17 test.cpp -o test && ./test
```

Viel Spaß weiterhin mit Anno 1404 und vielen Dank für die zahlreiche Unterstützung in den vergangenen Jahren.

Gruß Markus
