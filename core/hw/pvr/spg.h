#pragma once
#include "ta_ctx.h"

extern bool SH4FastEnough;

bool spg_Init();
void spg_Term();
void spg_Reset();
void spg_Serialize(Serializer& ser);
void spg_Deserialize(Deserializer& deser);

void CalculateSync();
// Emulated vblanks per second (fields: ~59.94 NTSC/VGA, 50 PAL); 0 if not yet known.
float spg_GetFieldRate();
double spg_getRefreshRate();
void read_lightgun_position(int x, int y);
void scheduleRenderDone(TA_context *cntx);
void rescheduleSPG();
// Current line, computed from the time since the last scheduled one
u32 spg_GetScanline();
