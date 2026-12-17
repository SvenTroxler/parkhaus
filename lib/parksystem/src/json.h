#pragma once
// Minimaler JSON-Leser fuer die Kassen-Schnittstelle (Server und Client).
//
// Unterstuetzt genau das, was die Schnittstelle braucht: EIN flaches Objekt
// { "name": wert, ... } mit Werten vom Typ String, Zahl, true/false oder null.
// Verschachtelte Objekte/Arrays, fehlende Anfuehrungszeichen, Kommas am Ende,
// Text nach dem Objekt usw. gelten als ungueltiges JSON.
// Keine externe Bibliothek, damit Pico und PC-Tests denselben Code verwenden.

#include <stddef.h>
#include <stdint.h>

enum class JsonTyp { STRING, ZAHL, BOOL, NULL_WERT };

struct JsonFeld {
  char name[16];
  JsonTyp typ;
  char wert[72];   // String ohne Anfuehrungszeichen, Zahl als Text, "true"/"false"
};

static const int JSON_MAX_FELDER = 8;

struct JsonObjekt {
  JsonFeld felder[JSON_MAX_FELDER];
  int anzahl = 0;

  // nullptr, wenn das Feld fehlt (bei doppelten Namen gilt das letzte)
  const JsonFeld* feld(const char* name) const;
};

// Liest text in objekt. false = kein gueltiges (flaches) JSON-Objekt,
// zu lange Namen/Werte oder mehr als JSON_MAX_FELDER Felder.
bool leseJson(const char* text, JsonObjekt& objekt);
