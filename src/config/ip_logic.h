// Copiado de edubell (include/ip_logic.h).
#pragma once
// Lógica pura de direcciones IPv4 para la configuración manual de la red.
// Las direcciones se manejan como uint32_t con el primer octeto en el byte alto (192.168.1.5 = 0xC0A80105).
#include <stdint.h>

// Cuatro octetos decimales (0-255) separados por puntos, sin nada más.
inline bool ip_parse(const char *s, uint32_t &out) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    int n = 0, digits = 0;
    while (*s >= '0' && *s <= '9') {
      n = n * 10 + (*s++ - '0');
      if (++digits > 3) return false;
    }
    if (!digits || n > 255) return false;
    v = v << 8 | (uint32_t)n;
    if (i < 3 && *s++ != '.') return false;
  }
  if (*s) return false;
  out = v;
  return true;
}

// Dirección asignable a un equipo: ni 0.x, ni bucle local, ni multidifusión o reservada.
inline bool ip_is_unicast(uint32_t ip) {
  uint32_t a = ip >> 24;
  return a != 0 && a != 127 && a < 224;
}

// Bits a 1 contiguos; de /1 a /30 (deja sitio al menos para el aparato y la puerta de enlace).
inline bool ip_mask_valid(uint32_t mask) {
  uint32_t host = ~mask;
  return mask != 0 && (host & (host + 1)) == 0 && host >= 3;
}

// Ni la dirección de red ni la de difusión de su subred.
inline bool ip_is_host(uint32_t ip, uint32_t mask) {
  uint32_t h = ip & ~mask;
  return ip_is_unicast(ip) && h != 0 && h != ~mask;
}

enum class IpError { OK, IP, MASK, GATEWAY, GATEWAY_SUBNET, DNS };

// Comprueba el conjunto y devuelve el primer problema encontrado.
inline IpError ip_check(const char *ip, const char *mask, const char *gw, const char *dns) {
  uint32_t i, m, g, d;
  if (!ip_parse(mask, m) || !ip_mask_valid(m)) return IpError::MASK;
  if (!ip_parse(ip, i) || !ip_is_host(i, m)) return IpError::IP;
  if (!ip_parse(gw, g) || !ip_is_host(g, m) || g == i) return IpError::GATEWAY;
  if ((g & m) != (i & m)) return IpError::GATEWAY_SUBNET;
  if (!ip_parse(dns, d) || !ip_is_unicast(d)) return IpError::DNS;
  return IpError::OK;
}
