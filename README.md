# Formation – Positions-Spicker für die Pebble

Zeigt auf der Uhr für jedes Bild einer Formations-Choreo, wo man stehen muss:
kleine Karte (Jury oben) + Koordinaten groß und fett.

Die Positionen sind **nicht im Code**. Man trägt sie als Text in den
App-Einstellungen in der Pebble-App am Handy ein. Sie werden nur lokal auf Handy
und Uhr gespeichert.

## Bedienung auf der Uhr

| Wo | Taste | Aktion |
|---|---|---|
| Liste | hoch/runter, Mitte | Bild wählen und öffnen |
| Liste | Mitte **lang** | eigene Nummer und Jury-Seite ändern |
| Bild | hoch/runter | voriges/nächstes Bild |
| Bild | Mitte kurz | andere Nummer ansehen (Kopfzeile wird orange); die eigene Nummer bleibt |
| Bild | Mitte **lang** | Menü: *Live ab hier*, *Nr. X verschieben*, *Nummer & Jury* |
| Bild | zurück | erst zurück zur eigenen Nummer, dann zur Liste |

Beim ersten Start fragt die App nach der eigenen Nummer und danach, auf welcher
Seite die Jury sitzt (Y = +8 oder Y = −8). Die Karte wird so gedreht, dass die
Jury immer oben ist, also so, wie man selbst Richtung Jury schaut. Die Zahlen
bleiben dabei immer wie im Plan. Ist die Karte seitenverkehrt, gibt es in den
Einstellungen am Handy den Haken „Links/rechts spiegeln“.

Auf der Karte zeigen eine dünne Linie und ein Ring, wohin die angezeigte Nummer
als Nächstes läuft.

### Position verschieben

Menü → *Nr. X verschieben*. Hoch/runter ändert den Wert um 0,5, Mitte wechselt
zwischen X und Y (bei getrennten Paaren auch A/B). Mitte lang speichert, zurück
bricht ab. Die Änderung wird ans Handy geschickt und dort in den Text der
Einstellungen übernommen, sofort oder sobald das Handy wieder verbunden ist.
Wer in den Einstellungen neue Daten speichert, ersetzt damit alle Änderungen,
die auf der Uhr gemacht wurden.

### Live-Modus

Dafür brauchen die Bilder Zeiten (`@…` im Text bzw. `time` im Code). Menü →
*Live ab hier* genau in dem Moment wählen, in dem die Musik bei diesem Bild ist.
Die Uhr schaltet dann selbst weiter und vibriert kurz bei jedem Bildwechsel.
Rechts steht ein Countdown bis zum nächsten Bild.

- Hoch/runter heißt „wir sind jetzt bei diesem Bild“: Die Zeit wird neu
  ausgerichtet, falls die Uhr vor- oder nachgeht.
- Zurück oder Menü → *Live stoppen* beendet den Live-Modus. 15 s nach dem letzten
  Bild geht er von selbst aus.
- Akku: Es läuft kein Dauer-Tick. Die Uhr wacht höchstens einmal pro Sekunde auf
  (für den Countdown) und genau zum Bildwechsel.

## Daten (Einstellungen am Handy)

Man kann entweder den JSON-Code aus der Choreo-App einfügen oder Text eingeben.
Code wird automatisch in Text umgewandelt, inklusive Zeiten und Farben.

```
!Farben; 1 #e0a336; 2 #4fa3a0
Beispielbild; @12,5; 1 -4 0; 2 -2 0; 3 0 0; 4 2 0; 5 4 0; 6 0 -2
Geteiltes Bild; @16; 1 -2 3 -2 -3; 2 2 3 2 -3; ...
```

- `nr x y`: Position der Nummer, mit den Zahlen genau wie im Plan.
- `nr x1 y1 x2 y2`: wenn ein Paar getrennt steht (A und B). A ist der Punkt weiter vorne.
- `@12,5`: Zeitpunkt in der Musik in Sekunden (optional, für den Live-Modus).
- `!Farben; nr #rrggbb; …`: eigene Farben (optional).
- Halbe Schritte: `-4,5` oder `-4.5`. Erlaubt sind Werte von −8 bis +8, die
  Nummern 1–8 und höchstens 48 Bilder.
- Zeilen, die mit `#` anfangen, werden ignoriert.
- Die Einstellungsseite prüft den Text sofort und zeigt Fehler mit Zeilennummer an.

## Bauen

```
pebble build
pebble install --phone <IP>
```

Alternativ baut die GitHub Action bei jedem Push eine `.pbw`. Du findest sie
unter Actions → Artifacts.
