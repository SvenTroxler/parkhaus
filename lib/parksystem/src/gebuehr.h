#pragma once
// Berechnung der Parkgebuehr (US3, AK 3.1).
// CHF 2.00 pro angefangene Stunde, hoechstens CHF 20.00 pro 24 Stunden.
// Gezaehlt werden ganze Minuten; die erste Minute zaehlt bereits als Stunde.
//
//   0h01 -> 2.00   0h59 -> 2.00   1h00 -> 2.00   1h01 -> 4.00
//   9h59 -> 20.00  12h00 -> 20.00 24h00 -> 20.00 24h01 -> 22.00

#include <stdint.h>
#include "parameter.h"

// Anzahl angefangener Stunden, z.B. 0 -> 0, 1 -> 1, 60 -> 1, 61 -> 2
inline uint32_t angefangeneStunden(uint32_t minuten) {
  return (minuten + MINUTEN_PRO_STUNDE - 1) / MINUTEN_PRO_STUNDE;
}

inline uint32_t berechneGebuehrRappen(uint32_t parkdauerSekunden) {
  uint32_t minuten = parkdauerSekunden / SEKUNDEN_PRO_MINUTE;
  if (minuten == 0) minuten = 1;                       // erste Minute zaehlt bereits

  uint32_t ganzeTage         = minuten / MINUTEN_PRO_TAG;
  uint32_t minutenLetzterTag = minuten % MINUTEN_PRO_TAG;

  uint32_t betragLetzterTag = angefangeneStunden(minutenLetzterTag) * TARIF_PRO_STUNDE;
  if (betragLetzterTag > TARIF_MAX_PRO_TAG) betragLetzterTag = TARIF_MAX_PRO_TAG;

  return ganzeTage * TARIF_MAX_PRO_TAG + betragLetzterTag;
}
