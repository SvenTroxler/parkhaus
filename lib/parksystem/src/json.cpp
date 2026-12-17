#include "json.h"

#include <string.h>

const JsonFeld* JsonObjekt::feld(const char* name) const {
  for (int i = anzahl - 1; i >= 0; i--)
    if (strcmp(felder[i].name, name) == 0) return &felder[i];
  return nullptr;
}

namespace {

void leerzeichen(const char*& p) {
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
}

// "..." lesen, Escapes \" \\ \/ \b \f \n \r \t aufloesen (\u wird nicht unterstuetzt)
bool leseString(const char*& p, char* ziel, size_t groesse) {
  if (*p != '"') return false;
  p++;
  size_t n = 0;
  while (*p && *p != '"') {
    char c = *p++;
    if ((unsigned char)c < 0x20) return false;            // Steuerzeichen nicht erlaubt
    if (c == '\\') {
      switch (*p++) {
        case '"':  c = '"';  break;
        case '\\': c = '\\'; break;
        case '/':  c = '/';  break;
        case 'b':  c = '\b'; break;
        case 'f':  c = '\f'; break;
        case 'n':  c = '\n'; break;
        case 'r':  c = '\r'; break;
        case 't':  c = '\t'; break;
        default:   return false;
      }
    }
    if (n + 1 >= groesse) return false;                   // zu lang
    ziel[n++] = c;
  }
  if (*p != '"') return false;                            // nicht abgeschlossen
  p++;
  ziel[n] = '\0';
  return true;
}

bool istZiffer(char c) { return c >= '0' && c <= '9'; }

bool leseZahl(const char*& p, char* ziel, size_t groesse) {
  const char* start = p;
  if (*p == '-') p++;
  if (!istZiffer(*p)) return false;
  if (*p == '0' && istZiffer(p[1])) return false;         // keine fuehrenden Nullen
  while (istZiffer(*p)) p++;
  if (*p == '.') {
    p++;
    if (!istZiffer(*p)) return false;
    while (istZiffer(*p)) p++;
  }
  size_t laenge = (size_t)(p - start);
  if (laenge + 1 > groesse) return false;
  memcpy(ziel, start, laenge);
  ziel[laenge] = '\0';
  return true;
}

bool leseWort(const char*& p, const char* wort) {
  size_t n = strlen(wort);
  if (strncmp(p, wort, n) != 0) return false;
  p += n;
  return true;
}

bool leseWert(const char*& p, JsonFeld& f) {
  if (*p == '"') { f.typ = JsonTyp::STRING; return leseString(p, f.wert, sizeof(f.wert)); }
  if (*p == '-' || istZiffer(*p)) { f.typ = JsonTyp::ZAHL; return leseZahl(p, f.wert, sizeof(f.wert)); }
  if (leseWort(p, "true"))  { f.typ = JsonTyp::BOOL; strcpy(f.wert, "true");  return true; }
  if (leseWort(p, "false")) { f.typ = JsonTyp::BOOL; strcpy(f.wert, "false"); return true; }
  if (leseWort(p, "null"))  { f.typ = JsonTyp::NULL_WERT; f.wert[0] = '\0';   return true; }
  return false;                                           // auch { und [ (verschachtelt)
}

}  // namespace

bool leseJson(const char* text, JsonObjekt& objekt) {
  objekt.anzahl = 0;
  if (!text) return false;
  const char* p = text;
  leerzeichen(p);
  if (*p++ != '{') return false;
  leerzeichen(p);
  if (*p == '}') {
    p++;
  } else {
    while (true) {
      if (objekt.anzahl >= JSON_MAX_FELDER) return false;
      JsonFeld& f = objekt.felder[objekt.anzahl];
      if (!leseString(p, f.name, sizeof(f.name))) return false;
      leerzeichen(p);
      if (*p++ != ':') return false;
      leerzeichen(p);
      if (!leseWert(p, f)) return false;
      objekt.anzahl++;
      leerzeichen(p);
      if (*p == ',') { p++; leerzeichen(p); continue; }
      if (*p == '}') { p++; break; }
      return false;
    }
  }
  leerzeichen(p);
  return *p == '\0';                                      // nichts nach dem Objekt
}
