#ifndef STM8_PARSER_H
#define STM8_PARSER_H

#include <Arduino.h>

typedef struct {
    float    moisture_pct[5]; // Nilai 0.0% .. 100.0% untuk VMC1..VMC5 (0.0 jika slot nonaktif)
    uint8_t  probe_active[5]; // Status keaktifan masing-masing slot (1 = Aktif, 0 = Nonaktif/Putus)
    uint8_t  active_count;    // Jumlah slot sensor yang aktif (0..5)
    float    moisture_avg;    // Rata-rata murni dari slot sensor VMC yang aktif (%)
    uint16_t raw_adc[5];      // Nilai ADC 10-bit mentah (0..1023)
    uint32_t valid_frames;
    uint32_t crc_errors;
} VmcTelemetry_t;

/* Konversi ADC mentah -> % kelembapan memakai kalibrasi dry/wet per probe (0..4) */
float STM8Parser_RawToPercent(uint8_t probe, uint16_t raw);
/* Ambil nilai ADC mentah terakhir (rata-rata EMA dari STM8) untuk kalibrasi; false jika belum ada data */
bool  STM8Parser_GetLastRaw(uint8_t probe, uint16_t *outRaw);

void STM8Parser_Init(void);
bool STM8Parser_Poll(VmcTelemetry_t *outData);
void STM8Parser_BuildJSON(const VmcTelemetry_t *data, char *outJson, size_t maxLen);

#endif /* STM8_PARSER_H */
