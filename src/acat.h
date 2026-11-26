#pragma once
void acat_log(const char *fmt, ...);
extern volatile int g_cars_on, g_rx_on, g_allowed;
int overlay_visible(void);
unsigned overlay_version(void);
int overlay_install(void);
