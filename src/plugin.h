#pragma once
void rt_log(const char *fmt, ...);
extern volatile int g_cars_on, g_rx_on, g_allowed, g_ghosts_on;
int overlay_visible(void);
unsigned overlay_version(void);
int overlay_install(void);
extern volatile int g_prog_n, g_prog_show; extern volatile float g_prog[16];
