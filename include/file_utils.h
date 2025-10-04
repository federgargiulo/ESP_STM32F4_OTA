#ifndef FILE_UTILS_H
#define FILE_UTILS_H

#include <Arduino.h>

// // Converte "NAME.EXT" (o "NAME") in formato 8.3 (11 byte, senza punto).
// // Restituisce stringa di 11 caratteri (8+3), maiuscola, spazi per padding.
// String to8dot3(const String& fname);

// Funzione utility globale per data/ora formattata
String getFormattedDateTime();

#endif