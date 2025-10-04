#include "file_utils.h"
#include <Arduino.h>

// static bool isValidFatChar(char c) {
//   return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
// }

// String to8dot3(const String& fname) {
//   String s = fname;
//   // rimuovi percorso
//   int p1 = s.lastIndexOf('/');
//   int p2 = s.lastIndexOf('\\');
//   int p = (p1 > p2 ? p1 : p2);
//   if (p >= 0) s = s.substring(p + 1);
//   s.trim();

//   // split name/ext
//   String base = s;
//   String ext = "";
//   int dot = s.lastIndexOf('.');
//   if (dot >= 0) {
//     base = s.substring(0, dot);
//     ext = s.substring(dot + 1);
//   }

//   // NON convertire in maiuscolo - mantieni il case originale
//   // base.toUpperCase();
//   // ext.toUpperCase();

//   // sanitize: sostituisci caratteri non validi con '_' (evita caratteri accentati)
//   for (int i = 0; i < base.length(); ++i) {
//     char c = base[i];
//     if (!isValidFatChar(c)) base.setCharAt(i, '_');
//   }
//   for (int i = 0; i < ext.length(); ++i) {
//     char c = ext[i];
//     if (!isValidFatChar(c)) ext.setCharAt(i, '_');
//   }

//   // tronca/padda
//   if (base.length() > 8) base = base.substring(0, 8);
//   while (base.length() < 8) base += ' ';
//   if (ext.length() > 3) ext = ext.substring(0, 3);
//   while (ext.length() < 3) ext += ' ';

//   return base + ext; // 11 chars
// }

// Funzione utility globale per data/ora formattata
String getFormattedDateTime() {
    // Usa un metodo più diretto per evitare conversioni stringhe/oggetti
    char buffer[32];
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02d %02d:%02d:%02d",
        timeinfo.tm_year + 1900, timeinfo.tm_mon + 1, timeinfo.tm_mday,
        timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
        
    return String(buffer);
}