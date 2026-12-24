#include <string.h>
#include "config_host.h"

void net_ap_add(NetAp *v, int &n, const char *ssid, int rssi, bool secure) {
    if (!ssid || !ssid[0] || strlen(ssid) >= SSID_LEN) return;
    for (int i = 0; i < n; i++)
        if (!strcmp(v[i].ssid, ssid)) {
            if (v[i].rssi >= rssi) return;
            memmove(v + i, v + i + 1, (n - i - 1) * sizeof *v);   // se vuelve a insertar con la señal mejor
            n--;
            break;
        }
    int p = n;
    while (p > 0 && v[p - 1].rssi < rssi) p--;
    if (p >= NET_MAX_APS) return;
    if (n == NET_MAX_APS) n--;
    memmove(v + p + 1, v + p, (n - p) * sizeof *v);
    strcpy(v[p].ssid, ssid);
    v[p].rssi = (int8_t)rssi;
    v[p].secure = secure;
    n++;
}
