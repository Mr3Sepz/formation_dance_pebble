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
| Liste / Bild | Mitte **lang** | eigene Nummer und Jury-Seite ändern |
| Bild | hoch/runter | voriges/nächstes Bild |
| Bild | Mitte kurz | andere Nummer ansehen (Kopfzeile wird orange); die eigene Nummer bleibt |
| Bild | zurück | erst zurück zur eigenen Nummer, dann zur Liste |

Beim ersten Start fragt die App nach der eigenen Nummer und danach, auf welcher
Seite die Jury sitzt (Y = +8 oder Y = −8). Die Karte wird so gedreht, dass die
Jury immer oben ist, also so, wie man selbst Richtung Jury schaut. Die Zahlen
bleiben dabei immer wie im Plan.

## Textformat (Einstellungen)

Eine Zeile pro Bild (alternativ mit `|` getrennt):

```
Beispielbild; 1 -4 0; 2 -2 0; 3 0 0; 4 2 0; 5 4 0; 6 0 -2
Geteiltes Bild; 1 -2 3 -2 -3; 2 2 3 2 -3; ...
```

- `nr x y`: Position der Nummer, mit den Zahlen genau wie im Plan.
- `nr x1 y1 x2 y2`: wenn ein Paar getrennt steht (A und B). A ist der Punkt weiter vorne.
- Halbe Schritte: `-4,5` oder `-4.5`. Erlaubt sind Werte von −8 bis +8 und die Nummern 1–8.
- Zeilen, die mit `#` anfangen, werden ignoriert.
- Die Einstellungsseite prüft den Text sofort und zeigt Fehler mit Zeilennummer an.

## Bauen

```
pebble build
pebble install --phone <IP>
```

Alternativ baut die GitHub Action bei jedem Push eine `.pbw`. Du findest sie
unter Actions → Artifacts.
